#include "common.h"
#include "DisAssemblyWindow.h"
#include "SourceFileManager.h"
#include "FontRenderer.h"
#include "Application.h"
#include <filesystem>
#include <vector>
#include "UaeBridge.h"

#define REGISTER_LINES 3    // D0-D7, A0-A7, PC / SR / stack pointers

void DisAssemblyWindow::Paint(SDL_Renderer* renderer, const Recti& dirtyArea)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    auto& bridge = UaeBridge::Instance();
    UaeState state = bridge.GetState();

    // the emulator thread disassembles from the PC each frame (and when stopped)
    int visLines = Max(m_clientArea.h / LINE_HEIGHT - REGISTER_LINES, 1);
    if (!m_watchID)
        m_watchID = bridge.AddWatch();
    bridge.SetWatch(m_watchID, state.m_cpu.pc, 0, visLines);
    bridge.GetWatch(m_watchID, m_watch, m_watchVersion);

    // draw background
    auto window = WindowManager::Instance().GetActiveWindowBase();
    if (window == this)
        tp.SetRenderDrawColor(renderer, ThemeColor::SourceBackgroundSelected);
    else
        tp.SetRenderDrawColor(renderer, ThemeColor::SourceBackground);
    SDL_FRect body = m_clientArea.AsSDLFRect();
    SDL_RenderFillRect(renderer, &body);

    int xBase = m_clientArea.x - m_clientContentOffset.x + BORDER_MARGIN;
    int y = m_clientArea.y + BORDER_MARGIN;

    // registers
    auto& cpu = state.m_cpu;
    SDL_Color regCol = tp.m_colors[(int)ThemeColor::TextLabel];
    std::string dregs = "D";
    std::string aregs = "A";
    for (int i = 0; i < 8; i++)
    {
        dregs += std::format(" {:08x}", cpu.d[i]);
        aregs += std::format(" {:08x}", cpu.a[i]);
    }
    fr.RenderText(renderer, dregs, regCol, xBase, y, FontType::Text);
    y += LINE_HEIGHT;
    fr.RenderText(renderer, aregs, regCol, xBase, y, FontType::Text);
    y += LINE_HEIGHT;
    u16 sr = cpu.sr;
    fr.RenderText(renderer, std::format("PC {:08x} SR {:04x} T{} S{} IPL{} {}{}{}{}{}  USP {:08x} ISP {:08x}  {}",
        cpu.pc, sr, (sr >> 14) & 3, (sr >> 13) & 1, (sr >> 8) & 7,
        sr & 0x10 ? 'X' : 'x', sr & 0x08 ? 'N' : 'n', sr & 0x04 ? 'Z' : 'z', sr & 0x02 ? 'V' : 'v', sr & 0x01 ? 'C' : 'c',
        cpu.usp, cpu.isp, bridge.HasStopped() ? "STOPPED (F11 step, Shift+F11 64 steps)" : "RUNNING"),
        tp.m_colors[(int)ThemeColor::TextOperator], xBase, y, FontType::Text);
    y += LINE_HEIGHT;

    // disassembly
    for (int i = 0; i < (int)m_watch.m_disasm.size() && i < visLines; i++)
    {
        auto& ln = m_watch.m_disasm[i];
        SDL_FRect lineArea = { (float)m_clientArea.x, (float)y, (float)m_clientArea.w, (float)LINE_HEIGHT };
        if (m_breakpoints.contains(ln.m_addr))
        {
            SDL_SetRenderDrawColor(renderer, 255, 0, 0, 96);
            SDL_RenderFillRect(renderer, &lineArea);
        }
        if (ln.m_addr == cpu.pc)
        {
            tp.SetRenderDrawColor(renderer, ThemeColor::TextHighlight);
            SDL_RenderRect(renderer, &lineArea);
        }
        fr.RenderText(renderer, ln.m_text, tp.m_colors[(int)ThemeColor::TextGeneral], xBase, y, FontType::Text);
        y += LINE_HEIGHT;
    }

    m_clientContentSize.x = 900;
    m_clientContentSize.y = m_clientArea.h;

    LayoutScrollbars();
}

DisAssemblyWindow::DisAssemblyWindow()
{
    m_name = "Disassembly";
}

DisAssemblyWindow::~DisAssemblyWindow()
{
    if (UaeBridge::Exists())
    {
        if (m_watchID)
            UaeBridge::Instance().RemoveWatch(m_watchID);
        for (auto& [addr, id] : m_breakpoints)
            UaeBridge::Instance().ClearBreakpoint(id);
    }
}

// disassembly line under window y, -1 if none
int DisAssemblyWindow::LineAt(int y)
{
    int line = (y - (m_clientArea.y + BORDER_MARGIN)) / LINE_HEIGHT - REGISTER_LINES;
    return (line >= 0 && line < (int)m_watch.m_disasm.size()) ? line : -1;
}

bool DisAssemblyWindow::HandleEvent(SDL_Event* e)
{
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.key == SDLK_F11)
    {
        if (e->key.mod & SDL_KMOD_SHIFT)
            UaeBridge::Instance().MultiStep();
        else
            UaeBridge::Instance().SingleStep();
        return true;
    }
    if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button == SDL_BUTTON_LEFT && m_clientArea.Contains((int)e->button.x, (int)e->button.y))
    {
        int line = LineAt((int)e->button.y);
        if (line >= 0)
        {
            u32 addr = m_watch.m_disasm[line].m_addr;
            auto it = m_breakpoints.find(addr);
            if (it != m_breakpoints.end())
            {
                UaeBridge::Instance().ClearBreakpoint(it->second);
                m_breakpoints.erase(it);
            }
            else
            {
                m_breakpoints[addr] = UaeBridge::Instance().SetBreakpoint(0, 0, addr, false);
            }
            return true;
        }
    }
    return WindowBase::HandleEvent(e);
}

bool DisAssemblyWindow::Tick()
{
    u32 version = m_watchVersion;
    UaeWatch w;
    return m_watchID && UaeBridge::Instance().GetWatch(m_watchID, w, version);
}

void DisAssemblyWindow::SaveTokens(std::vector<std::string>& layoutTokens)
{
    layoutTokens.push_back("DISASSEMBLY");
}

bool DisAssemblyWindow::CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx)
{
    if (layoutTokens[idx] != "DISASSEMBLY")
        return false;

    idx++;
    auto win = new DisAssemblyWindow;
    layout->m_tabs.push_back(win);
    return true;
}

void DisAssemblyWindow::MessageChild(WindowLayout* layout, struct WindowMessageStruct& msg)
{
    switch (msg.m_type)
    {
        case WindowMessage::Query_Highlight:
        {
            auto query = (WindowHighlightQuery*)msg.m_query;
            if (m_clientArea.Contains(msg.m_x, msg.m_y))
            {
                msg.m_response++;
                query->m_area = m_clientArea;
                query->m_highlight = WindowHighlightType::ClientArea;
                query->m_tree = msg.m_tree;
                query->m_layout = layout;
                query->m_window = this;
                return;
            }
        }
        break;

        default:
            break;
    }
}

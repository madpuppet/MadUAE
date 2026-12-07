#include "common.h"
#include "CopperWindow.h"
#include "FontRenderer.h"
#include "Application.h"
#include <format>

#define COPPER_HEADER_LINES 2           // list pointers, beam / state
#define COPPER_GUTTER 16                // breakpoint column
#define COPPER_LIST_BYTES 0x4000        // the most of a list shown (4096 instructions)

CopperWindow::CopperWindow()
{
    m_name = "Copper";
    for (int i = 0; i < 256; i++)
    {
        char name[64];
        if (maduae_custom_reg_name(i * 2, name, sizeof name))
            m_regNames[i] = name;
        else
            m_regNames[i] = std::format("${:03x}", i * 2);
    }
    UaeBridge::Instance().AddCopperView();
}

CopperWindow::~CopperWindow()
{
    if (UaeBridge::Exists())
    {
        auto& bridge = UaeBridge::Instance();
        bridge.RemoveCopperView();
        for (auto& l : m_lists)
            if (l.m_watchID)
                bridge.RemoveWatch(l.m_watchID);
        for (u32 addr : m_breakpoints)
            bridge.SetCopperBreakpoint(addr, false);
    }
}

// the instructions of a list, up to its end (WAIT $FFFF,$FFFE) or the end of the captured memory
void CopperWindow::Decode(List& list)
{
    list.m_instrs.clear();
    auto& mem = list.m_watch.m_memory;
    for (size_t i = 0; i + 4 <= mem.size(); i += 4)
    {
        Instr in;
        in.m_addr = list.m_watch.m_addr + (u32)i;
        in.m_w1 = (u16)((mem[i] << 8) | mem[i + 1]);
        in.m_w2 = (u16)((mem[i + 2] << 8) | mem[i + 3]);
        list.m_instrs.push_back(in);
        if (in.m_w1 == 0xffff && in.m_w2 == 0xfffe)
            break;
    }
}

std::string CopperWindow::Describe(const Instr& in) const
{
    if (!(in.m_w1 & 1))
        return std::format("MOVE  #${:04x},{}", in.m_w2, m_regNames[(in.m_w1 & 0x1fe) >> 1]);

    if (in.m_w1 == 0xffff && in.m_w2 == 0xfffe)
        return "END   (wait for a line that never comes)";

    // WAIT / SKIP: beam position and compare mask
    int vp = in.m_w1 >> 8;
    int hp = in.m_w1 & 0xfe;
    int ve = ((in.m_w2 >> 8) & 0x7f) | 0x80;
    int he = in.m_w2 & 0xfe;
    std::string text = std::format("{}  vpos ${:02x} hpos ${:02x}", (in.m_w2 & 1) ? "SKIP" : "WAIT", vp, hp);
    if (ve != 0xff || he != 0xfe)
        text += std::format("  mask ${:02x},${:02x}", ve, he);
    if (!(in.m_w2 & 0x8000))
        text += "  +blitter";
    return text;
}

// instruction row under window y, -1 if none
int CopperWindow::RowAt(int y) const
{
    int top = (m_clientArea.y + BORDER_MARGIN + COPPER_HEADER_LINES * LINE_HEIGHT);
    if (y < top)
        return -1;
    int row = (y - top) / LINE_HEIGHT + Max(m_clientContentOffset.y / LINE_HEIGHT, 0);
    return row < (int)m_lists[m_shown].m_instrs.size() ? row : -1;
}

void CopperWindow::ScrollToRow(int row)
{
    m_clientContentOffset.y = Clamp(row * LINE_HEIGHT, 0, Max(m_clientContentSize.y - m_clientArea.h, 0));
    LayoutScrollbars();
}

void CopperWindow::ToggleBreakpoint(u32 addr)
{
    bool set = !m_breakpoints.contains(addr);
    if (set)
        m_breakpoints.insert(addr);
    else
        m_breakpoints.erase(addr);
    UaeBridge::Instance().SetCopperBreakpoint(addr, set);
}

void CopperWindow::Paint(SDL_Renderer* renderer, const Recti& dirtyArea)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    auto& bridge = UaeBridge::Instance();
    UaeState state = bridge.GetState();
    bool stopped = bridge.HasStopped();

    // capture both lists; show the one the copper is in
    u32 starts[2] = { state.m_cop1lc, state.m_cop2lc };
    for (int i = 0; i < 2; i++)
    {
        auto& l = m_lists[i];
        if (!l.m_watchID)
            l.m_watchID = bridge.AddWatch();
        bridge.SetWatch(l.m_watchID, starts[i], COPPER_LIST_BYTES, 0);
        if (bridge.GetWatch(l.m_watchID, l.m_watch, l.m_watchVersion))
            Decode(l);
    }
    u32 current = state.m_copAddr ? state.m_copAddr : state.m_copIp;
    auto contains = [current](const List& l)
        {
            return !l.m_instrs.empty() && current >= l.m_instrs.front().m_addr && current <= l.m_instrs.back().m_addr;
        };
    int shown = contains(m_lists[0]) ? 0 : contains(m_lists[1]) ? 1 : 0;
    if (shown != m_shown)
    {
        m_shown = shown;
        m_followedAddr = 0;
    }
    auto& instrs = m_lists[m_shown].m_instrs;

    int currentRow = -1;
    for (int i = 0; i < (int)instrs.size(); i++)
        if (instrs[i].m_addr == current)
            currentRow = i;

    int visRows = Max(m_clientArea.h / LINE_HEIGHT - COPPER_HEADER_LINES, 1);
    m_clientContentSize.x = 700;
    m_clientContentSize.y = ((int)instrs.size() + COPPER_HEADER_LINES) * LINE_HEIGHT + BORDER_MARGIN * 2;

    // follow the copper while stopped (a breakpoint or a copper step)
    if (stopped && currentRow >= 0 && current != m_followedAddr)
    {
        m_followedAddr = current;
        int top = Max(m_clientContentOffset.y / LINE_HEIGHT, 0);
        if (currentRow < top || currentRow >= top + visRows - 3)
            ScrollToRow(Max(currentRow - visRows / 3, 0));
    }

    // background
    auto window = WindowManager::Instance().GetActiveWindowBase();
    tp.SetRenderDrawColor(renderer, window == this ? ThemeColor::SourceBackgroundSelected : ThemeColor::SourceBackground);
    SDL_FRect body = m_clientArea.AsSDLFRect();
    SDL_RenderFillRect(renderer, &body);

    int xBase = m_clientArea.x - m_clientContentOffset.x + BORDER_MARGIN;
    int y = m_clientArea.y + BORDER_MARGIN;

    // header
    SDL_Color labelCol = tp.m_colors[(int)ThemeColor::TextLabel];
    fr.RenderText(renderer, std::format("COP1LC {:06x}  COP2LC {:06x}  showing {}", state.m_cop1lc, state.m_cop2lc,
        m_shown ? "COP2LC" : "COP1LC"), labelCol, xBase + COPPER_GUTTER, y, FontType::Text);
    y += LINE_HEIGHT;
    std::string status = stopped ? (state.m_copStopped ? "STOPPED ON COPPER" : "STOPPED") : "RUNNING";
    fr.RenderText(renderer, std::format("copper {:06x} at line {} pos {:02x}  {}  (F10 copper step, F9 breakpoint, F5 continue)",
        current, state.m_copVpos, state.m_copHpos, status), tp.m_colors[(int)ThemeColor::TextOperator], xBase + COPPER_GUTTER, y, FontType::Text);
    y += LINE_HEIGHT;

    // instructions
    int first = Max(m_clientContentOffset.y / LINE_HEIGHT, 0);
    for (int i = first; i < (int)instrs.size() && i < first + visRows; i++)
    {
        auto& in = instrs[i];
        SDL_FRect lineArea = { (float)m_clientArea.x, (float)y, (float)m_clientArea.w, (float)LINE_HEIGHT };
        if (i == currentRow)
        {
            tp.SetRenderDrawColor(renderer, stopped ? ThemeColor::HighlightLine : ThemeColor::HighlightArea);
            SDL_RenderFillRect(renderer, &lineArea);
        }
        if (in.m_addr == m_selected)
        {
            tp.SetRenderDrawColor(renderer, ThemeColor::TextHighlight);
            SDL_RenderRect(renderer, &lineArea);
        }
        if (m_breakpoints.contains(in.m_addr))
        {
            SDL_FRect dot = { (float)(xBase + 2), (float)(y + 3), (float)(COPPER_GUTTER - 6), (float)(LINE_HEIGHT - 6) };
            SDL_SetRenderDrawColor(renderer, 220, 40, 40, 255);
            SDL_RenderFillRect(renderer, &dot);
        }
        if (i == currentRow)
            fr.RenderText(renderer, ">", tp.m_colors[(int)ThemeColor::TextHighlight], xBase + 4, y, FontType::Text);

        bool isMove = !(in.m_w1 & 1);
        fr.RenderText(renderer, std::format("{:06x}  {:04x} {:04x}  {}", in.m_addr, in.m_w1, in.m_w2, Describe(in)),
            tp.m_colors[(int)(isMove ? ThemeColor::TextGeneral : ThemeColor::TextString)], xBase + COPPER_GUTTER, y, FontType::Text);
        y += LINE_HEIGHT;
    }
    if (instrs.empty())
        fr.RenderText(renderer, "no copper list", labelCol, xBase + COPPER_GUTTER, y, FontType::Text);

    LayoutScrollbars();
}

bool CopperWindow::HandleEvent(SDL_Event* e)
{
    auto& bridge = UaeBridge::Instance();
    auto& instrs = m_lists[m_shown].m_instrs;
    if (e->type == SDL_EVENT_KEY_DOWN)
    {
        switch (e->key.key)
        {
            case SDLK_F10:
                bridge.CopperStep();
                return true;
            case SDLK_F5:
                if (bridge.HasStopped())
                    bridge.Continue();
                return true;
            case SDLK_F9:
                if (m_selected)
                    ToggleBreakpoint(m_selected);
                return true;
            case SDLK_UP:
            case SDLK_DOWN:
            {
                int row = -1;
                for (int i = 0; i < (int)instrs.size(); i++)
                    if (instrs[i].m_addr == m_selected)
                        row = i;
                row = Clamp(row + (e->key.key == SDLK_UP ? -1 : 1), 0, (int)instrs.size() - 1);
                if (row >= 0)
                {
                    m_selected = instrs[row].m_addr;
                    int visRows = Max(m_clientArea.h / LINE_HEIGHT - COPPER_HEADER_LINES, 1);
                    int top = Max(m_clientContentOffset.y / LINE_HEIGHT, 0);
                    if (row < top)
                        ScrollToRow(row);
                    else if (row >= top + visRows)
                        ScrollToRow(row - visRows + 1);
                }
                return true;
            }
        }
    }
    if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button == SDL_BUTTON_LEFT && m_clientArea.Contains((int)e->button.x, (int)e->button.y))
    {
        int row = RowAt((int)e->button.y);
        if (row >= 0)
        {
            u32 addr = instrs[row].m_addr;
            m_selected = addr;
            int gutterEnd = m_clientArea.x - m_clientContentOffset.x + BORDER_MARGIN + COPPER_GUTTER;
            if ((int)e->button.x < gutterEnd || e->button.clicks == 2)
                ToggleBreakpoint(addr);
            return true;
        }
    }
    return WindowBase::HandleEvent(e);
}

bool CopperWindow::Tick()
{
    auto& bridge = UaeBridge::Instance();
    // repaint when the copper moves on (a step), the emulator stops or runs, or a list changes
    UaeState state = bridge.GetState();
    u64 seen = ((u64)state.m_copAddr << 2) | (state.m_copStopped ? 2 : 0) | (bridge.HasStopped() ? 1 : 0);
    if (seen != m_tickSeen)
    {
        m_tickSeen = seen;
        return true;
    }
    for (auto& l : m_lists)
    {
        u32 version = l.m_watchVersion;
        UaeWatch w;
        if (l.m_watchID && bridge.GetWatch(l.m_watchID, w, version))
            return true;
    }
    return false;
}

void CopperWindow::SaveTokens(std::vector<std::string>& layoutTokens)
{
    layoutTokens.push_back("COPPER");
}

bool CopperWindow::CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx)
{
    if (layoutTokens[idx] != "COPPER")
        return false;

    idx++;
    layout->m_tabs.push_back(new CopperWindow);
    return true;
}

void CopperWindow::MessageChild(WindowLayout* layout, struct WindowMessageStruct& msg)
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

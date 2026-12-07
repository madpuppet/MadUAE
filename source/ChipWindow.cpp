#include "common.h"
#include "ChipWindow.h"
#include "FontRenderer.h"
#include "Application.h"
#include <algorithm>
#include <format>

std::string ChipFlags(u16 v, std::initializer_list<std::pair<int, const char*>> bits)
{
    std::string out;
    for (auto& [bit, name] : bits)
        if (v & (1 << bit))
            out += std::string(out.empty() ? "" : " ") + name;
    return out.empty() ? "-" : out;
}

ChipWindow::ChipWindow(const char* name, int watches)
{
    m_name = name;
    m_watches.resize(watches);
}

ChipWindow::~ChipWindow()
{
    if (UaeBridge::Exists())
        for (auto& w : m_watches)
            if (w.m_id)
                UaeBridge::Instance().RemoveWatch(w.m_id);
}

void ChipWindow::WatchMemory(Watch& w, u32 addr, u32 length)
{
    auto& bridge = UaeBridge::Instance();
    if (!w.m_id)
        w.m_id = bridge.AddWatch();
    bridge.SetWatch(w.m_id, addr, length, 0);
    bridge.GetWatch(w.m_id, w.m_watch, w.m_version);
}

// a word of watched memory (0 outside it, or until it has been read)
u16 ChipWindow::Word(const Watch& w, u32 addr) const
{
    auto& m = w.m_watch.m_memory;
    u32 o = addr - w.m_watch.m_addr;
    if (addr < w.m_watch.m_addr || o + 1 >= m.size())
        return 0;
    return (u16)((m[o] << 8) | m[o + 1]);
}

std::string ChipWindow::Writer(int reg) const
{
    u32 w = m_g.m_gfx.writer[(reg >> 1) & 255];
    if (!w)
        return "";
    return (w & 1) ? std::format("copper ${:06x}", w & ~1u) : std::format("CPU ${:06x}", w);
}

void ChipWindow::RegRow(SDL_Renderer* renderer, int x, int y, const char* name, int reg, const std::string& value, const std::string& decoded)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    int cw = fr.GetCharactorWidth(FontType::Text, '0');
    fr.RenderText(renderer, name, tp.Col(ThemeColor::TextLabel), x, y, FontType::Text);
    fr.RenderText(renderer, value, tp.Col(ThemeColor::TextString), x + cw * GFX_NAME_COLS, y, FontType::Text);
    int dx = x + cw * (GFX_NAME_COLS + GFX_VALUE_COLS);
    fr.RenderText(renderer, decoded, tp.Col(ThemeColor::TextGeneral), dx, y, FontType::Text);
    if (reg >= 0)
    {
        std::string who = Writer(reg);
        if (!who.empty())
            fr.RenderText(renderer, "set by " + who, tp.Col(ThemeColor::TextComment), dx + cw * 62, y, FontType::Text);
    }
}

void ChipWindow::DrawImage(SDL_Renderer* renderer, const std::vector<u32>& pixels, int w, int h, int x, int y, int scale)
{
    if (w <= 0 || h <= 0)
        return;
    SDL_Texture* tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!tex)
        return;
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
    SDL_UpdateTexture(tex, nullptr, pixels.data(), w * 4);
    SDL_FRect dst = { (float)x, (float)y, (float)(w * scale), (float)(h * scale) };
    SDL_RenderTexture(renderer, tex, nullptr, &dst);
    SDL_DestroyTexture(tex);
    SDL_SetRenderDrawColor(renderer, 90, 90, 100, 255);
    SDL_FRect frame = { dst.x - 1, dst.y - 1, dst.w + 2, dst.h + 2 };
    SDL_RenderRect(renderer, &frame);
}

void ChipWindow::Paint(SDL_Renderer* renderer, const Recti& dirtyArea)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    auto& bridge = UaeBridge::Instance();
    m_g = bridge.GetGraphics();
    m_stopped = bridge.HasStopped();
    if (m_g.m_blitStopped == 1)
    {
        // stopped as the blit starts: the core resets its progress counters just after
        m_g.m_blitter.vcounter = 0;
        m_g.m_blitter.hcounter = 0;
    }

    auto window = WindowManager::Instance().GetActiveWindowBase();
    tp.SetRenderDrawColor(renderer, window == this ? ThemeColor::SourceBackgroundSelected : ThemeColor::SourceBackground);
    SDL_FRect body = m_clientArea.AsSDLFRect();
    SDL_RenderFillRect(renderer, &body);

    SDL_Rect oldClip;
    SDL_GetRenderClipRect(renderer, &oldClip);
    SDL_Rect clip = m_clientArea.AsSDLRect();
    SDL_SetRenderClipRect(renderer, &clip);

    int x = m_clientArea.x - m_clientContentOffset.x + BORDER_MARGIN;
    int yTop = m_clientArea.y - m_clientContentOffset.y + BORDER_MARGIN;
    int y = yTop;
    if (!m_g.m_valid)
    {
        fr.RenderText(renderer, "the emulator hasn't started", tp.Col(ThemeColor::TextComment), x, y, FontType::Text);
        y += LINE_HEIGHT;
    }
    else
    {
        std::string hint = HeaderHint();
        fr.RenderText(renderer, std::format("{}{}", m_stopped ? "STOPPED" : "RUNNING", hint.empty() ? "" : "   (" + hint + ")"),
            tp.Col(ThemeColor::TextLabel), x, y, FontType::Text);
        y += LINE_HEIGHT + GFX_SECTION_GAP;
        y = PaintBody(renderer, x, y);
    }

    SDL_SetRenderClipRect(renderer, &oldClip);
    m_clientContentSize.x = 1600;
    m_clientContentSize.y = y - yTop + BORDER_MARGIN * 2;
    LayoutScrollbars();
}

bool ChipWindow::Tick()
{
    // repaint when what the window shows, the memory it draws from or the run state change
    auto& bridge = UaeBridge::Instance();
    UaeGraphics g = bridge.GetGraphics();
    u64 seen = 1469598103934665603ull;
    Hash hash = [&seen](const void* p, size_t n)
        {
            for (size_t i = 0; i < n; i++)
                seen = (seen ^ ((const u8*)p)[i]) * 1099511628211ull;
        };
    HashState(g, hash);
    hash(&g.m_valid, sizeof g.m_valid);
    bool stopped = bridge.HasStopped();
    hash(&stopped, sizeof stopped);
    for (auto& w : m_watches)
    {
        if (!w.m_id)
            continue;
        u32 version = w.m_version;
        UaeWatch tmp;
        if (bridge.GetWatch(w.m_id, tmp, version))
            hash(&version, sizeof version);
    }
    if (seen != m_tickSeen)
    {
        m_tickSeen = seen;
        return true;
    }
    return false;
}

void ChipWindow::MessageChild(WindowLayout* layout, struct WindowMessageStruct& msg)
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

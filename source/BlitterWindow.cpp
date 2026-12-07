#include "common.h"
#include "BlitterWindow.h"
#include "FontRenderer.h"
#include "Application.h"
#include <algorithm>
#include <format>

#define GFX_HISTORY_ROWS 10             // blits listed
#define GFX_IMAGE_MAX 768               // a blit channel picture is scaled up to about this wide
#define GFX_REGION_MAX (512 * 1024)     // the most memory read for one blit channel
#define GFX_LINE_MAX 256                // line mode: the most pixels drawn either side of the start

static const SDL_Color s_channelColors[4] = { { 255, 110, 90, 255 }, { 110, 230, 110, 255 }, { 110, 160, 255, 255 }, { 240, 240, 240, 255 } };

// a minterm as a formula: named for the common ones, else the sum of its products over the inputs it depends on
static std::string Minterm(u8 lf)
{
    switch (lf)
    {
        case 0x00: return "D = 0";
        case 0xff: return "D = 1";
        case 0xf0: return "D = A (copy)";
        case 0xcc: return "D = B (copy)";
        case 0xaa: return "D = C (copy)";
        case 0x0f: return "D = !A";
        case 0x33: return "D = !B";
        case 0x55: return "D = !C";
        case 0xca: return "D = AB + !AC (cookie cut)";
        case 0xea: return "D = AB + C";
        case 0xfa: return "D = A + C";
        case 0xfc: return "D = A + B";
        case 0xee: return "D = B + C";
        case 0x0a: return "D = !AC (clear where A)";
        case 0x5a: return "D = A ^ C";
        case 0x3c: return "D = A ^ B";
        case 0x66: return "D = B ^ C";
        case 0xc0: return "D = AB";
        case 0xa0: return "D = AC";
        case 0x88: return "D = BC";
        default: break;
    }
    int vars[3] = { 4, 2, 1 };
    const char* names[3] = { "A", "B", "C" };
    bool depends[3] = {};
    for (int v = 0; v < 3; v++)
        for (int i = 0; i < 8; i++)
            if (((lf >> i) & 1) != ((lf >> (i ^ vars[v])) & 1))
                depends[v] = true;
    std::string out;
    for (int i = 0; i < 8; i++)
    {
        if (!((lf >> i) & 1))
            continue;
        // only the first of the minterms that differ in an input it doesn't depend on
        bool first = true;
        for (int v = 0; v < 3; v++)
            if (!depends[v] && (i & vars[v]))
                first = false;
        if (!first)
            continue;
        std::string term;
        for (int v = 0; v < 3; v++)
            if (depends[v])
                term += std::string((i & vars[v]) ? "" : "!") + names[v];
        out += (out.empty() ? "" : " + ") + term;
    }
    return "D = " + out;
}

BlitterWindow::BlitterWindow() : ChipWindow("Blitter", 4)
{
}

// the breakpoint belongs to the window, like the copper window's breakpoints
BlitterWindow::~BlitterWindow()
{
    if (m_breakOnStart && UaeBridge::Exists())
        UaeBridge::Instance().SetBlitBreakpoint(false);
}

void BlitterWindow::ToggleBreakOnStart()
{
    m_breakOnStart = !m_breakOnStart;
    UaeBridge::Instance().SetBlitBreakpoint(m_breakOnStart);
}

std::string BlitterWindow::HeaderHint() const
{
    return "F9 break on blit start, F10 run to the next blit start, Shift+F10 to the next blit end, F5 continue, Up / Down pick a blit, Home the latest";
}

int BlitterWindow::PaintBody(SDL_Renderer* renderer, int x, int y)
{
    return PaintBlitter(renderer, x, y);
}

void BlitterWindow::HashState(const UaeGraphics& g, const Hash& hash)
{
    hash(&g.m_blitter.count, sizeof g.m_blitter.count);
    hash(&g.m_blitter.busy, sizeof g.m_blitter.busy);
    hash(&g.m_blitter.vcounter, sizeof g.m_blitter.vcounter);
    hash(&g.m_blitter.hcounter, sizeof g.m_blitter.hcounter);
    hash(&g.m_blitStopped, sizeof g.m_blitStopped);
    hash(&m_selectedSeq, sizeof m_selectedSeq);
    hash(&m_breakOnStart, sizeof m_breakOnStart);
}

const maduae_blit* BlitterWindow::SelectedBlit() const
{
    auto& bs = m_g.m_blitter;
    if (!bs.count)
        return nullptr;
    u32 seq = m_selectedSeq ? m_selectedSeq : bs.count;
    if (seq > bs.count || bs.count - seq >= MADUAE_BLIT_HISTORY)
        seq = bs.count;
    auto& b = bs.blits[(seq - 1) % MADUAE_BLIT_HISTORY];
    return b.seq == seq ? &b : nullptr;
}

int BlitterWindow::PaintBlitter(SDL_Renderer* renderer, int x, int y)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    auto& bs = m_g.m_blitter;
    int cw = fr.GetCharactorWidth(FontType::Text, '0');

    // blits started in the latest frame
    u32 latestFrame = bs.count ? bs.blits[(bs.count - 1) % MADUAE_BLIT_HISTORY].frame : 0;
    int thisFrame = 0;
    for (u32 s = bs.count; s > 0 && bs.count - s < MADUAE_BLIT_HISTORY && bs.blits[(s - 1) % MADUAE_BLIT_HISTORY].frame == latestFrame; s--)
        thisFrame++;
    fr.RenderText(renderer, std::format("BLITTER  {}   {}   {} blits so far, {}{} in the latest frame", bs.busy ? "BUSY" : "idle",
        bs.cycleExact ? "cycle exact" : "each blit done in one go when its time is up", bs.count, thisFrame,
        thisFrame >= MADUAE_BLIT_HISTORY ? "+" : ""), tp.Col(ThemeColor::TextHighlight), x, y, FontType::Text);
    y += LINE_HEIGHT;

    // the breakpoint on blits starting: a red box when set (as the copper window marks its breakpoints)
    m_breakRowY = y;
    SDL_FRect box = { (float)x, (float)(y + 4), (float)(LINE_HEIGHT - 8), (float)(LINE_HEIGHT - 8) };
    SDL_SetRenderDrawColor(renderer, 220, 40, 40, 255);
    if (m_breakOnStart)
        SDL_RenderFillRect(renderer, &box);
    else
        SDL_RenderRect(renderer, &box);
    bool stoppedHere = m_stopped && m_g.m_blitStopped == 1;
    fr.RenderText(renderer, std::string("break when a blit starts (F9)") + (stoppedHere ? "   - stopped at a blit start, F5 to continue" : ""),
        tp.Col(m_breakOnStart ? ThemeColor::TextHighlight : ThemeColor::TextLabel), x + LINE_HEIGHT, y, FontType::Text);
    y += LINE_HEIGHT;

    // the latest blits, the selected one highlighted
    m_historyRows.clear();
    const maduae_blit* sel = SelectedBlit();
    fr.RenderText(renderer, "   blit    frame  line  pos  size       channels  minterm  D at      started by", tp.Col(ThemeColor::TextLabel), x, y, FontType::Text);
    y += LINE_HEIGHT;
    // keep the selected blit in the list: show the rows from the newest down, or around the selection
    u32 top = bs.count;
    if (sel && bs.count - sel->seq >= GFX_HISTORY_ROWS)
        top = sel->seq + GFX_HISTORY_ROWS / 2;
    for (int r = 0; r < GFX_HISTORY_ROWS; r++)
    {
        u32 seq = top - r;
        if (!seq || seq > bs.count || bs.count - seq >= MADUAE_BLIT_HISTORY)
        {
            y += LINE_HEIGHT;
            continue;
        }
        auto& b = bs.blits[(seq - 1) % MADUAE_BLIT_HISTORY];
        if (sel && b.seq == sel->seq)
        {
            SDL_FRect hl = { (float)m_clientArea.x, (float)y, (float)m_clientArea.w, (float)LINE_HEIGHT };
            tp.SetRenderDrawColor(renderer, ThemeColor::HighlightLine);
            SDL_RenderFillRect(renderer, &hl);
        }
        std::string ch;
        for (int c = 0; c < 4; c++)
            ch += (b.bltcon0 & (0x800 >> c)) ? "ABCD"[c] : '-';
        bool line = b.bltcon1 & 1;
        std::string size = line ? std::format("line {}", b.height) : std::format("{}x{}", b.width * 16, b.height);
        std::string text = std::format("{}{:7}  {:6}  {:4}  {:3}  {:<10} {:<9} ${:02x}      ${:06x}   {} ${:06x}{}", m_selectedSeq && sel && b.seq == sel->seq ? ">" : " ",
            b.seq, (int)(latestFrame - b.frame) <= 0 ? std::string("latest") : std::format("-{}", latestFrame - b.frame), b.vpos, b.hpos, size, ch,
            b.bltcon0 & 0xff, b.dpt, b.copper ? "copper" : "CPU   ", b.pc, b.done ? "" : "   running");
        fr.RenderText(renderer, text, b.done ? tp.Col(ThemeColor::TextGeneral) : s_channelColors[1], x, y, FontType::Text);
        m_historyRows.emplace_back(y, b.seq);
        y += LINE_HEIGHT;
    }
    if (!sel)
        return y;

    // the selected blit, decoded
    y += GFX_SECTION_GAP / 2;
    const maduae_blit& b = *sel;
    bool running = !b.done && b.seq == bs.count && bs.busy;
    bool line = b.bltcon1 & 1;
    std::string state = b.done ? std::format("finished at line {} pos {}{}", b.endVpos, b.endHpos, b.endFrame != b.frame ? " (next frame)" : "")
        : running ? (bs.cycleExact ? std::format("running: line {} of {}, word {} of {}", bs.vcounter, b.height, bs.hcounter, b.width) : "running")
        : "not finished";
    if (m_g.m_blitStopped && b.seq == bs.count)
        state += m_g.m_blitStopped == 1 ? "   STOPPED AT ITS START" : "   STOPPED AT ITS END";
    fr.RenderText(renderer, std::format("blit {}   started frame {} line {} pos {} by {} ${:06x}   {}", b.seq, b.frame, b.vpos, b.hpos,
        b.copper ? "the copper at" : "the CPU at", b.pc, state), tp.Col(ThemeColor::TextOperator), x, y, FontType::Text);
    y += LINE_HEIGHT;

    RegRow(renderer, x, y, "BLTCON0", -1, std::format("${:04x}", b.bltcon0), line
        ? std::format("line: starts at pixel {} of its word, uses {}, minterm ${:02x} ({})", b.bltcon0 >> 12,
            ChipFlags(b.bltcon0, { { 11, "A" }, { 10, "B" }, { 9, "C" }, { 8, "D" } }), b.bltcon0 & 0xff, Minterm(b.bltcon0 & 0xff))
        : std::format("channels {}, A shift {}, minterm ${:02x}: {}", ChipFlags(b.bltcon0, { { 11, "A" }, { 10, "B" }, { 9, "C" }, { 8, "D" } }),
            b.bltcon0 >> 12, b.bltcon0 & 0xff, Minterm(b.bltcon0 & 0xff)));
    y += LINE_HEIGHT;
    std::string con1;
    if (line)
    {
        static const char* octants[8] = { "6", "1", "3", "7", "5", "2", "4", "0" };     // by SUD SUL AUL (HRM)
        con1 = std::format("line mode, octant {} (SUD {} SUL {} AUL {}){}{}, texture shift {}", octants[(b.bltcon1 >> 2) & 7], (b.bltcon1 >> 4) & 1,
            (b.bltcon1 >> 3) & 1, (b.bltcon1 >> 2) & 1, (b.bltcon1 & 2) ? ", one dot per line (SING)" : "", (b.bltcon1 & 0x40) ? ", SIGN" : "",
            b.bltcon1 >> 12);
    }
    else
    {
        con1 = std::format("B shift {}, {}", b.bltcon1 >> 12, (b.bltcon1 & 2) ? "descending (pointers count down)" : "ascending");
        if (b.bltcon1 & 0x18)
            con1 += std::format(", {} fill{}", (b.bltcon1 & 8) ? "exclusive" : "inclusive", (b.bltcon1 & 4) ? " (FCI: starts filling)" : "");
    }
    if (b.bltcon1 & 0x80)
        con1 += ", D off (DOFF)";
    RegRow(renderer, x, y, "BLTCON1", -1, std::format("${:04x}", b.bltcon1), con1);
    y += LINE_HEIGHT;
    RegRow(renderer, x, y, "BLTSIZE", -1, std::format("{}x{}", b.width, b.height), line ? std::format("{} pixels long", b.height)
        : std::format("{} words x {} lines = {} x {} pixels, {} bytes per channel", b.width, b.height, b.width * 16, b.height, b.width * 2 * b.height));
    y += LINE_HEIGHT;
    RegRow(renderer, x, y, "masks", -1, std::format("${:04x} ${:04x}", b.afwm, b.alwm), "A first word / last word masks");
    y += LINE_HEIGHT;

    fr.RenderText(renderer, "channel    start      now        modulo  data", tp.Col(ThemeColor::TextLabel), x, y, FontType::Text);
    y += LINE_HEIGHT;
    u32 starts[4] = { b.apt, b.bpt, b.cpt, b.dpt };
    u32 nows[4] = { bs.apt, bs.bpt, bs.cpt, bs.dpt };
    int mods[4] = { b.amod, b.bmod, b.cmod, b.dmod };
    u16 dats[3] = { b.adat, b.bdat, b.cdat };
    for (int c = 0; c < 4; c++)
    {
        bool on = b.bltcon0 & (0x800 >> c);
        std::string text = std::format("{}  {}    ${:06x}    {}  {:6}  {}", "ABCD"[c], on ? "on " : "off", starts[c],
            b.seq == bs.count ? std::format("${:06x}", nows[c]) : std::string("       "), mods[c],
            c < 3 ? std::format("${:04x}{}", dats[c], on ? "" : " (constant)") : std::string(""));
        fr.RenderText(renderer, text, on ? s_channelColors[c] : tp.Col(ThemeColor::TextComment), x, y, FontType::Text);
        y += LINE_HEIGHT;
    }
    (void)cw;
    y += GFX_SECTION_GAP / 2;
    return PaintBlitImages(renderer, b, running, x, y);
}

// each channel's memory as a bitmap (bit set: the channel's colour). While stopped at the start the sources are what will
// be blitted and D what is there before; at the end D is the result. Running, the memory is as it was at the last frame.
int BlitterWindow::PaintBlitImages(SDL_Renderer* renderer, const maduae_blit& b, bool running, int x, int y)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    auto& bs = m_g.m_blitter;
    bool line = b.bltcon1 & 1;
    bool desc = !line && (b.bltcon1 & 2);
    u32 starts[4] = { b.apt, b.bpt, b.cpt, b.dpt };
    int mods[4] = { b.amod, b.bmod, b.cmod, b.dmod };

    if (line)
    {
        // a line: the bitplane around its start, rows the C / D modulo apart, the start pixel marked
        int stride = b.cmod > 0 && b.cmod <= 256 ? b.cmod : 40;
        int len = Clamp(b.height, 1, GFX_LINE_MAX);
        int w = 2 * len + 1, h = 2 * len + 1;
        u32 low = b.cpt - (u32)(len * stride) - (u32)(len / 8 + 4);
        u32 length = (u32)(2 * len * stride) + (u32)(len / 4 + 10);
        WatchMemory(m_watches[3], low & ~1u, length);
        for (int c = 0; c < 3; c++)
            WatchMemory(m_watches[c], 0, 0);
        auto& wd = m_watches[3];
        int ash = b.bltcon0 >> 12;
        std::vector<u32> px((size_t)w * h);
        for (int r = 0; r < h; r++)
            for (int cx = 0; cx < w; cx++)
            {
                int bitx = ash + cx - len;          // pixel from the start word's first pixel
                int byteOff = bitx >= 0 ? bitx / 8 : -((-bitx + 7) / 8);
                int bit = bitx - byteOff * 8;
                u32 addr = b.cpt + (u32)((r - len) * stride) + (u32)byteOff;
                u16 word = Word(wd, addr & ~1u);
                u8 byte = (addr & 1) ? (u8)word : (u8)(word >> 8);
                bool set = (byte >> (7 - bit)) & 1;
                px[(size_t)r * w + cx] = set ? 0xfff0f0f0 : 0xff202028;
            }
        px[(size_t)len * w + len] = 0xffffe000;      // the start pixel
        fr.RenderText(renderer, std::format("D: the bitplane around the line's start (rows {} bytes apart), the start pixel in yellow", stride),
            tp.Col(ThemeColor::TextLabel), x, y, FontType::Text);
        y += LINE_HEIGHT;
        int scale = Clamp(GFX_IMAGE_MAX / w, 1, 4);
        DrawImage(renderer, px, w, h, x, y, scale);
        return y + h * scale + 4;
    }

    int W = Max(b.width, 1), H = Max(b.height, 1);
    int pw = W * 16;
    int scale = Clamp(GFX_IMAGE_MAX / 2 / pw, 1, 4);
    int imgX = x;
    int rowH = 0;
    int maxRight = m_clientArea.x + m_clientArea.w - m_clientContentOffset.x;
    for (int c = 0; c < 4; c++)
    {
        bool on = b.bltcon0 & (0x800 >> c);
        if (!on)
        {
            WatchMemory(m_watches[c], 0, 0);
            continue;
        }
        // the channel's words: row r, word i at pt + r * stride + 2i (descending: pt - that); drawn as memory lies
        int stride = W * 2 + mods[c];
        int64_t a0 = starts[c];
        int64_t a1 = desc ? (int64_t)starts[c] - ((int64_t)(H - 1) * stride + (W - 1) * 2) : (int64_t)starts[c] + (int64_t)(H - 1) * stride + (W - 1) * 2;
        // a negative modulo can put rows below the first: take the lowest and highest corners either way
        int64_t r1 = desc ? (int64_t)starts[c] - (W - 1) * 2 : (int64_t)starts[c] + (W - 1) * 2;
        int64_t r2 = desc ? (int64_t)starts[c] - (int64_t)(H - 1) * stride : (int64_t)starts[c] + (int64_t)(H - 1) * stride;
        int64_t low = (std::min)({ a0, a1, r1, r2 }), high = (std::max)({ a0, a1, r1, r2 }) + 2;
        u32 length = (u32)(std::min)(high - low, (int64_t)GFX_REGION_MAX);
        WatchMemory(m_watches[c], (u32)low, length);
        auto& w = m_watches[c];
        int shownH = H;
        if ((int64_t)H * pw > 1024 * 1024)
            shownH = 1024 * 1024 / pw;
        std::vector<u32> px((size_t)pw * shownH);
        SDL_Color col = s_channelColors[c];
        u32 on1 = 0xff000000 | (col.r << 16) | (col.g << 8) | col.b;
        u32 dim1 = 0xff000000 | ((col.r / 3) << 16) | ((col.g / 3) << 8) | (col.b / 3);
        for (int r = 0; r < shownH; r++)
        {
            for (int i = 0; i < W; i++)
            {
                int64_t off = (int64_t)r * stride + i * 2;
                u32 addr = (u32)(desc ? (int64_t)starts[c] - off : (int64_t)starts[c] + off);
                u16 word = Word(w, addr);
                // A's first / last word masks: masked out bits drawn dim
                u16 mask = 0xffff;
                if (c == 0)
                {
                    // the blit's first word of a line gets AFWM, its last ALWM (both, when the line is one word)
                    if (i == 0)
                        mask &= b.afwm;
                    if (i == W - 1)
                        mask &= b.alwm;
                }
                // descending: the blit's row 0 / word 0 is the bottom right of the picture
                int py = desc ? shownH - 1 - r : r;
                int wx = desc ? W - 1 - i : i;
                for (int bit = 0; bit < 16; bit++)
                {
                    bool set = (word >> (15 - bit)) & 1;
                    bool masked = !((mask >> (15 - bit)) & 1);
                    u32 p = set ? (masked ? dim1 : on1) : (masked ? 0xff101014 : 0xff202028);
                    px[(size_t)py * pw + wx * 16 + bit] = p;
                }
            }
        }
        // running (cycle exact): the lines done so far tinted, the line being done outlined
        if (running && bs.cycleExact)
        {
            for (int r = 0; r < Min(bs.vcounter, shownH); r++)
            {
                int py = desc ? shownH - 1 - r : r;
                for (int p = 0; p < pw; p++)
                {
                    u32& v = px[(size_t)py * pw + p];
                    v = (v & 0xff00ff00) | ((v & 0x00ff0000) / 2 & 0x00ff0000) | 0x00000060;
                }
            }
        }

        int iw = pw * scale, ih = shownH * scale;
        if (imgX != x && imgX + iw > maxRight)
        {
            imgX = x;
            y += rowH + LINE_HEIGHT;
            rowH = 0;
        }
        std::string label = std::format("{}  ${:06x}  {} bytes per line{}", "ABCD"[c], starts[c], stride, c == 3 ? (b.done ? "  (after)" : "  (before)") : "");
        if (shownH < H)
            label += std::format("  first {} lines", shownH);
        fr.RenderText(renderer, label, col, imgX, y, FontType::Text);
        DrawImage(renderer, px, pw, shownH, imgX, y + LINE_HEIGHT, scale);
        if (running && bs.cycleExact && bs.vcounter < shownH)
        {
            int py = desc ? shownH - 1 - bs.vcounter : bs.vcounter;
            int wx = desc ? W - 1 - bs.hcounter : bs.hcounter;
            SDL_FRect cur = { (float)(imgX + wx * 16 * scale), (float)(y + LINE_HEIGHT + py * scale), (float)(16 * scale), (float)scale };
            SDL_SetRenderDrawColor(renderer, 255, 230, 0, 255);
            SDL_FRect box = { cur.x - 1, cur.y - 1, cur.w + 2, cur.h + 2 };
            SDL_RenderRect(renderer, &box);
        }
        rowH = Max(rowH, ih);
        imgX += Max(iw, (int)label.size() * FontRenderer::Instance().GetCharactorWidth(FontType::Text, '0')) + 24;
    }
    if (!(b.bltcon0 & 0xf00))
    {
        fr.RenderText(renderer, "no channels on: nothing read or written", tp.Col(ThemeColor::TextComment), x, y, FontType::Text);
        return y + LINE_HEIGHT;
    }
    return y + LINE_HEIGHT + rowH + 4;
}

bool BlitterWindow::HandleEvent(SDL_Event* e)
{
    auto& bridge = UaeBridge::Instance();
    auto& bs = m_g.m_blitter;
    if (e->type == SDL_EVENT_KEY_DOWN)
    {
        switch (e->key.key)
        {
            case SDLK_F10:
                m_selectedSeq = 0;
                bridge.BlitStep((e->key.mod & SDL_KMOD_SHIFT) != 0);
                return true;
            case SDLK_F9:
                ToggleBreakOnStart();
                return true;
            case SDLK_F5:
                if (bridge.HasStopped())
                    bridge.Continue();
                return true;
            case SDLK_UP:
            case SDLK_DOWN:
            {
                if (!bs.count)
                    return true;
                u32 seq = m_selectedSeq ? m_selectedSeq : bs.count;
                u32 oldest = bs.count > MADUAE_BLIT_HISTORY ? bs.count - MADUAE_BLIT_HISTORY + 1 : 1;
                if (e->key.key == SDLK_UP)
                    seq = seq > oldest ? seq - 1 : oldest;
                else
                    seq = seq + 1;
                m_selectedSeq = seq >= bs.count ? 0 : seq;
                return true;
            }
            case SDLK_HOME:
                m_selectedSeq = 0;
                return true;
        }
    }
    if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button == SDL_BUTTON_LEFT && m_clientArea.Contains((int)e->button.x, (int)e->button.y))
    {
        int my = (int)e->button.y;
        if (m_breakRowY >= 0 && my >= m_breakRowY && my < m_breakRowY + LINE_HEIGHT)
        {
            ToggleBreakOnStart();
            return true;
        }
        for (auto& [ry, seq] : m_historyRows)
            if (my >= ry && my < ry + LINE_HEIGHT)
            {
                m_selectedSeq = seq == bs.count ? 0 : seq;
                return true;
            }
    }
    return WindowBase::HandleEvent(e);
}

void BlitterWindow::SaveTokens(std::vector<std::string>& layoutTokens)
{
    layoutTokens.push_back("BLITTER");
}

// "GRAPHICS": the window these three came from
bool BlitterWindow::CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx)
{
    if (layoutTokens[idx] != "BLITTER" && layoutTokens[idx] != "GRAPHICS")
        return false;

    idx++;
    layout->m_tabs.push_back(new BlitterWindow);
    return true;
}

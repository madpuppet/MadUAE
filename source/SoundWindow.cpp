#include "common.h"
#include "SoundWindow.h"
#include "FontRenderer.h"
#include "Application.h"
#include <algorithm>
#include <cmath>
#include <format>

#define SND_SCOPE_W 512             // scope width (pixels, one output sample each)
#define SND_SCOPE_H 80
#define SND_SAMPLE_W 512            // the sample in memory
#define SND_METER_W 120
#define SND_SAMPLE_MAX 0x10000      // most bytes of a sample drawn (longer ones are cut)
#define SND_FULL_SCALE 8192         // a channel's part of the mix at full volume (sample 127 or -128 * 64)

// custom register offsets of channel 0 (channel n: + n * 0x10)
enum { R_AUD0LCH = 0x0a0, R_AUD0LEN = 0x0a4, R_AUD0PER = 0x0a6, R_AUD0VOL = 0x0a8, R_AUD0DAT = 0x0aa, R_ADKCON = 0x09e };

static const SDL_Color s_chanColors[4] = { { 240, 110, 110, 255 }, { 110, 220, 120, 255 }, { 110, 160, 250, 255 }, { 240, 210, 90, 255 } };

// the period as a note, if it is close to one: ProTracker's C-1 is period 856 (C-2 428, C-3 214)
static std::string NoteName(int per)
{
    if (per <= 0)
        return "";
    static const char* names[12] = { "C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-" };
    double semis = 12.0 * std::log2(856.0 / per);
    double n = std::round(semis);
    if (std::fabs(semis - n) > 0.2)
        return "";
    int ni = (int)n;
    int octave = 1 + (int)std::floor(ni / 12.0);
    int note = ((ni % 12) + 12) % 12;
    return std::format("{}{}", names[note], octave);
}

SoundWindow::SoundWindow() : ChipWindow("Sound", 4)
{
}

// muting belongs to the window: closing it lets every channel be heard again
SoundWindow::~SoundWindow()
{
    if (m_mask != 15 && UaeBridge::Exists())
        UaeBridge::Instance().SetAudioMask(15);
}

std::string SoundWindow::HeaderHint() const
{
    return "1-4 or a click on a channel's box mute / unmute it";
}

void SoundWindow::ToggleMute(int ch)
{
    m_mask ^= 1 << ch;
    UaeBridge::Instance().SetAudioMask(m_mask);
}

void SoundWindow::HashState(const UaeGraphics& g, const Hash& hash)
{
    UaeBridge::Instance().GetAudio(m_tickAudio);
    auto& a = m_tickAudio.m_audio;
    hash(&m_tickAudio.m_valid, sizeof m_tickAudio.m_valid);
    hash(&a.scopeCount, sizeof a.scopeCount);
    hash(&a.ch, sizeof a.ch);
    hash(&a.adkcon, sizeof a.adkcon);
    hash(&a.ledFilter, sizeof a.ledFilter);
    hash(&g.m_gfx.writer[R_AUD0LCH >> 1], sizeof(u32) * 0x20);
    hash(&m_mask, sizeof m_mask);
}

// the loudest the channel got in the latest frame's samples (0..SND_FULL_SCALE)
int SoundWindow::Peak(int ch) const
{
    auto& a = m_audio.m_audio;
    int n = (std::min)((int)a.scopeCount, (std::max)(a.sampleRate / 50, 1));
    n = (std::min)(n, MADUAE_AUDIO_SCOPE);
    int peak = 0;
    for (int i = 1; i <= n; i++)
        peak = (std::max)(peak, std::abs((int)a.scope[ch][(a.scopeCount - i) % MADUAE_AUDIO_SCOPE]));
    return peak;
}

int SoundWindow::PaintBody(SDL_Renderer* renderer, int x, int y)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    UaeBridge::Instance().GetAudio(m_audio);
    auto& a = m_audio.m_audio;
    if (!m_audio.m_valid)
        return y;

    u16 dmacon = m_g.m_gfx.dmacon;
    fr.RenderText(renderer, std::format("PAULA  {} clock   output {} Hz   DMA {}   filter {}   ADKCON {:04x} {}", a.pal ? "PAL" : "NTSC",
        a.sampleRate, (dmacon & 0x200) ? std::format("on (AUD {}{}{}{})", (dmacon & 1) ? "0" : "-", (dmacon & 2) ? "1" : "-",
        (dmacon & 4) ? "2" : "-", (dmacon & 8) ? "3" : "-") : std::string("off (DMAEN clear)"),
        a.ledFilter ? "on" : "off", a.adkcon,
        ChipFlags(a.adkcon & 0xff, { { 0, "0>1 vol" }, { 1, "1>2 vol" }, { 2, "2>3 vol" }, { 4, "0>1 per" }, { 5, "1>2 per" }, { 6, "2>3 per" } })),
        tp.Col(ThemeColor::TextHighlight), x, y, FontType::Text);
    y += LINE_HEIGHT;
    fr.RenderText(renderer, "channels 0 and 3 play on the left, 1 and 2 on the right. The scope shows what each puts into the mix; the sample is the one DMA is playing, the marker where it fetches next.",
        tp.Col(ThemeColor::TextComment), x, y, FontType::Text);
    y += LINE_HEIGHT + GFX_SECTION_GAP;

    for (int ch = 0; ch < 4; ch++)
        y = PaintChannel(renderer, ch, x, y) + GFX_SECTION_GAP;
    return y;
}

int SoundWindow::PaintChannel(SDL_Renderer* renderer, int ch, int x, int y)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    int cw = fr.GetCharactorWidth(FontType::Text, '0');
    auto& a = m_audio.m_audio;
    auto& c = a.ch[ch];
    SDL_Color col = s_chanColors[ch];
    bool muted = (m_mask & (1 << ch)) == 0;

    // title: the mute box, the name, what it is doing, the level
    SDL_FRect box = { (float)x, (float)(y + 4), (float)(LINE_HEIGHT - 8), (float)(LINE_HEIGHT - 8) };
    m_muteBox[ch] = box;
    SDL_SetRenderDrawColor(renderer, col.r, col.g, col.b, 255);
    if (muted)
        SDL_RenderRect(renderer, &box);
    else
        SDL_RenderFillRect(renderer, &box);
    const char* what = c.state == 0 ? "idle" : (c.state == 1 || c.state == 5) ? "starting" : c.dma ? "playing" : "playing (CPU writes AUDxDAT)";
    std::string title = std::format("AUD{}  {}  {}{}{}{}", ch, ch == 0 || ch == 3 ? "left " : "right", what, c.dma ? ", DMA on" : ", DMA off",
        c.irq ? ", interrupt pending" : "", muted ? "   MUTED" : "");
    fr.RenderText(renderer, title, tp.Col(muted ? ThemeColor::TextComment : ThemeColor::TextHighlight), x + LINE_HEIGHT, y, FontType::Text);

    // level meter after the title
    int mx = x + LINE_HEIGHT + cw * 64;
    SDL_FRect meter = { (float)mx, (float)(y + 6), (float)SND_METER_W, (float)(LINE_HEIGHT - 12) };
    SDL_SetRenderDrawColor(renderer, 40, 40, 48, 255);
    SDL_RenderFillRect(renderer, &meter);
    int peak = Peak(ch);
    SDL_FRect level = meter;
    level.w = (float)(SND_METER_W * (std::min)(peak, SND_FULL_SCALE) / SND_FULL_SCALE);
    SDL_SetRenderDrawColor(renderer, col.r, col.g, col.b, 255);
    SDL_RenderFillRect(renderer, &level);
    SDL_SetRenderDrawColor(renderer, 90, 90, 100, 255);
    SDL_RenderRect(renderer, &meter);
    y += LINE_HEIGHT;

    // registers
    int base = ch * 0x10;
    int clock = a.pal ? 3546895 : 3579545;
    int len = c.len ? c.len : 0x10000;
    u32 playStart = c.playStart ? c.playStart : c.lc;
    int playLen = c.playStart ? (c.playLen ? c.playLen : 0x10000) : len;
    int done = c.state >= 2 ? playLen - c.wlen : 0;
    bool nextLoop = playStart != c.lc || playLen != len;     // LC / LEN already set for the next loop
    std::string per = c.per ? std::format("{} Hz", clock / c.per) : "";
    std::string note = NoteName(c.per);
    if (!note.empty())
        per += "  " + note;
    std::string attach;
    if (c.attachVol)
        attach += std::format("  modulates AUD{}'s volume", ch + 1);
    if (c.attachPer)
        attach += std::format("  modulates AUD{}'s period", ch + 1);
    if (nextLoop)
        RegRow(renderer, x, y, "LC", R_AUD0LCH + base, std::format("${:06x}", c.lc),
            std::format("next loop; playing ${:06x} ({} words), now ${:06x}, word {}", playStart, playLen, c.pt, done));
    else
        RegRow(renderer, x, y, "LC", R_AUD0LCH + base, std::format("${:06x}", c.lc),
            std::format("now ${:06x}, word {} of {}", c.pt, done, len));
    y += LINE_HEIGHT;
    RegRow(renderer, x, y, "LEN", R_AUD0LEN + base, std::format("${:04x}", c.len),
        std::format("{} words, {} bytes{}", len, len * 2, nextLoop ? " (next loop)" : ""));
    y += LINE_HEIGHT;
    RegRow(renderer, x, y, "PER", R_AUD0PER + base, std::format("${:04x}", c.per), per);
    y += LINE_HEIGHT;
    RegRow(renderer, x, y, "VOL", R_AUD0VOL + base, std::format("{}", c.vol), std::format("{}%{}", c.vol * 100 / 64, attach));
    y += LINE_HEIGHT;
    RegRow(renderer, x, y, "DAT", R_AUD0DAT + base, std::format("${:04x}", c.dat),
        std::format("{} {}", (int)(int8_t)(c.dat >> 8), (int)(int8_t)(c.dat & 0xff)));
    y += LINE_HEIGHT + 4;

    // the scope and the sample side by side
    fr.RenderText(renderer, "scope", tp.Col(ThemeColor::TextLabel), x, y, FontType::Text);
    fr.RenderText(renderer, "sample", tp.Col(ThemeColor::TextLabel), x + SND_SCOPE_W + 24, y, FontType::Text);
    y += LINE_HEIGHT;
    PaintScope(renderer, ch, x, y, SND_SCOPE_W, SND_SCOPE_H);
    PaintSample(renderer, ch, x + SND_SCOPE_W + 24, y, SND_SAMPLE_W, SND_SCOPE_H);
    return y + SND_SCOPE_H + 4;
}

// the latest output samples, lined up on a rising zero crossing so a steady note stands still
void SoundWindow::PaintScope(SDL_Renderer* renderer, int ch, int x, int y, int w, int h)
{
    auto& a = m_audio.m_audio;
    SDL_FRect frame = { (float)x, (float)y, (float)w, (float)h };
    SDL_SetRenderDrawColor(renderer, 24, 24, 30, 255);
    SDL_RenderFillRect(renderer, &frame);
    SDL_SetRenderDrawColor(renderer, 60, 60, 70, 255);
    SDL_RenderLine(renderer, (float)x, (float)(y + h / 2), (float)(x + w - 1), (float)(y + h / 2));

    u32 count = a.scopeCount;
    u32 have = (std::min)(count, (u32)MADUAE_AUDIO_SCOPE);
    if (have > (u32)w)
    {
        auto at = [&](u32 i) { return (int)a.scope[ch][i % MADUAE_AUDIO_SCOPE]; };
        u32 oldest = count - have;
        u32 start = count - w;
        for (u32 s = count - w; s > oldest + 1; s--)
            if (at(s - 1) <= 0 && at(s) > 0)
            {
                start = s;
                break;
            }
        std::vector<SDL_FPoint> pts(w);
        for (int i = 0; i < w; i++)
        {
            int v = std::clamp(at(start + i), -SND_FULL_SCALE, SND_FULL_SCALE);
            pts[i] = { (float)(x + i), (float)(y + h / 2) - (float)v * (h / 2 - 2) / SND_FULL_SCALE };
        }
        SDL_Color col = s_chanColors[ch];
        SDL_SetRenderDrawColor(renderer, col.r, col.g, col.b, 255);
        SDL_RenderLines(renderer, pts.data(), w);
    }
    SDL_SetRenderDrawColor(renderer, 90, 90, 100, 255);
    SDL_FRect border = { frame.x - 1, frame.y - 1, frame.w + 2, frame.h + 2 };
    SDL_RenderRect(renderer, &border);
}

// the sample in memory (LC, LEN words) squeezed to the width, each column its lowest to highest byte, and where DMA is
void SoundWindow::PaintSample(SDL_Renderer* renderer, int ch, int x, int y, int w, int h)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    auto& c = m_audio.m_audio.ch[ch];
    SDL_FRect frame = { (float)x, (float)y, (float)w, (float)h };
    SDL_SetRenderDrawColor(renderer, 24, 24, 30, 255);
    SDL_RenderFillRect(renderer, &frame);
    SDL_SetRenderDrawColor(renderer, 60, 60, 70, 255);
    SDL_RenderLine(renderer, (float)x, (float)(y + h / 2), (float)(x + w - 1), (float)(y + h / 2));

    // the sample playing (DMA's latest start or loop), else what LC / LEN say
    u32 start = c.playStart ? c.playStart : c.lc;
    int words = c.playStart ? c.playLen : c.len;
    u32 bytes = (u32)(words ? words : 0x10000) * 2;
    bool cut = bytes > SND_SAMPLE_MAX;
    bytes = (std::min)(bytes, (u32)SND_SAMPLE_MAX);
    auto& watch = m_watches[ch];
    if (start && (c.state || c.dma))
    {
        WatchMemory(watch, start, bytes);
        auto& m = watch.m_watch.m_memory;
        if (watch.m_watch.m_addr == start && m.size() >= bytes)
        {
            SDL_Color col = s_chanColors[ch];
            SDL_SetRenderDrawColor(renderer, col.r, col.g, col.b, 255);
            auto ypos = [&](int v) { return (float)(y + h / 2) - (float)v * (h / 2 - 2) / 128.0f; };
            for (int i = 0; i < w; i++)
            {
                u32 b0 = (u32)((u64)i * bytes / w);
                u32 b1 = (std::max)(b0 + 1, (u32)((u64)(i + 1) * bytes / w));
                int lo = 127, hi = -128;
                for (u32 b = b0; b < b1 && b < bytes; b++)
                {
                    int v = (int8_t)m[b];
                    lo = (std::min)(lo, v);
                    hi = (std::max)(hi, v);
                }
                if (lo > hi)
                    continue;
                SDL_RenderLine(renderer, (float)(x + i), ypos(hi), (float)(x + i), ypos(lo));
            }
            // where DMA fetches next
            if (c.pt >= start && c.pt - start < bytes)
            {
                float px = (float)(x + (u64)(c.pt - start) * w / bytes);
                SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
                SDL_RenderLine(renderer, px, (float)y, px, (float)(y + h - 1));
            }
        }
    }
    else
        fr.RenderText(renderer, "not playing", tp.Col(ThemeColor::TextComment), x + 6, y + 4, FontType::Text);
    if (cut)
        fr.RenderText(renderer, std::format("first {} KB", SND_SAMPLE_MAX / 1024), tp.Col(ThemeColor::TextComment), x + 6, y + h - LINE_HEIGHT, FontType::Text);
    SDL_SetRenderDrawColor(renderer, 90, 90, 100, 255);
    SDL_FRect border = { frame.x - 1, frame.y - 1, frame.w + 2, frame.h + 2 };
    SDL_RenderRect(renderer, &border);
}

bool SoundWindow::HandleEvent(SDL_Event* e)
{
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.key >= SDLK_1 && e->key.key <= SDLK_4 && !(e->key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT)))
    {
        ToggleMute((int)(e->key.key - SDLK_1));
        return true;
    }
    if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button == SDL_BUTTON_LEFT && m_clientArea.Contains((int)e->button.x, (int)e->button.y))
    {
        SDL_FPoint p = { e->button.x, e->button.y };
        for (int ch = 0; ch < 4; ch++)
            if (SDL_PointInRectFloat(&p, &m_muteBox[ch]))
            {
                ToggleMute(ch);
                return true;
            }
    }
    return WindowBase::HandleEvent(e);
}

void SoundWindow::SaveTokens(std::vector<std::string>& layoutTokens)
{
    layoutTokens.push_back("SOUND");
}

bool SoundWindow::CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx)
{
    if (layoutTokens[idx] != "SOUND")
        return false;

    idx++;
    layout->m_tabs.push_back(new SoundWindow);
    return true;
}

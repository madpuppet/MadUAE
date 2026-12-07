#include "common.h"
#include "SpriteWindow.h"
#include "FontRenderer.h"
#include "Application.h"
#include <algorithm>
#include <format>

#define GFX_SPRITE_MAX_LINES 128        // a sprite picture is cut after this many lines

SpriteWindow::SpriteWindow() : ChipWindow("Sprites", 8)
{
}

int SpriteWindow::PaintBody(SDL_Renderer* renderer, int x, int y)
{
    return PaintSprites(renderer, x, y);
}

void SpriteWindow::HashState(const UaeGraphics& g, const Hash& hash)
{
    hash(&g.m_gfx, sizeof g.m_gfx);
}

int SpriteWindow::PaintSprites(SDL_Renderer* renderer, int x, int y)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    auto& g = m_g.m_gfx;
    int cw = fr.GetCharactorWidth(FontType::Text, '0');
    int width = GET_SPRITEWIDTH(g.fmode);
    int wpf = width / 16;           // words per fetch

    fr.RenderText(renderer, std::format("SPRITES  {} pixels wide, DMA {}   (pictures: the first sprite of each list, from where SPRxPT was set)",
        width, (g.dmacon & 0x220) == 0x220 ? "on" : "off"), tp.Col(ThemeColor::TextHighlight), x, y, FontType::Text);
    y += LINE_HEIGHT;

    struct Picture
    {
        std::vector<u32> m_px;
        int m_lines = 0;
        int m_allLines = 0;
    };
    Picture pictures[8];
    for (int i = 0; i < 8; i++)
    {
        auto& s = g.sprites[i];
        int ptReg = R_SPR0PTH + i * 4;
        u32 start = ((u32)g.regs[ptReg >> 1] << 16) | g.regs[(ptReg >> 1) + 1];
        // the list's first control words (a fetch each: POS, CTL), then two fetches a line (DATA, DATB)
        WatchMemory(m_watches[i], start, (u32)(4 * wpf + GFX_SPRITE_MAX_LINES * 4 * wpf));
        auto& w = m_watches[i];
        u16 pos = Word(w, start), ctl = Word(w, start + 2 * wpf);
        int vs = (pos >> 8) | ((ctl & 4) << 6) | ((ctl & 0x40) << 3);
        int ve = (ctl >> 8) | ((ctl & 2) << 7) | ((ctl & 0x20) << 4);
        int hs = ((pos & 0xff) << 1) | (ctl & 1);
        int lines = Clamp(ve - vs, 0, 256);
        bool attached = (ctl & 0x80) && (i & 1);

        int live = s.vstop - s.vstart;
        std::string text = std::format("SPR{}  set ${:06x} now ${:06x}   x {:3} lines {:3} - {:3} ({:3})  {}{}", i, start, s.pt, hs, vs, ve, lines,
            s.dmaState ? "fetching" : "        ", attached ? "  attached to " + std::to_string(i - 1) : "");
        if (live > 0 && (s.vstart != vs || s.vstop != ve))
            text += std::format("   now lines {} - {}", s.vstart, s.vstop);
        fr.RenderText(renderer, text, tp.Col(start ? ThemeColor::TextGeneral : ThemeColor::TextComment), x, y, FontType::Text);

        // picture: two bit planes, the sprite pair's four colours (colour 0 shows dark)
        if (start && lines > 0)
        {
            int bank = g.aga ? ((i & 1) ? (g.bplcon4 & 15) : (g.bplcon4 >> 4) & 15) * 16 : 16;
            int base = bank + (i / 2) * 4;
            int shown = Min(lines, GFX_SPRITE_MAX_LINES);
            auto& px = pictures[i].m_px;
            pictures[i].m_lines = shown;
            pictures[i].m_allLines = lines;
            px.resize((size_t)width * shown);
            for (int l = 0; l < shown; l++)
            {
                u32 row = start + 4 * wpf + (u32)l * 4 * wpf;
                for (int k = 0; k < wpf; k++)
                {
                    u16 a = Word(w, row + 2 * k), b = Word(w, row + 2 * wpf + 2 * k);
                    for (int bit = 0; bit < 16; bit++)
                    {
                        int c = ((a >> (15 - bit)) & 1) | (((b >> (15 - bit)) & 1) << 1);
                        px[(size_t)l * width + k * 16 + bit] = c ? 0xff000000 | g.colors[(base + c) & 255] : 0xff202028;
                    }
                }
            }
        }
        y += LINE_HEIGHT;
    }

    // the pictures side by side
    int scale = width <= 16 ? 3 : width <= 32 ? 2 : 1;
    int cellW = Max(width * scale, cw * 6) + 16;
    int tallest = 0;
    y += 4;
    for (int i = 0; i < 8; i++)
    {
        int px = x + i * cellW;
        auto& p = pictures[i];
        fr.RenderText(renderer, p.m_lines < p.m_allLines ? std::format("{} (cut)", i) : std::format("{}", i), tp.Col(ThemeColor::TextLabel), px, y, FontType::Text);
        if (p.m_lines)
        {
            DrawImage(renderer, p.m_px, width, p.m_lines, px, y + LINE_HEIGHT, scale);
            tallest = Max(tallest, p.m_lines * scale);
        }
        else
            fr.RenderText(renderer, "-", tp.Col(ThemeColor::TextComment), px, y + LINE_HEIGHT, FontType::Text);
    }
    return y + LINE_HEIGHT + Max(tallest, LINE_HEIGHT) + 4;
}

void SpriteWindow::SaveTokens(std::vector<std::string>& layoutTokens)
{
    layoutTokens.push_back("SPRITES");
}

bool SpriteWindow::CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx)
{
    if (layoutTokens[idx] != "SPRITES")
        return false;

    idx++;
    layout->m_tabs.push_back(new SpriteWindow);
    return true;
}

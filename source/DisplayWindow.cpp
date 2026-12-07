#include "common.h"
#include "DisplayWindow.h"
#include "FontRenderer.h"
#include "Application.h"
#include <algorithm>
#include <format>

DisplayWindow::DisplayWindow() : ChipWindow("Display", 0)
{
}

int DisplayWindow::PaintBody(SDL_Renderer* renderer, int x, int y)
{
    return PaintDisplay(renderer, x, y);
}

void DisplayWindow::HashState(const UaeGraphics& g, const Hash& hash)
{
    hash(&g.m_gfx, sizeof g.m_gfx);
}

int DisplayWindow::PaintDisplay(SDL_Renderer* renderer, int x, int y)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    auto& g = m_g.m_gfx;
    int cw = fr.GetCharactorWidth(FontType::Text, '0');

    fr.RenderText(renderer, std::format("DISPLAY{}", g.aga ? "  (AGA)" : ""), tp.Col(ThemeColor::TextHighlight), x, y, FontType::Text);
    y += LINE_HEIGHT;

    RegRow(renderer, x, y, "DMACON", R_DMACON, std::format("${:04x}", g.dmacon),
        (g.dmacon & 0x200) ? "DMA on: " + ChipFlags(g.dmacon, { { 8, "bitplanes" }, { 7, "copper" }, { 6, "blitter" }, { 5, "sprites" }, { 4, "disk" },
            { 10, "blitter-priority" } }) : std::string("all DMA off (DMAEN clear)"));
    y += LINE_HEIGHT;

    u16 c0 = g.bplcon0;
    int planes = ((c0 >> 12) & 7) | ((c0 & 0x10) ? 8 : 0);
    const char* res = (c0 & 0x40) ? "super hires" : (c0 & 0x8000) ? "hires" : "lores";
    std::string mode = std::format("{} planes, {}", planes, res);
    if (c0 & 0x800)
        mode += ", HAM";
    if (c0 & 0x400)
        mode += ", dual playfield";
    if (planes == 6 && !(c0 & 0xc00) && !(g.bplcon2 & 0x200))
        mode += ", extra half-brite";
    if (c0 & 4)
        mode += ", interlaced";
    mode += "   " + ChipFlags(c0, { { 9, "COLOR" }, { 8, "GAUD" }, { 7, "UHRES" }, { 5, "BYPASS" }, { 3, "LPEN" }, { 1, "ERSY" }, { 0, "ECSENA" } });
    RegRow(renderer, x, y, "BPLCON0", R_BPLCON0, std::format("${:04x}", c0), mode);
    y += LINE_HEIGHT;
    RegRow(renderer, x, y, "BPLCON1", R_BPLCON1, std::format("${:04x}", g.bplcon1),
        std::format("scroll: playfield 1 {}, playfield 2 {} (lores pixels)", g.bplcon1 & 15, (g.bplcon1 >> 4) & 15));
    y += LINE_HEIGHT;
    RegRow(renderer, x, y, "BPLCON2", R_BPLCON2, std::format("${:04x}", g.bplcon2),
        std::format("{} in front   sprite priority: playfield 1 {}, playfield 2 {}{}", (g.bplcon2 & 0x40) ? "playfield 2" : "playfield 1",
            g.bplcon2 & 7, (g.bplcon2 >> 3) & 7, (g.bplcon2 & 0x200) ? "   KILLEHB" : ""));
    y += LINE_HEIGHT;
    static const char* spres[] = { "default", "lores", "hires", "super hires" };
    RegRow(renderer, x, y, "BPLCON3", R_BPLCON3, std::format("${:04x}", g.bplcon3),
        std::format("colour bank {}{}, playfield 2 colours +{}, sprites {}   {}", g.bplcon3 >> 13, (g.bplcon3 & 0x200) ? " (low nibbles)" : "",
            (g.bplcon3 >> 10) & 7 ? 1 << ((g.bplcon3 >> 10) & 7) : 0, spres[(g.bplcon3 >> 6) & 3],
            ChipFlags(g.bplcon3, { { 5, "BRDRBLNK" }, { 4, "BRDNTRAN" }, { 1, "BRDSPRT" }, { 0, "EXTBLKEN" } })));
    y += LINE_HEIGHT;
    RegRow(renderer, x, y, "BPLCON4", R_BPLCON4, std::format("${:04x}", g.bplcon4),
        std::format("bitplane colours xor ${:02x}, even sprites colour {}, odd sprites colour {}", g.bplcon4 >> 8, ((g.bplcon4 >> 4) & 15) * 16,
            (g.bplcon4 & 15) * 16));
    y += LINE_HEIGHT;

    // display window: OCS works out the high bits, ECS / AGA take them from DIWHIGH when it has been written
    int hstart = g.diwstrt & 0xff, vstart = (g.diwstrt >> 8) & 0xff;
    int hstop = (g.diwstop & 0xff) | 0x100, vstop = ((g.diwstop >> 8) & 0xff) | ((g.diwstop & 0x8000) ? 0 : 0x100);
    if (g.diwhigh)
    {
        vstart |= (g.diwhigh & 7) << 8;
        hstart |= ((g.diwhigh >> 5) & 1) << 8;
        vstop = ((g.diwstop >> 8) & 0xff) | (((g.diwhigh >> 8) & 7) << 8);
        hstop = (g.diwstop & 0xff) | (((g.diwhigh >> 13) & 1) << 8);
    }
    RegRow(renderer, x, y, "DIWSTRT", R_DIWSTRT, std::format("${:04x}", g.diwstrt & 0xffff),
        std::format("display window: x {} - {} ({} lores pixels), lines {} - {} ({} lines){}", hstart, hstop, hstop - hstart, vstart, vstop,
            vstop - vstart, g.diwhigh ? std::format("   DIWHIGH ${:04x}", g.diwhigh & 0xffff) : ""));
    y += LINE_HEIGHT;
    RegRow(renderer, x, y, "DIWSTOP", R_DIWSTOP, std::format("${:04x}", g.diwstop & 0xffff), "");
    y += LINE_HEIGHT;
    RegRow(renderer, x, y, "DDFSTRT", R_DDFSTRT, std::format("${:04x}", g.ddfstrt),
        std::format("bitplane fetch: colour clocks ${:02x} - ${:02x}", g.ddfstrt, g.ddfstop));
    y += LINE_HEIGHT;
    RegRow(renderer, x, y, "DDFSTOP", R_DDFSTOP, std::format("${:04x}", g.ddfstop), "");
    y += LINE_HEIGHT;
    RegRow(renderer, x, y, "BPL1MOD", R_BPL1MOD, std::format("{}", g.bpl1mod), "odd planes: bytes added at the end of each line");
    y += LINE_HEIGHT;
    RegRow(renderer, x, y, "BPL2MOD", R_BPL2MOD, std::format("{}", g.bpl2mod), "even planes");
    y += LINE_HEIGHT;
    static const char* fetch[] = { "x1 (16 bit)", "x2 (32 bit)", "x2 (32 bit)", "x4 (64 bit)" };
    int sprW = GET_SPRITEWIDTH(g.fmode);
    RegRow(renderer, x, y, "FMODE", R_FMODE, std::format("${:04x}", g.fmode),
        std::format("bitplane fetch {}, sprites {} pixels wide{}{}", fetch[g.fmode & 3], sprW, (g.fmode & 0x4000) ? ", BSCAN2" : "",
            (g.fmode & 0x8000) ? ", SSCAN2" : ""));
    y += LINE_HEIGHT;

    // bitplane pointers: what was last written (normally the copper, at the top of the frame) and where DMA is now
    fr.RenderText(renderer, "bitplane     set to     now", tp.Col(ThemeColor::TextLabel), x, y, FontType::Text);
    y += LINE_HEIGHT;
    for (int i = 0; i < 8; i++)
    {
        if (i >= 6 && !g.aga)
            break;
        int reg = R_BPL1PTH + i * 4;
        u32 set = ((u32)g.regs[reg >> 1] << 16) | g.regs[(reg >> 1) + 1];
        bool used = i < planes;
        SDL_Color col = tp.Col(used ? ThemeColor::TextGeneral : ThemeColor::TextComment);
        fr.RenderText(renderer, std::format("BPL{}PT      ${:06x}    ${:06x}{}", i + 1, set, g.bplpt[i], used ? "" : "   (not shown)"), col, x, y, FontType::Text);
        std::string who = Writer(reg + 2);
        if (!who.empty())
            fr.RenderText(renderer, "set by " + who, tp.Col(ThemeColor::TextComment), x + cw * (GFX_NAME_COLS + GFX_VALUE_COLS + 62), y, FontType::Text);
        y += LINE_HEIGHT;
    }
    return y;
}

void DisplayWindow::SaveTokens(std::vector<std::string>& layoutTokens)
{
    layoutTokens.push_back("DISPLAY");
}

bool DisplayWindow::CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx)
{
    if (layoutTokens[idx] != "DISPLAY")
        return false;

    idx++;
    layout->m_tabs.push_back(new DisplayWindow);
    return true;
}

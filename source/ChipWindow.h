#pragma once

#include "WindowBase.h"
#include <functional>
#include <string>
#include <vector>
#include "UaeBridge.h"

#define GET_SPRITEWIDTH(FMODE) ((((FMODE) >> 2) & 3) == 3 ? 64 : (((FMODE) >> 2) & 3) == 0 ? 16 : 32)
#define GFX_NAME_COLS 10                // register name column (characters)
#define GFX_VALUE_COLS 12               // value column
#define GFX_SECTION_GAP 10

// custom register offsets
enum
{
    R_DIWSTRT = 0x08e, R_DIWSTOP = 0x090, R_DDFSTRT = 0x092, R_DDFSTOP = 0x094, R_DMACON = 0x096,
    R_BPL1PTH = 0x0e0, R_BPLCON0 = 0x100, R_BPLCON1 = 0x102, R_BPLCON2 = 0x104, R_BPLCON3 = 0x106,
    R_BPL1MOD = 0x108, R_BPL2MOD = 0x10a, R_BPLCON4 = 0x10c, R_SPR0PTH = 0x120, R_SPR0POS = 0x140,
    R_DIWHIGH = 0x1e4, R_FMODE = 0x1fc,
};

// What the Blitter, Display and Sprites windows share: the display / blitter state captured from the core, register rows
// (name, value, decoded, who wrote it), Amiga memory to draw from (watches), bitmaps, and repainting when what they show
// changes.
class ChipWindow : public WindowBase
{
public:
    ChipWindow(const char* name, int watches);
    ~ChipWindow();

    void Paint(SDL_Renderer* renderer, const Recti& dirtyArea) override;
    bool Tick() override;
    void MessageChild(WindowLayout* layout, struct WindowMessageStruct& msg) override;

protected:
    struct Watch
    {
        int m_id = 0;
        u32 m_version = 0;
        UaeWatch m_watch;
    };
    using Hash = std::function<void(const void*, size_t)>;

    virtual std::string HeaderHint() const { return ""; }
    virtual int PaintBody(SDL_Renderer* renderer, int x, int y) = 0;
    virtual void HashState(const UaeGraphics& g, const Hash& hash) = 0;     // what a repaint depends on

    void RegRow(SDL_Renderer* renderer, int x, int y, const char* name, int reg, const std::string& value, const std::string& decoded);
    std::string Writer(int reg) const;
    void WatchMemory(Watch& w, u32 addr, u32 length);
    u16 Word(const Watch& w, u32 addr) const;
    void DrawImage(SDL_Renderer* renderer, const std::vector<u32>& pixels, int w, int h, int x, int y, int scale);

    UaeGraphics m_g;
    bool m_stopped = false;
    std::vector<Watch> m_watches;
    u64 m_tickSeen = 0;
};

std::string ChipFlags(u16 v, std::initializer_list<std::pair<int, const char*>> bits);

#pragma once

#include "WindowBase.h"
#include <filesystem>
#include "UaeBridge.h"

enum class MemViewMode
{
    Bytes,
    Words,
    Sprite,
    Char,
    Screen,
    Bitmap
};

// the kinds of Amiga memory the header buttons pick between
enum class MemViewType
{
    Chip,       // chip RAM at $000000: the only RAM the custom chips (display, audio, disk DMA) can reach
    Slow,       // "trapdoor" RAM at $C00000: on the chip bus, but no DMA
    Fast,       // Zorro II / III and CPU board RAM: CPU only, full speed
    Rom,        // Kickstart and any other ROM
    Count
};

// The Amiga's memory as the core maps it now, one kind at a time (header buttons): each region of that kind is a title
// row then rows of bytes. Custom chip and CIA registers and unmapped space are never read.
class MemViewWindow : public WindowBase
{
public:
    MemViewWindow();
    ~MemViewWindow();

    void Paint(SDL_Renderer* renderer, const Recti& dirtyArea) override;
    bool HandleEvent(SDL_Event* e) override;
    bool Tick() override;
    void SaveTokens(std::vector<std::string>& layoutTokens) override;
    static bool CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx);
    void MessageChild(WindowLayout* layout, struct WindowMessageStruct& msg) override;

    void CursorToRowCol(int x, int y, int& row, int& col);
    void SetType(MemViewType type);

protected:
    struct Block
    {
        int m_firstRow = 0;     // the title row; the bytes start on the next one
        int m_rows = 0;         // rows of bytes
        UaeMemRegion m_region;
    };

    // the visible part of a block, read through one bridge watch
    struct VisibleRange
    {
        int m_watchID = 0;
        u32 m_addr = 0;
        u32 m_length = 0;
        UaeWatch m_watch;
        u32 m_version = 0;
    };

    static MemViewType TypeOf(const UaeMemRegion& region);
    void RebuildBlocks(bool keepTop);
    const Block* BlockForRow(int row) const;
    const Block* BlockForAddress(u32 addr) const;
    bool RowAddress(int row, u32& addr) const;      // false for title rows
    void ScrollToRow(int row);
    void JumpRegion(int direction);
    int RowsTop() const;                            // screen y of row 0 at scroll offset 0, below the header
    Recti ButtonArea(int index) const;

    MemViewType m_type = MemViewType::Chip;
    std::vector<UaeMemRegion> m_regions;            // the whole map
    u32 m_regionsVersion = 0;
    std::vector<Block> m_blocks;                    // the regions of m_type
    int m_lineCount = 0;
    int m_addrDigits = 6;
    std::vector<VisibleRange> m_ranges;

    MemViewMode m_memViewMode = MemViewMode::Bytes;
    int m_bytesPerLine = 32;
};

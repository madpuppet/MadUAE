#include "common.h"
#include "MemViewWindow.h"
#include "SourceFileManager.h"
#include "FontRenderer.h"
#include "Application.h"
#include "SourceFileWindow.h"
#include <filesystem>
#include <vector>
#include "UaeBridge.h"

#define MEMVIEW_X_OFFSET 120
#define MEMVIEW_X_BYTE_WIDTH 30
#define MEMVIEW_ASCII_GAP 20
#define MEMVIEW_HEADER_HEIGHT (LINE_HEIGHT + 6)      // the memory type buttons

static const char* s_typeNames[(int)MemViewType::Count] = { "Chip", "Slow", "Fast", "ROM" };
static const char* s_typeTokens[(int)MemViewType::Count] = { "MEMTYPE_CHIP", "MEMTYPE_SLOW", "MEMTYPE_FAST", "MEMTYPE_ROM" };
static const char* s_typeMissing[(int)MemViewType::Count] =
{
    "No chip RAM mapped.",
    "No slow RAM in this configuration (Amiga > Slow RAM adds it at $C00000).",
    "No fast RAM in this configuration (Amiga > Fast RAM adds it).",
    "No ROM mapped.",
};

static std::string SizeText(u32 size)
{
    if (size >= 1024 * 1024 && size % (1024 * 1024) == 0)
        return std::format("{} MB", size / (1024 * 1024));
    if (size >= 1024 && size % 1024 == 0)
        return std::format("{} KB", size / 1024);
    return std::format("{} bytes", size);
}

MemViewType MemViewWindow::TypeOf(const UaeMemRegion& region)
{
    if (region.m_flags & MADUAE_MEM_CHIP)
        return MemViewType::Chip;
    if (region.m_flags & MADUAE_MEM_ROM)
        return MemViewType::Rom;
    // slow ("ranger", "bogo") RAM lives in $C00000-$D7FFFF, on the chip bus
    if (region.m_start >= 0xc00000 && region.m_start < 0xd80000)
        return MemViewType::Slow;
    return MemViewType::Fast;
}

// lay out the rows for the regions of the chosen type; keepTop holds the address at the top of the view in place
void MemViewWindow::RebuildBlocks(bool keepTop)
{
    u32 topAddr = 0;
    bool haveTop = keepTop && RowAddress(Max(m_clientContentOffset.y / LINE_HEIGHT, 0), topAddr);

    m_blocks.clear();
    int row = 0;
    u32 highest = 0;
    for (auto& r : m_regions)
    {
        highest = (std::max)(highest, r.m_start + (r.m_size - 1));
        if (TypeOf(r) != m_type)
            continue;
        Block b;
        b.m_firstRow = row;
        b.m_rows = (int)((r.m_size + m_bytesPerLine - 1) / m_bytesPerLine);
        b.m_region = r;
        m_blocks.push_back(b);
        row += 1 + b.m_rows;
    }
    m_lineCount = row;
    m_addrDigits = highest > 0xffffff ? 8 : 6;

    m_clientContentOffset.y = 0;
    if (haveTop)
    {
        if (auto b = BlockForAddress(topAddr))
            m_clientContentOffset.y = (b->m_firstRow + 1 + (int)((topAddr - b->m_region.m_start) / m_bytesPerLine)) * LINE_HEIGHT;
    }
}

void MemViewWindow::SetType(MemViewType type)
{
    if (type == m_type)
        return;
    m_type = type;
    RebuildBlocks(false);
    LayoutScrollbars();
}

const MemViewWindow::Block* MemViewWindow::BlockForRow(int row) const
{
    auto it = std::upper_bound(m_blocks.begin(), m_blocks.end(), row, [](int r, const Block& b) { return r < b.m_firstRow; });
    if (it == m_blocks.begin())
        return nullptr;
    --it;
    return row <= it->m_firstRow + it->m_rows ? &*it : nullptr;
}

const MemViewWindow::Block* MemViewWindow::BlockForAddress(u32 addr) const
{
    for (auto& b : m_blocks)
        if (addr >= b.m_region.m_start && addr - b.m_region.m_start < b.m_region.m_size)
            return &b;
    return nullptr;
}

bool MemViewWindow::RowAddress(int row, u32& addr) const
{
    auto b = BlockForRow(row);
    if (!b || row == b->m_firstRow)
        return false;
    addr = b->m_region.m_start + (u32)(row - b->m_firstRow - 1) * m_bytesPerLine;
    return true;
}

void MemViewWindow::ScrollToRow(int row)
{
    m_clientContentOffset.y = Clamp(row * LINE_HEIGHT, 0, Max(m_clientContentSize.y - m_clientArea.h, 0));
    LayoutScrollbars();
}

// to the title of the next (1) or previous (-1) region, from the one at the top of the view
void MemViewWindow::JumpRegion(int direction)
{
    if (m_blocks.empty())
        return;
    int top = Max(m_clientContentOffset.y / LINE_HEIGHT, 0);
    int index = 0;
    for (int i = 0; i < (int)m_blocks.size(); i++)
        if (m_blocks[i].m_firstRow <= top)
            index = i;
    if (direction < 0 && m_blocks[index].m_firstRow < top)
        direction = 0;      // back to the start of this one first
    index = Clamp(index + direction, 0, (int)m_blocks.size() - 1);
    ScrollToRow(m_blocks[index].m_firstRow);
}

int MemViewWindow::RowsTop() const
{
    return m_clientArea.y + MEMVIEW_HEADER_HEIGHT + BORDER_MARGIN;
}

Recti MemViewWindow::ButtonArea(int index) const
{
    auto& fr = FontRenderer::Instance();
    int charW = fr.GetCharactorWidth(FontType::Text, 'M');
    int w = charW * 4 + 16;
    return Recti(m_clientArea.x + BORDER_MARGIN + index * (w + 6), m_clientArea.y + 3, w, LINE_HEIGHT);
}

void MemViewWindow::Paint(SDL_Renderer* renderer, const Recti& dirtyArea)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    auto& wm = WindowManager::Instance();
    auto& highlight = wm.GetWindowHighlightQuery();
    auto& bridge = UaeBridge::Instance();

    // the memory map changes with the model, slow / fast RAM and a reset's autoconfig
    if (bridge.GetMemoryRegions(m_regions, m_regionsVersion))
        RebuildBlocks(true);

    // draw background
    auto window = WindowManager::Instance().GetActiveWindowBase();
    if (window == this)
        tp.SetRenderDrawColor(renderer, ThemeColor::SourceBackgroundSelected);
    else
        tp.SetRenderDrawColor(renderer, ThemeColor::SourceBackground);
    SDL_FRect body = m_clientArea.AsSDLFRect();
    SDL_RenderFillRect(renderer, &body);

    int xBase = m_clientArea.x - m_clientContentOffset.x + BORDER_MARGIN;
    int yBase = RowsTop() - m_clientContentOffset.y;
    int rowsHeight = Max(m_clientArea.h - MEMVIEW_HEADER_HEIGHT, 0);

    // the memory map comes with the first watch capture, once the emulator runs
    if (m_ranges.empty())
    {
        VisibleRange r;
        r.m_watchID = bridge.AddWatch();
        m_ranges.push_back(r);
    }

    int firstLine = Max(m_clientContentOffset.y / LINE_HEIGHT, 0);
    int lastLine = Min(firstLine + rowsHeight / LINE_HEIGHT + 2, m_lineCount);

    // one watch per block on screen, so the reads never cross into the gaps between regions
    int rangeCount = 0;
    for (auto& b : m_blocks)
    {
        int first = Max(firstLine, b.m_firstRow + 1);
        int last = Min(lastLine, b.m_firstRow + 1 + b.m_rows);
        if (first >= last)
            continue;
        u32 addr = b.m_region.m_start + (u32)(first - b.m_firstRow - 1) * m_bytesPerLine;
        u32 end = (std::min<u32>)(b.m_region.m_start + (u32)(last - b.m_firstRow - 1) * m_bytesPerLine, b.m_region.m_start + b.m_region.m_size);
        if (rangeCount == (int)m_ranges.size())
        {
            VisibleRange r;
            r.m_watchID = bridge.AddWatch();
            m_ranges.push_back(r);
        }
        auto& r = m_ranges[rangeCount++];
        r.m_addr = addr;
        r.m_length = end - addr;
        bridge.SetWatch(r.m_watchID, r.m_addr, r.m_length, 0);
        bridge.GetWatch(r.m_watchID, r.m_watch, r.m_version);
    }
    // the first watch also keeps the memory map coming; the rest stop reading
    if (rangeCount == 0)
    {
        m_ranges[0].m_length = 0;
        bridge.SetWatch(m_ranges[0].m_watchID, 0, 0, 0);
    }
    for (int i = Max(rangeCount, 1); i < (int)m_ranges.size(); i++)
    {
        m_ranges[i].m_length = 0;
        bridge.SetWatch(m_ranges[i].m_watchID, 0, 0, 0);
    }

    auto readByte = [&](u32 addr, u8& value)
        {
            for (int i = 0; i < rangeCount; i++)
            {
                auto& r = m_ranges[i];
                if (addr >= r.m_addr && addr - r.m_addr < r.m_length)
                {
                    if (r.m_watch.m_addr != r.m_addr || r.m_watch.m_memory.size() != r.m_length)
                        return false;
                    value = r.m_watch.m_memory[addr - r.m_addr];
                    return true;
                }
            }
            return false;
        };

    int asciiX = MEMVIEW_X_OFFSET + m_bytesPerLine * MEMVIEW_X_BYTE_WIDTH + MEMVIEW_ASCII_GAP;
    int x = xBase;
    int y = yBase + firstLine * LINE_HEIGHT;
    for (int i = firstLine; i < lastLine; i++, y += LINE_HEIGHT)
    {
        auto b = BlockForRow(i);
        if (!b)
            continue;
        auto& region = b->m_region;
        if (i == b->m_firstRow)
        {
            std::string title = std::format("{}   ${:0{}x} - ${:0{}x}   {}", region.m_name, region.m_start, m_addrDigits,
                region.m_start + (region.m_size - 1), m_addrDigits, SizeText(region.m_size));
            fr.RenderText(renderer, title, tp.m_colors[(int)ThemeColor::TextLabel], x, y, FontType::Text);
            continue;
        }

        u32 rowAddr = region.m_start + (u32)(i - b->m_firstRow - 1) * m_bytesPerLine;
        u32 rowBytes = (std::min<u32>)((u32)m_bytesPerLine, region.m_start + region.m_size - rowAddr);
        fr.RenderText(renderer, std::format("{:0{}x}", rowAddr, m_addrDigits), tp.m_colors[(int)ThemeColor::TextOperator], x, y, FontType::Text);
        std::string ascii;
        for (u32 j = 0; j < rowBytes; j++)
        {
            SDL_Color col = tp.m_colors[(int)ThemeColor::TextGeneral];
            u32 memAddr = rowAddr + j;
            if ((memAddr & 7) != 0)
                col.g = col.g * 3 / 4;
            if (i & 1)
                col.b = col.b * 3 / 4;

            u8 value = 0;
            bool have = readByte(memAddr, value);
            std::string text = have ? std::format("{:02x}", value) : std::string("--");
            fr.RenderText(renderer, text, col, x + MEMVIEW_X_OFFSET + j * MEMVIEW_X_BYTE_WIDTH, y, FontType::Text);
            ascii += have && value >= 0x20 && value < 0x7f ? (char)value : '.';
        }
        fr.RenderText(renderer, ascii, tp.m_colors[(int)ThemeColor::TextString], x + asciiX, y, FontType::Text);
    }

    if (highlight.m_window == this && highlight.m_highlight == WindowHighlightType::MemoryAddress)
    {
        u32 addr = (u32)highlight.m_id;
        auto b = BlockForAddress(addr);
        int row = b ? b->m_firstRow + 1 + (int)((addr - b->m_region.m_start) / m_bytesPerLine) : -1;
        if (b && row >= firstLine && row < lastLine)
        {
            int col = (int)((addr - b->m_region.m_start) % m_bytesPerLine);
            SDL_FRect body;
            body.x = (float)(xBase + MEMVIEW_X_OFFSET + col * MEMVIEW_X_BYTE_WIDTH);
            body.y = (float)(yBase + row * LINE_HEIGHT);
            body.w = MEMVIEW_X_BYTE_WIDTH * 2 / 3;
            body.h = LINE_HEIGHT - 2;
            SDL_SetRenderDrawColor(renderer, 255, 255, 0, 255);
            SDL_RenderRect(renderer, &body);

            SDL_FRect addressBody;
            addressBody.x = body.x - body.w;
            addressBody.w = body.w * 4.0f;
            addressBody.y = body.y + LINE_HEIGHT * 1.1f;
            addressBody.h = LINE_HEIGHT;
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 128);
            SDL_RenderFillRect(renderer, &addressBody);
            SDL_Color addrCol = SDL_Color(255, 255, 0, 255);
            fr.RenderText(renderer, std::format("{:0{}x}", addr, m_addrDigits), addrCol, (int)addressBody.x, (int)addressBody.y, FontType::Text);
        }
    }

    if (m_regions.empty())
        fr.RenderText(renderer, "Amiga memory shows here once the emulator is running.", tp.m_colors[(int)ThemeColor::TextComment], m_clientArea.x + BORDER_MARGIN, RowsTop(), FontType::Text);
    else if (m_blocks.empty())
        fr.RenderText(renderer, s_typeMissing[(int)m_type], tp.m_colors[(int)ThemeColor::TextComment], m_clientArea.x + BORDER_MARGIN, RowsTop(), FontType::Text);

    // header, over the rows scrolled up beneath it: a button per memory type, dim when this configuration has none
    SDL_FRect header = m_clientArea.AsSDLFRect();
    header.h = (float)MEMVIEW_HEADER_HEIGHT;
    tp.SetRenderDrawColor(renderer, ThemeColor::TabBackground);
    SDL_RenderFillRect(renderer, &header);
    for (int t = 0; t < (int)MemViewType::Count; t++)
    {
        bool present = std::any_of(m_regions.begin(), m_regions.end(), [t](const UaeMemRegion& r) { return (int)TypeOf(r) == t; });
        bool selected = t == (int)m_type;
        bool hover = highlight.m_window == this && highlight.m_highlight == WindowHighlightType::MemViewButton && highlight.m_id == t;
        SDL_FRect button = ButtonArea(t).AsSDLFRect();
        tp.SetRenderDrawColor(renderer, selected ? ThemeColor::TabHighlight : ThemeColor::SourceBackground);
        SDL_RenderFillRect(renderer, &button);
        if (hover)
        {
            SDL_SetRenderDrawColor(renderer, 255, 255, 0, 255);
            SDL_RenderRect(renderer, &button);
        }
        SDL_Color col = tp.m_colors[(int)(selected ? ThemeColor::TabTextSelected : present ? ThemeColor::TabText : ThemeColor::TextComment)];
        int textW = fr.GetCharactorWidth(FontType::Text, 'M') * (int)strlen(s_typeNames[t]);
        fr.RenderText(renderer, s_typeNames[t], col, (int)(button.x + (button.w - textW) / 2), (int)button.y, FontType::Text);
    }

    m_clientContentSize.x = asciiX + m_bytesPerLine * 12;
    m_clientContentSize.y = m_lineCount * LINE_HEIGHT + MEMVIEW_HEADER_HEIGHT + BORDER_MARGIN;
    m_clientContentOffset.y = Clamp(m_clientContentOffset.y, 0, Max(m_clientContentSize.y - m_clientArea.h, 0));

    LayoutScrollbars();
}

MemViewWindow::MemViewWindow()
{
    m_name = "MemView";
}

MemViewWindow::~MemViewWindow()
{
    if (UaeBridge::Exists())
        for (auto& r : m_ranges)
            if (r.m_watchID)
                UaeBridge::Instance().RemoveWatch(r.m_watchID);
}

void MemViewWindow::CursorToRowCol(int x, int y, int& row, int& col)
{
    int dy = y - RowsTop() + m_clientContentOffset.y;
    row = dy >= 0 ? dy / LINE_HEIGHT : -1;
    col = (x - (m_clientArea.x + BORDER_MARGIN + MEMVIEW_X_OFFSET) + m_clientContentOffset.x) / MEMVIEW_X_BYTE_WIDTH;
}

bool MemViewWindow::HandleEvent(SDL_Event* e)
{
    // TODO: Mad64U toggles a memory write breakpoint on click. UaeBridge only has PC breakpoints so far; WinUAE's
    // debugger has memory watchpoints (debug.cpp memwatch) that could be wired up the same way.
    if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN)
    {
        auto& selected = WindowManager::Instance().GetWindowSelectionQuery();
        if (selected.m_highlight == WindowHighlightType::MemViewButton && selected.m_window == this)
        {
            SetType((MemViewType)Clamp(selected.m_id, 0, (int)MemViewType::Count - 1));
            return true;
        }
    }
    if (e->type == SDL_EVENT_KEY_DOWN)
    {
        bool ctrl = (e->key.mod & SDL_KMOD_CTRL) != 0;
        int top = Max(m_clientContentOffset.y / LINE_HEIGHT, 0);
        int page = Max((m_clientArea.h - MEMVIEW_HEADER_HEIGHT) / LINE_HEIGHT - 1, 1);
        switch (e->key.key)
        {
            case SDLK_PAGEUP:
                if (ctrl)
                    JumpRegion(-1);
                else
                    ScrollToRow(top - page);
                return true;
            case SDLK_PAGEDOWN:
                if (ctrl)
                    JumpRegion(1);
                else
                    ScrollToRow(top + page);
                return true;
            case SDLK_UP:
                ScrollToRow(top - 1);
                return true;
            case SDLK_DOWN:
                ScrollToRow(top + 1);
                return true;
            case SDLK_HOME:
                ScrollToRow(0);
                return true;
            case SDLK_END:
                ScrollToRow(m_lineCount);
                return true;
            case SDLK_TAB:
                SetType((MemViewType)(((int)m_type + ((e->key.mod & SDL_KMOD_SHIFT) ? (int)MemViewType::Count - 1 : 1)) % (int)MemViewType::Count));
                return true;
        }
    }
    return WindowBase::HandleEvent(e);
}

bool MemViewWindow::Tick()
{
    // repaint while the memory, or the memory map, changes
    auto& bridge = UaeBridge::Instance();
    u32 regionsVersion = m_regionsVersion;
    std::vector<UaeMemRegion> regions;
    if (bridge.GetMemoryRegions(regions, regionsVersion))
        return true;
    for (auto& r : m_ranges)
    {
        u32 version = r.m_version;
        UaeWatch w;
        if (r.m_watchID && r.m_length && bridge.GetWatch(r.m_watchID, w, version))
            return true;
    }
    return false;
}

void MemViewWindow::SaveTokens(std::vector<std::string>& layoutTokens)
{
    layoutTokens.push_back("MEMVIEW");
    layoutTokens.push_back(s_typeTokens[(int)m_type]);
}

bool MemViewWindow::CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx)
{
    if (layoutTokens[idx] != "MEMVIEW")
        return false;

    idx++;
    auto win = new MemViewWindow;
    // the shown memory type (layouts saved before it existed don't have it)
    if (idx < layoutTokens.size())
    {
        for (int t = 0; t < (int)MemViewType::Count; t++)
        {
            if (layoutTokens[idx] == s_typeTokens[t])
            {
                win->m_type = (MemViewType)t;
                idx++;
                break;
            }
        }
    }
    layout->m_tabs.push_back(win);
    return true;
}

void MemViewWindow::MessageChild(WindowLayout* layout, struct WindowMessageStruct& msg)
{
    switch (msg.m_type)
    {
        case WindowMessage::File_Added:
        case WindowMessage::File_Deleted:
        case WindowMessage::File_Compiled:
        case WindowMessage::File_Renamed:
            break;

        case WindowMessage::Query_Highlight:
        {
            if (m_clientArea.Contains(msg.m_x, msg.m_y))
            {
                msg.m_response++;
                auto query = (WindowHighlightQuery*)msg.m_query;
                query->m_area = m_clientArea;
                query->m_highlight = WindowHighlightType::ClientArea;
                query->m_tree = msg.m_tree;
                query->m_layout = layout;
                query->m_window = this;

                if (msg.m_y < m_clientArea.y + MEMVIEW_HEADER_HEIGHT)
                {
                    for (int t = 0; t < (int)MemViewType::Count; t++)
                    {
                        Recti area = ButtonArea(t);
                        if (area.Contains(msg.m_x, msg.m_y))
                        {
                            query->m_area = area;
                            query->m_id = t;
                            query->m_highlight = WindowHighlightType::MemViewButton;
                        }
                    }
                    return;
                }

                int row, col;
                CursorToRowCol(msg.m_x, msg.m_y, row, col);
                u32 rowAddr;
                auto b = BlockForRow(row);
                if (b && RowAddress(row, rowAddr) && col >= 0 && col < m_bytesPerLine)
                {
                    u32 addr = rowAddr + col;
                    if (addr - b->m_region.m_start < b->m_region.m_size)
                    {
                        query->m_id = (int)addr;
                        query->m_highlight = WindowHighlightType::MemoryAddress;
                    }
                }
                return;
            }
        }
        break;
    }
}

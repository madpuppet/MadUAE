#include "common.h"
#include "DriveWindow.h"
#include "FontRenderer.h"
#include "Application.h"
#include <filesystem>
#include <fstream>
#include <format>

#define DRIVE_LED 10                    // the activity light
#define DRIVE_INDENT 24                 // the lines under a drive's name
#define DRIVE_GAP 10                    // between drives
#define DRIVE_RECENT_FRAMES 8           // an op this recent lights the drive's light
#define TRACK_CELL_W 7                  // the track map
#define TRACK_CELL_H 9
#define TRACK_FADE_SECONDS 5            // a track's colour fades back over this long after it is read or written
#define SECTOR_CELL_W 26
#define FLOPPY_OPS 5                    // recent operations listed
#define HD_OPS 8

static const char* s_driveTypes[] = { "3.5\" DD", "3.5\" HD", "5.25\" SD", "3.5\" DD (Escom)", "PC 5.25\" 40 track", "PC 3.5\" 80 track",
    "PC 5.25\" 40/80 track", "5.25\" DD", "FloppyBridge" };
static const char* s_fileTypes[] = { "ADF", "extended ADF", "extended ADF (raw MFM)", "FDI", "IPF", "SCP", "Catweasel", "PC disk image",
    "Kickstart disk", "Super Kickstart disk", "ADF with sector headers", "FloppyBridge" };
static const char* s_trackTypes[] = { "AmigaDOS", "raw MFM", "raw MFM", "PC DOS", "DiskSpare", "no data" };

static const char* PacketName(int action)
{
    switch (action)
    {
        case 7: return "CURRENT_VOLUME";
        case 8: return "LOCK";
        case 9: return "RENAME_DISK";
        case 15: return "FREE_LOCK";
        case 16: return "DELETE";
        case 17: return "RENAME";
        case 18: return "MORE_CACHE";
        case 19: return "DUP_LOCK";
        case 21: return "SET_PROTECT";
        case 22: return "CREATE_DIR";
        case 23: return "EXAMINE";
        case 24: return "EXAMINE_NEXT";
        case 25: return "DISK_INFO";
        case 26: return "INFO";
        case 27: return "FLUSH";
        case 28: return "SET_COMMENT";
        case 29: return "PARENT";
        case 31: return "INHIBIT";
        case 34: return "SET_DATE";
        case 40: return "SAME_LOCK";
        case 'R': return "READ";
        case 'W': return "WRITE";
        case 1004: return "OPEN (update)";
        case 1005: return "OPEN (read)";
        case 1006: return "OPEN (new)";
        case 1007: return "CLOSE";
        case 1008: return "SEEK";
        case 1020: return "FORMAT";
        case 1022: return "SET_FILE_SIZE";
        case 1023: return "WRITE_PROTECT";
        case 1024: return "READ_LINK";
        case 1026: return "FH_FROM_LOCK";
        case 1027: return "IS_FILESYSTEM";
        case 1028: return "CHANGE_MODE";
        case 1030: return "DUP_LOCK_FH";
        case 1031: return "PARENT_FH";
        case 1033: return "EXAMINE_ALL";
        case 1034: return "EXAMINE_FH";
        case 1035: return "EXAMINE_ALL_END";
        case 2008: return "LOCK_RECORD";
        case 2009: return "FREE_RECORD";
        case 4097: return "ADD_NOTIFY";
        case 4098: return "REMOVE_NOTIFY";
        default: return nullptr;
    }
}

static std::string Bytes(u64 n)
{
    if (n < 10 * 1024)
        return std::format("{} bytes", n);
    if (n < 10 * 1024 * 1024)
        return std::format("{:.1f} KB", n / 1024.0);
    if (n < 10ull * 1024 * 1024 * 1024)
        return std::format("{:.1f} MB", n / (1024.0 * 1024.0));
    return std::format("{:.1f} GB", n / (1024.0 * 1024.0 * 1024.0));
}

// sectors in a mask as "0-10" / "3, 5-7"
static std::string SectorList(u32 mask)
{
    std::string out;
    for (int s = 0; s < 32; s++)
    {
        if (!(mask & (1u << s)))
            continue;
        int e = s;
        while (e + 1 < 32 && (mask & (1u << (e + 1))))
            e++;
        if (!out.empty())
            out += ",";
        out += e == s ? std::format("{}", s) : std::format("{}-{}", s, e);
        s = e;
    }
    return out;
}

static std::filesystem::path HostPath(const char* p)
{
    return std::filesystem::path((const char8_t*)p);
}

static std::string FileName(const char* p)
{
    auto s = HostPath(p).filename().u8string();
    return std::string(s.begin(), s.end());
}

static u32 BE32(const u8* p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

static std::string DosType(const u8* p)
{
    if (p[0] != 'D' || p[1] != 'O' || p[2] != 'S')
        return {};
    static const char* names[] = { "OFS", "FFS", "OFS international", "FFS international", "OFS dir cache", "FFS dir cache",
        "OFS long names", "FFS long names" };
    return p[3] < 8 ? names[p[3]] : std::format("DOS\\{}", p[3]);
}

// a DosType as text: "PFS\3", "DOS\3 (FFS international)"; empty if it isn't letters and a number
static std::string DosTypeName(u32 t)
{
    u8 b[4] = { (u8)(t >> 24), (u8)(t >> 16), (u8)(t >> 8), (u8)t };
    for (int i = 0; i < 3; i++)
        if (b[i] < 'A' || b[i] > 'Z')
            return {};
    std::string text = std::format("{}{}{}\\{}", (char)b[0], (char)b[1], (char)b[2], b[3]);
    std::string dos = DosType(b);
    return dos.empty() ? text : text + " (" + dos + ")";
}

DriveWindow::DriveWindow()
{
    m_name = "Drives";
}

DriveWindow::~DriveWindow()
{
}

// an AmigaDOS image: its file system, volume name, whether it boots
const std::string& DriveWindow::FloppyImageInfo(int drive, const maduae_floppy_state& fs)
{
    auto& info = m_imageInfo[drive];
    if (info.m_path == fs.path && info.m_writtenTo == (fs.writtenTo != 0))
        return info.m_text;
    info.m_path = fs.path;
    info.m_writtenTo = fs.writtenTo != 0;
    info.m_text.clear();
    if (fs.fileType != 0 || !fs.path[0])       // plain ADFs only: the others need decoding
        return info.m_text;

    std::ifstream f(HostPath(fs.path), std::ios::binary);
    if (!f)
        return info.m_text;
    f.seekg(0, std::ios::end);
    u64 size = (u64)f.tellg();
    u8 boot[1024] = {};
    f.seekg(0);
    f.read((char*)boot, sizeof boot);
    if (!f)
        return info.m_text;
    std::string dos = DosType(boot);
    if (dos.empty())
    {
        info.m_text = std::format("not a DOS disk (bootblock starts ${:08x})", BE32(boot));
        return info.m_text;
    }
    // the bootblock boots if its checksum (a sum of its longs with carry) comes to $ffffffff
    u32 sum = 0;
    for (int i = 0; i < 256; i++)
    {
        u32 v = BE32(boot + i * 4);
        u32 prev = sum;
        sum += v;
        if (sum < prev)
            sum++;
    }
    info.m_text = std::format("{}{}", dos, sum == 0xffffffff ? ", bootable" : "");

    u64 root = size / 512 / 2;
    u8 block[512] = {};
    f.clear();
    f.seekg(root * 512);
    f.read((char*)block, sizeof block);
    if (f && BE32(block) == 2 && BE32(block + 508) == 1)
    {
        int len = Min((int)block[432], 30);
        info.m_text = std::format("\"{}\"  {}", std::string((const char*)block + 433, len), info.m_text);
    }
    return info.m_text;
}

// a hardfile: its size, and whether it is a whole partitioned disk (RDB) or one partition
const DriveWindow::ImageInfo& DriveWindow::HardfileInfo(int unit, const maduae_hd_config& hd)
{
    auto& info = m_imageInfo[unit];
    if (info.m_path == hd.path)
        return info;
    info.m_path = hd.path;
    info.m_text.clear();
    info.m_partitions.clear();
    std::ifstream f(HostPath(hd.path), std::ios::binary);
    if (!f)
    {
        info.m_text = "can't open the image";
        return info;
    }
    f.seekg(0, std::ios::end);
    u64 size = (u64)f.tellg();
    f.seekg(0);
    std::vector<u8> head(16 * 512);
    f.read((char*)head.data(), head.size());
    int rdb = -1;
    for (int i = 0; i < 16 && rdb < 0; i++)
        if (memcmp(&head[i * 512], "RDSK", 4) == 0)
            rdb = i;
    if (rdb < 0)
    {
        std::string dos = DosTypeName(BE32(head.data()));
        info.m_text = std::format("{}  one partition{}", Bytes(size), dos.empty() ? "" : ", " + dos);
        return info;
    }

    // a partitioned disk: follow the RDB's partition list (PART blocks: name, then the DosEnvec from long 32)
    u32 blockBytes = BE32(&head[rdb * 512 + 16]);
    if (blockBytes < 256 || blockBytes > 65536)
        blockBytes = 512;
    u32 next = BE32(&head[rdb * 512 + 28]);
    std::vector<u8> part(blockBytes);
    for (int guard = 0; next != 0xffffffff && guard < 64; guard++)
    {
        f.clear();
        f.seekg((u64)next * blockBytes);
        f.read((char*)part.data(), part.size());
        if (!f || memcmp(part.data(), "PART", 4) != 0)
            break;
        const u8* env = &part[128];
        u32 sizeBlock = BE32(env + 1 * 4) * 4, surfaces = BE32(env + 3 * 4), perTrack = BE32(env + 5 * 4);
        u32 lowCyl = BE32(env + 9 * 4), highCyl = BE32(env + 10 * 4);
        u32 dosType = BE32(env + 16 * 4);
        u32 flags = BE32(&part[20]);
        Partition p;
        p.m_name = std::string((const char*)&part[37], Min((int)part[36], 31));
        u64 cylBytes = (u64)surfaces * perTrack * sizeBlock;
        p.m_firstBlock = lowCyl * cylBytes / 512;
        p.m_lastBlock = (highCyl + 1) * cylBytes / 512 - 1;
        p.m_text = std::format("{} {} {}{}", p.m_name, DosTypeName(dosType), Bytes((u64)(highCyl - lowCyl + 1) * cylBytes),
            (flags & 2) ? " (not mounted)" : (flags & 1) ? " bootable" : "");
        info.m_partitions.push_back(p);
        next = BE32(&part[16]);
    }
    info.m_text = std::format("{}  partitioned (RDB), {} partition{}", Bytes(size), info.m_partitions.size(), info.m_partitions.size() == 1 ? "" : "s");
    return info;
}

std::string DriveWindow::Ago(u32 frame) const
{
    u32 now = m_drives.m_frame;
    u32 frames = now > frame ? now - frame : 0;
    if (frames < 2)
        return "now";
    if (frames < m_fps * 2)
        return std::format("{} frames ago", frames);
    u32 s = frames / m_fps;
    if (s < 120)
        return std::format("{}s ago", s);
    return std::format("{}m ago", s / 60);
}

std::string DriveWindow::OpText(int unit, const maduae_drive_op& op) const
{
    const char* rw = op.write ? "W" : "R";
    if (unit < MADUAE_FLOPPY_UNITS)
    {
        std::string secs = op.sectors ? "sectors " + SectorList(op.sectors) : "raw";
        return std::format("{}  cyl {:2} side {}  {:<16} ${:06x}  {:5} bytes", rw, op.cyl, op.side, secs, op.addr, op.length);
    }
    if (op.action)
    {
        // folder drive packet
        const char* name = PacketName(op.action);
        std::string act = name ? name : std::format("ACTION {}", op.action);
        if (op.action == 'R' || op.action == 'W')
            return std::format("{} {:<14} {}  pos {}  {} bytes  ${:06x}", rw, act, op.name, op.offset, op.length, op.addr);
        return std::format("  {:<14} {}", act, op.name);
    }
    // hardfile
    u64 block = op.offset / 512;
    u32 blocks = (op.length + 511) / 512;
    std::string text = std::format("{}  block {:<9} {:4} block{} ({})", rw, block, blocks, blocks == 1 ? " " : "s", Bytes(op.length));
    // a partitioned disk: which partition, and the block in it
    for (auto& p : m_imageInfo[unit].m_partitions)
        if (block >= p.m_firstBlock && block <= p.m_lastBlock)
            return text + std::format("   {} block {}", p.m_name, block - p.m_firstBlock);
    return text;
}

void DriveWindow::PaintLed(SDL_Renderer* renderer, int x, int y, SDL_Color col)
{
    SDL_FRect r = { (float)x, (float)(y + (LINE_HEIGHT - DRIVE_LED) / 2), (float)DRIVE_LED, (float)DRIVE_LED };
    SDL_SetRenderDrawColor(renderer, col.r, col.g, col.b, 255);
    SDL_RenderFillRect(renderer, &r);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderRect(renderer, &r);
}

int DriveWindow::PaintOps(SDL_Renderer* renderer, int unit, const maduae_drive_activity& act, int x, int y, int maxOps)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    fr.RenderText(renderer, std::format("reads {} ({})   writes {} ({})", act.reads, Bytes(act.readBytes), act.writes, Bytes(act.writeBytes)),
        tp.Col(ThemeColor::TextLabel), x, y, FontType::Text);
    y += LINE_HEIGHT;
    int shown = 0;
    for (u32 seq = act.count; seq > 0 && shown < maxOps && act.count - seq < MADUAE_DRIVE_HISTORY; seq--, shown++)
    {
        auto& op = act.ops[(seq - 1) % MADUAE_DRIVE_HISTORY];
        bool recent = m_drives.m_frame - op.frame < DRIVE_RECENT_FRAMES;
        SDL_Color col = op.write ? SDL_Color{ 230, 110, 100, 255 } : tp.Col(op.action && op.action != 'R' ? ThemeColor::TextComment : ThemeColor::TextGeneral);
        if (recent)
            col = op.write ? SDL_Color{ 255, 90, 70, 255 } : SDL_Color{ 110, 230, 110, 255 };
        fr.RenderText(renderer, std::format("{:>14}  {}", Ago(op.frame), OpText(unit, op)), col, x, y, FontType::Text);
        y += LINE_HEIGHT;
    }
    if (!act.count)
        fr.RenderText(renderer, "no activity yet", tp.Col(ThemeColor::TextComment), x, y, FontType::Text);
    // the list keeps its rows when it is short, so nothing below it moves
    return y + (maxOps - shown) * LINE_HEIGHT;
}

int DriveWindow::PaintFloppy(SDL_Renderer* renderer, int drive, const maduae_floppy_state& fs, int x, int y)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    maduae_drive_activity act;
    UaeBridge::Instance().GetDriveActivity(drive, act);
    auto& last = act.ops[(act.count + MADUAE_DRIVE_HISTORY - 1) % MADUAE_DRIVE_HISTORY];
    bool recent = act.count && m_drives.m_frame - last.frame < DRIVE_RECENT_FRAMES;

    // light: the drive's own (motor), red/green while transferring
    SDL_Color led = fs.dma == 3 || (recent && last.write) ? SDL_Color{ 255, 60, 40, 255 }
        : fs.dma == 2 || recent ? SDL_Color{ 60, 230, 60, 255 }
        : fs.motor ? SDL_Color{ 40, 140, 40, 255 } : SDL_Color{ 50, 50, 50, 255 };
    PaintLed(renderer, x, y, led);
    int tx = x + DRIVE_LED + 8;
    const char* type = fs.driveType >= 0 && fs.driveType < (int)std::size(s_driveTypes) ? s_driveTypes[fs.driveType] : "?";
    fr.RenderText(renderer, std::format("DF{}:", drive), tp.Col(ThemeColor::TextHighlight), tx, y, FontType::Text);
    int cw = fr.GetCharactorWidth(FontType::Text, '0');
    tx += cw * 6;
    if (!fs.inserted)
    {
        // the image and path rows stay, empty, so a disk going in or out doesn't move the rows below
        fr.RenderText(renderer, std::format("{}   no disk", type), tp.Col(ThemeColor::TextComment), tx, y, FontType::Text);
        y += 3 * LINE_HEIGHT;
    }
    else
    {
        fr.RenderText(renderer, std::format("{}   {}", type, FileName(fs.path)), tp.Col(ThemeColor::TextString), tx, y, FontType::Text);
        y += LINE_HEIGHT;
        int ix = x + DRIVE_INDENT;
        const char* ft = fs.fileType >= 0 && fs.fileType < (int)std::size(s_fileTypes) ? s_fileTypes[fs.fileType] : "?";
        std::string line = std::format("{} {}, {} cyl x {} sectors", ft, fs.density == 2 ? "HD" : "DD", (fs.numTracks + 1) / 2, fs.numSectors);
        const std::string& img = FloppyImageInfo(drive, fs);
        if (!img.empty())
            line += "   " + img;
        if (fs.writeProtected)
            line += "   write protected";
        if (fs.writtenTo)
            line += "   written to";
        fr.RenderText(renderer, line, tp.Col(ThemeColor::TextGeneral), ix, y, FontType::Text);
        y += LINE_HEIGHT;
        fr.RenderText(renderer, fs.path, tp.Col(ThemeColor::TextComment), ix, y, FontType::Text);
        y += LINE_HEIGHT;
    }

    int ix = x + DRIVE_INDENT;
    // the mechanics
    std::string head;
    if (fs.inserted)
    {
        const char* tt = fs.trackType >= 0 && fs.trackType < (int)std::size(s_trackTypes) ? s_trackTypes[fs.trackType] : "?";
        head = fs.headSector >= 0 ? std::format("   sector {} under the head", fs.headSector)
            : fs.trackType == 0 ? "   head over the track gap" : std::format("   {} track, bit {} of {}", tt, fs.mfmPos, fs.trackBits);
    }
    fr.RenderText(renderer, std::format("motor {}   {}   {}   cyl {} side {} (track {}){}", fs.motor ? "ON " : "off",
        fs.selected ? "selected" : "not selected", fs.ready ? "ready" : "not ready", fs.cyl, fs.side, fs.cyl * 2 + fs.side, head),
        tp.Col(fs.motor ? ThemeColor::TextOperator : ThemeColor::TextLabel), ix, y, FontType::Text);
    y += LINE_HEIGHT;

    // disk DMA: always a row, dim while there is none
    if (fs.dma)
        fr.RenderText(renderer, std::format("DMA {}   ${:06x} -> ${:06x}   {} words left of {}   sync ${:04x}{}", fs.dma == 3 ? "WRITE" : "READ",
            fs.dmaStart, fs.dmaPtr, fs.dmaWordsLeft, fs.dsklen, fs.dsksync, fs.wordSync ? " (word sync on)" : ""),
            fs.dma == 3 ? SDL_Color{ 255, 90, 70, 255 } : SDL_Color{ 110, 230, 110, 255 }, ix, y, FontType::Text);
    else
        fr.RenderText(renderer, "DMA off", tp.Col(ThemeColor::TextComment), ix, y, FontType::Text);
    y += LINE_HEIGHT;

    {
        // track map: a cell per track, side 0 above side 1; bright when just read (green) or written (red), fading back
        int cyls = fs.inserted ? Clamp((fs.numTracks + 1) / 2, 40, MADUAE_FLOPPY_TRACKS / 2) : 80;
        int mx = ix + cw * 7;
        fr.RenderText(renderer, "tracks", tp.Col(ThemeColor::TextLabel), ix, y + TRACK_CELL_H - LINE_HEIGHT / 2 + 1, FontType::Text);
        u32 fade = TRACK_FADE_SECONDS * m_fps;
        for (int side = 0; side < 2; side++)
        {
            for (int c = 0; c < cyls; c++)
            {
                int t = c * 2 + side;
                SDL_FRect cell = { (float)(mx + c * TRACK_CELL_W), (float)(y + side * TRACK_CELL_H), (float)(TRACK_CELL_W - 1), (float)(TRACK_CELL_H - 1) };
                int r = 55, g = 55, b = 60;
                auto mix = [&](u32 when, int tr, int tg, int tb)
                    {
                        if (!when)
                            return;
                        u32 age = m_drives.m_frame - when;
                        float k = age >= fade ? 0.25f : 1.0f - 0.75f * age / fade;      // seen tracks keep a tint
                        r = (int)(r + (tr - r) * k);
                        g = (int)(g + (tg - g) * k);
                        b = (int)(b + (tb - b) * k);
                    };
                u32 rd = act.trackRead[t], wr = act.trackWrite[t];
                if (rd && (!wr || rd >= wr))
                    mix(rd, 60, 230, 60);
                else
                    mix(wr, 255, 60, 40);
                SDL_SetRenderDrawColor(renderer, (u8)r, (u8)g, (u8)b, 255);
                SDL_RenderFillRect(renderer, &cell);
                if (fs.inserted && c == fs.cyl && side == fs.side)
                {
                    SDL_FRect box = { cell.x - 1, cell.y - 1, cell.w + 2, cell.h + 2 };
                    SDL_SetRenderDrawColor(renderer, 255, 230, 0, 255);
                    SDL_RenderRect(renderer, &box);
                }
            }
        }
        // cylinder scale
        for (int c = 0; c < cyls; c += 10)
        {
            SDL_FRect tick = { (float)(mx + c * TRACK_CELL_W), (float)(y + 2 * TRACK_CELL_H), 1.0f, 4.0f };
            tp.SetRenderDrawColor(renderer, ThemeColor::TextLabel);
            SDL_RenderFillRect(renderer, &tick);
        }
        y += 2 * TRACK_CELL_H + 6;
        for (int c = 0; c < cyls; c += 10)
            fr.RenderText(renderer, std::format("{}", c), tp.Col(ThemeColor::TextLabel), mx + c * TRACK_CELL_W, y - 4, FontType::Text);
        y += LINE_HEIGHT;

        // sectors of the track under the head: the one under the head, and those the last transfer on this track covered.
        // Always a row: a note in it when the track has no AmigaDOS sectors
        fr.RenderText(renderer, "sectors", tp.Col(ThemeColor::TextLabel), ix, y, FontType::Text);
        if (!fs.inserted || fs.numSectors <= 0 || fs.numSectors > 32 || fs.trackType != 0)
        {
            const char* tt = fs.trackType >= 0 && fs.trackType < (int)std::size(s_trackTypes) ? s_trackTypes[fs.trackType] : "?";
            fr.RenderText(renderer, fs.inserted ? std::format("({} track: no sectors to show)", tt) : std::string("-"),
                tp.Col(ThemeColor::TextComment), mx, y, FontType::Text);
        }
        else
        {
            u32 lastMask = 0;
            bool lastWrite = false;
            u32 lastFrame = 0;
            for (u32 seq = act.count; seq > 0 && act.count - seq < MADUAE_DRIVE_HISTORY; seq--)
            {
                auto& op = act.ops[(seq - 1) % MADUAE_DRIVE_HISTORY];
                if (op.cyl == fs.cyl && op.side == fs.side)
                {
                    lastMask = op.sectors;
                    lastWrite = op.write != 0;
                    lastFrame = op.frame;
                    break;
                }
            }
            u32 age = m_drives.m_frame - lastFrame;
            float k = !lastFrame ? 0.0f : age >= fade ? 0.25f : 1.0f - 0.75f * age / fade;
            for (int s = 0; s < fs.numSectors; s++)
            {
                SDL_FRect cell = { (float)(mx + s * SECTOR_CELL_W), (float)(y + 2), (float)(SECTOR_CELL_W - 2), (float)(LINE_HEIGHT - 4) };
                int r = 55, g = 55, b = 60;
                if (lastMask & (1u << s))
                {
                    int tr = lastWrite ? 255 : 60, tg = lastWrite ? 60 : 230, tb = lastWrite ? 40 : 60;
                    r = (int)(r + (tr - r) * k);
                    g = (int)(g + (tg - g) * k);
                    b = (int)(b + (tb - b) * k);
                }
                SDL_SetRenderDrawColor(renderer, (u8)r, (u8)g, (u8)b, 255);
                SDL_RenderFillRect(renderer, &cell);
                if (s == fs.headSector)
                {
                    SDL_SetRenderDrawColor(renderer, 255, 230, 0, 255);
                    SDL_FRect box = { cell.x - 1, cell.y - 1, cell.w + 2, cell.h + 2 };
                    SDL_RenderRect(renderer, &box);
                }
                std::string num = std::format("{}", s);
                fr.RenderText(renderer, num, tp.Col(ThemeColor::TextGeneral), (int)(cell.x + cell.w / 2) - cw * (int)num.size() / 2, y, FontType::Text);
            }
        }
        y += LINE_HEIGHT;
    }

    return PaintOps(renderer, drive, act, ix, y, FLOPPY_OPS);
}

int DriveWindow::PaintHardDrive(SDL_Renderer* renderer, int n, bool mounted, const maduae_hd_config& hd, int x, int y)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    int unit = MADUAE_UNIT_HD + n;
    int cw = fr.GetCharactorWidth(FontType::Text, '0');
    maduae_drive_activity act;
    UaeBridge::Instance().GetDriveActivity(unit, act);
    auto& last = act.ops[(act.count + MADUAE_DRIVE_HISTORY - 1) % MADUAE_DRIVE_HISTORY];
    bool recent = act.count && m_drives.m_frame - last.frame < DRIVE_RECENT_FRAMES;
    PaintLed(renderer, x, y, recent ? (last.write ? SDL_Color{ 255, 60, 40, 255 } : SDL_Color{ 60, 230, 60, 255 }) : SDL_Color{ 50, 50, 50, 255 });
    int tx = x + DRIVE_LED + 8;
    fr.RenderText(renderer, std::format("HD{}:", n), tp.Col(ThemeColor::TextHighlight), tx, y, FontType::Text);
    tx += cw * 6;
    if (!mounted)
    {
        fr.RenderText(renderer, "not mounted", tp.Col(ThemeColor::TextComment), tx, y, FontType::Text);
        return y + LINE_HEIGHT;
    }
    const ImageInfo* img = hd.folder ? nullptr : &HardfileInfo(unit, hd);
    std::string device = hd.device[0] ? std::format("{}:   ", hd.device) : "";
    fr.RenderText(renderer, std::format("{}{}   {}", device, hd.folder ? "folder" : "hardfile", FileName(hd.path)),
        tp.Col(ThemeColor::TextString), tx, y, FontType::Text);
    y += LINE_HEIGHT;
    int ix = x + DRIVE_INDENT;
    std::string line;
    if (hd.folder)
        line = std::format("volume \"{}\"", hd.volume);
    else
    {
        line = img->m_text;
        if (img->m_partitions.empty() && hd.surfaces && hd.sectors)
            line += std::format("   {} byte blocks, {} surfaces x {} sectors, {} reserved", hd.blocksize, hd.surfaces, hd.sectors, hd.reserved);
    }
    if (!img || img->m_partitions.empty())
        line += std::format("   boot priority {}", hd.bootpri);
    if (hd.readonly)
        line += "   read only";
    fr.RenderText(renderer, line, tp.Col(ThemeColor::TextGeneral), ix, y, FontType::Text);
    y += LINE_HEIGHT;
    if (img && !img->m_partitions.empty())
    {
        std::string parts;
        for (auto& p : img->m_partitions)
            parts += (parts.empty() ? "" : "   ") + p.m_text;
        fr.RenderText(renderer, parts, tp.Col(ThemeColor::TextGeneral), ix, y, FontType::Text);
        y += LINE_HEIGHT;
    }
    fr.RenderText(renderer, hd.path, tp.Col(ThemeColor::TextComment), ix, y, FontType::Text);
    y += LINE_HEIGHT;
    return PaintOps(renderer, unit, act, ix, y, HD_OPS);
}

void DriveWindow::Paint(SDL_Renderer* renderer, const Recti& dirtyArea)
{
    auto& fr = FontRenderer::Instance();
    auto& tp = Application::Instance().GetThemeProperties();
    auto& bridge = UaeBridge::Instance();
    m_drives = bridge.GetDrives();
    UaeState state = bridge.GetState();
    m_fps = state.m_frameLines && state.m_frameLines < 290 ? 60 : 50;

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
    if (!m_drives.m_valid)
    {
        fr.RenderText(renderer, "the emulator hasn't started", tp.Col(ThemeColor::TextComment), x, y, FontType::Text);
        y += LINE_HEIGHT;
    }
    else
    {
        fr.RenderText(renderer, std::format("{}   (Delete clears the activity)", bridge.HasStopped() ? "STOPPED" : "RUNNING"),
            tp.Col(ThemeColor::TextLabel), x, y, FontType::Text);
        y += LINE_HEIGHT + DRIVE_GAP / 2;
        for (int i = 0; i < MADUAE_FLOPPY_UNITS; i++)
        {
            if (i > 0 && !m_drives.m_floppy[i].enabled)
                continue;
            y = PaintFloppy(renderer, i, m_drives.m_floppy[i], x, y) + DRIVE_GAP;
        }
        // HD0: and HD1: always, more when mounted
        for (int i = 0; i < MADUAE_HD_UNITS; i++)
        {
            if (i >= 2 && !m_drives.m_hdMounted[i])
                continue;
            y = PaintHardDrive(renderer, i, m_drives.m_hdMounted[i], m_drives.m_hd[i], x, y) + DRIVE_GAP;
        }
    }

    SDL_SetRenderClipRect(renderer, &oldClip);
    m_clientContentSize.x = 1100;
    m_clientContentSize.y = y - yTop + BORDER_MARGIN * 2;
    LayoutScrollbars();
}

bool DriveWindow::HandleEvent(SDL_Event* e)
{
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.key == SDLK_DELETE)
    {
        UaeBridge::Instance().ClearDriveActivity();
        return true;
    }
    return WindowBase::HandleEvent(e);
}

bool DriveWindow::Tick()
{
    // repaint when a drive's state or activity changes, and while the light and track colours fade
    auto& bridge = UaeBridge::Instance();
    UaeDrives drives = bridge.GetDrives();
    u64 seen = 1469598103934665603ull;
    auto hash = [&seen](const void* p, size_t n)
        {
            for (size_t i = 0; i < n; i++)
                seen = (seen ^ ((const u8*)p)[i]) * 1099511628211ull;
        };
    for (auto& fs : drives.m_floppy)
    {
        maduae_floppy_state f = fs;
        f.mfmPos = 0;           // changes all the time the disk spins: the sector under the head covers it
        f.dmaPtr = 0;
        f.dmaWordsLeft /= 256;
        hash(&f, sizeof f);
    }
    hash(drives.m_hdMounted, sizeof drives.m_hdMounted);
    u32 latest = 0;
    for (int u = 0; u < MADUAE_DRIVE_UNITS; u++)
    {
        maduae_drive_activity act;
        bridge.GetDriveActivity(u, act);
        hash(&act.count, sizeof act.count);
        if (act.count)
        {
            u32 f = act.ops[(act.count - 1) % MADUAE_DRIVE_HISTORY].frame;
            if (f > latest)
                latest = f;
        }
    }
    // fading: repaint about 5 times a second for a while after the last op ("N s ago" too)
    u32 age = drives.m_frame - latest;
    if (latest && age < 120u * 50)
    {
        u32 step = age < 50 * TRACK_FADE_SECONDS ? 10 : 50;
        u32 bucket = drives.m_frame / step;
        hash(&bucket, sizeof bucket);
    }
    hash(&drives.m_valid, sizeof drives.m_valid);
    bool stopped = bridge.HasStopped();
    hash(&stopped, sizeof stopped);
    if (seen != m_tickSeen)
    {
        m_tickSeen = seen;
        return true;
    }
    return false;
}

void DriveWindow::SaveTokens(std::vector<std::string>& layoutTokens)
{
    layoutTokens.push_back("DRIVES");
}

bool DriveWindow::CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx)
{
    if (layoutTokens[idx] != "DRIVES")
        return false;

    idx++;
    layout->m_tabs.push_back(new DriveWindow);
    return true;
}

void DriveWindow::MessageChild(WindowLayout* layout, struct WindowMessageStruct& msg)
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

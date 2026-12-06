#include "common.h"
#include "AdfWriter.h"
#include <fstream>
#include <map>
#include <ctime>
#include <functional>
#include <format>

namespace
{
    constexpr int RootBlock = 880;
    constexpr int BitmapBlock = 881;
    constexpr int HashSize = 72;            // hash table / data block pointers per block
    constexpr int OfsDataSize = 488;        // payload of an OFS data block

    constexpr u32 T_HEADER = 2;
    constexpr u32 T_DATA = 8;
    constexpr u32 T_LIST = 16;
    constexpr u32 ST_ROOT = 1;
    constexpr u32 ST_USERDIR = 2;
    constexpr u32 ST_FILE = (u32)-3;

    struct Image
    {
        std::vector<u8> m_data = std::vector<u8>(Adf::DiskSize, 0);

        u8* Block(int b) { return m_data.data() + b * Adf::SectorSize; }
        void Put32(int b, int byteOffset, u32 v)
        {
            u8* p = Block(b) + byteOffset;
            p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v;
        }
        u32 Get32(int b, int byteOffset)
        {
            u8* p = Block(b) + byteOffset;
            return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
        }
        // standard block checksum: the longs of the block sum to 0
        void Checksum(int b, int checksumOffset)
        {
            Put32(b, checksumOffset, 0);
            u32 sum = 0;
            for (int i = 0; i < Adf::SectorSize; i += 4)
                sum += Get32(b, i);
            Put32(b, checksumOffset, (u32)-(i32)sum);
        }
        void PutName(int b, const std::string& name)
        {
            // BSIZE-80: length byte + up to 30 characters
            u8* p = Block(b) + Adf::SectorSize - 80;
            size_t n = (std::min<size_t>)(name.size(), 30);
            p[0] = (u8)n;
            memcpy(p + 1, name.data(), n);
        }
        void PutDate(int b, int byteOffset, u32 days, u32 mins, u32 ticks)
        {
            Put32(b, byteOffset, days);
            Put32(b, byteOffset + 4, mins);
            Put32(b, byteOffset + 8, ticks);
        }
        bool Save(const std::filesystem::path& path, std::string& error)
        {
            std::error_code ec;
            std::filesystem::create_directories(path.parent_path(), ec);
            std::ofstream f(path, std::ios::binary);
            if (!f)
            {
                error = "can't write " + path.string();
                return false;
            }
            f.write((const char*)m_data.data(), m_data.size());
            return f.good();
        }
    };

    // boot block checksum: sum of the 256 longs with carry wrap around, inverted
    void BootChecksum(Image& img)
    {
        img.Put32(0, 4, 0);
        u32 sum = 0;
        for (int i = 0; i < 1024; i += 4)
        {
            u32 v = ((u32)img.m_data[i] << 24) | ((u32)img.m_data[i + 1] << 16) | ((u32)img.m_data[i + 2] << 8) | img.m_data[i + 3];
            u32 old = sum;
            sum += v;
            if (sum < old)
                sum++;
        }
        img.Put32(0, 4, ~sum);
    }

    // AmigaDOS name hash (OFS/FFS without international mode)
    int NameHash(const std::string& name)
    {
        u32 hash = (u32)name.size();
        for (char c : name)
        {
            u8 u = (u8)c;
            if (u >= 'a' && u <= 'z')
                u -= 'a' - 'A';
            hash = (hash * 13 + u) & 0x7ff;
        }
        return (int)(hash % HashSize);
    }

    // days since 1 Jan 1978, minutes past midnight, ticks (1/50 s)
    void AmigaNow(u32& days, u32& mins, u32& ticks)
    {
        time_t now = time(nullptr);
        i64 secs = (i64)now - 252460800;    // 1978-01-01 in Unix time
        if (secs < 0)
            secs = 0;
        days = (u32)(secs / 86400);
        mins = (u32)((secs % 86400) / 60);
        ticks = (u32)((secs % 60) * 50);
    }
}

bool Adf::WriteTrackloader(const std::filesystem::path& adf, const std::vector<u8>& bootblock, const std::vector<u8>& program, std::string& error)
{
    if (bootblock.size() < 32 || bootblock.size() > 1024)
    {
        error = std::format("the bootblock is {} bytes: it must fit in 1024", bootblock.size());
        return false;
    }
    if (memcmp(bootblock.data(), "DOS", 3) != 0 || memcmp(bootblock.data() + TrackloaderMagicOffset, "MADL", 4) != 0)
    {
        error = "the bootblock doesn't follow MadUAE's layout ('DOS' at 0, 'MADL' at 16: see support/bootblock.asm)";
        return false;
    }
    if (program.size() > DiskSize - 1024)
    {
        error = std::format("the program is {} bytes: more than fits on a disk after the bootblock ({})", program.size(), DiskSize - 1024);
        return false;
    }

    Image img;
    memcpy(img.m_data.data(), bootblock.data(), bootblock.size());
    img.Put32(0, TrackloaderOffsetOffset, 1024);
    img.Put32(0, TrackloaderSizeOffset, (u32)program.size());
    memcpy(img.m_data.data() + 1024, program.data(), program.size());
    BootChecksum(img);
    return img.Save(adf, error);
}

bool Adf::WriteOFS(const std::filesystem::path& adf, const std::string& volumeName, const std::vector<File>& files, std::string& error)
{
    Image img;
    u32 days, mins, ticks;
    AmigaNow(days, mins, ticks);

    // boot block: the standard Kickstart 1.x/2.x/3.x one (FindResident("dos.library") and return its init)
    static const u8 s_bootCode[] =
    {
        0x43, 0xfa, 0x00, 0x18,         // lea dosname(pc),a1
        0x4e, 0xae, 0xff, 0xa0,         // jsr _LVOFindResident(a6)
        0x4a, 0x80,                     // tst.l d0
        0x67, 0x0a,                     // beq.s .err
        0x20, 0x40,                     // move.l d0,a0
        0x20, 0x68, 0x00, 0x16,         // move.l RT_INIT(a0),a0
        0x70, 0x00,                     // moveq #0,d0
        0x4e, 0x75,                     // rts
        0x70, 0xff,                     // .err moveq #-1,d0
        0x4e, 0x75,                     // rts
        'd', 'o', 's', '.', 'l', 'i', 'b', 'r', 'a', 'r', 'y', 0,
    };
    memcpy(img.m_data.data(), "DOS\0", 4);
    img.Put32(0, 8, RootBlock);
    memcpy(img.m_data.data() + 12, s_bootCode, sizeof s_bootCode);
    BootChecksum(img);

    std::vector<bool> used(Sectors, false);
    used[0] = used[1] = used[RootBlock] = used[BitmapBlock] = true;
    int next = RootBlock + 2;
    auto allocBlock = [&]() -> int
        {
            for (int tries = 0; tries < Sectors; tries++)
            {
                if (next >= Sectors)
                    next = 2;
                int b = next++;
                if (!used[b])
                {
                    used[b] = true;
                    return b;
                }
            }
            return -1;
        };

    // the directory tree: dir block -> its hash table lives in the block itself (offset 0x18)
    std::map<std::string, int> dirs;        // lower case path ("" = root) -> block
    dirs[""] = RootBlock;

    auto link = [&](int dirBlock, int entryBlock, const std::string& name)
        {
            int h = NameHash(name);
            int htOffset = 0x18 + h * 4;
            img.Put32(entryBlock, SectorSize - 16, img.Get32(dirBlock, htOffset));      // hash_chain = old head
            img.Put32(dirBlock, htOffset, (u32)entryBlock);
        };

    auto lower = [](std::string s) { for (auto& c : s) c = (char)tolower((u8)c); return s; };

    std::function<int(const std::string&)> getDir = [&](const std::string& path) -> int
        {
            auto key = lower(path);
            auto it = dirs.find(key);
            if (it != dirs.end())
                return it->second;
            size_t slash = path.find_last_of('/');
            std::string parentPath = slash == std::string::npos ? "" : path.substr(0, slash);
            std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
            int parent = getDir(parentPath);
            if (parent < 0)
                return -1;
            int b = allocBlock();
            if (b < 0)
                return -1;
            img.Put32(b, 0, T_HEADER);
            img.Put32(b, 4, (u32)b);
            img.PutDate(b, SectorSize - 92, days, mins, ticks);
            img.PutName(b, name);
            img.Put32(b, SectorSize - 12, (u32)parent);
            img.Put32(b, SectorSize - 4, ST_USERDIR);
            link(parent, b, name);
            dirs[key] = b;
            return b;
        };

    std::vector<int> checksumBlocks;        // headers, dirs and extension blocks get their checksum at the end

    for (auto& file : files)
    {
        std::string path = file.m_path;
        size_t slash = path.find_last_of('/');
        std::string dirPath = slash == std::string::npos ? "" : path.substr(0, slash);
        std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
        if (name.empty() || name.size() > 30)
        {
            error = "bad file name on the disk: '" + path + "' (1 to 30 characters)";
            return false;
        }
        int dir = getDir(dirPath);
        int header = allocBlock();
        if (dir < 0 || header < 0)
        {
            error = "the files don't fit on the disk";
            return false;
        }

        int dataBlockCount = (int)((file.m_data.size() + OfsDataSize - 1) / OfsDataSize);
        std::vector<int> dataBlocks;
        for (int i = 0; i < dataBlockCount; i++)
        {
            int b = allocBlock();
            if (b < 0)
            {
                error = "the files don't fit on the disk";
                return false;
            }
            dataBlocks.push_back(b);
        }

        // OFS data blocks
        for (int i = 0; i < dataBlockCount; i++)
        {
            int b = dataBlocks[i];
            size_t offset = (size_t)i * OfsDataSize;
            u32 size = (u32)(std::min<size_t>)(OfsDataSize, file.m_data.size() - offset);
            img.Put32(b, 0, T_DATA);
            img.Put32(b, 4, (u32)header);
            img.Put32(b, 8, (u32)(i + 1));
            img.Put32(b, 12, size);
            img.Put32(b, 16, i + 1 < dataBlockCount ? (u32)dataBlocks[i + 1] : 0);
            memcpy(img.Block(b) + 24, file.m_data.data() + offset, size);
            img.Checksum(b, 20);
        }

        // the header holds the first 72 data block pointers (in reverse order), extension blocks the rest
        img.Put32(header, 0, T_HEADER);
        img.Put32(header, 4, (u32)header);
        img.Put32(header, 16, dataBlockCount ? (u32)dataBlocks[0] : 0);
        img.Put32(header, SectorSize - 188, (u32)file.m_data.size());
        img.PutDate(header, SectorSize - 92, days, mins, ticks);
        img.PutName(header, name);
        img.Put32(header, SectorSize - 12, (u32)dir);
        img.Put32(header, SectorSize - 4, ST_FILE);
        link(dir, header, name);

        int listBlock = header;
        int index = 0;
        while (true)
        {
            int count = (std::min)(HashSize, dataBlockCount - index);
            img.Put32(listBlock, 8, (u32)count);
            for (int i = 0; i < count; i++)
                img.Put32(listBlock, 0x18 + (HashSize - 1 - i) * 4, (u32)dataBlocks[index + i]);
            index += count;
            checksumBlocks.push_back(listBlock);
            if (index >= dataBlockCount)
                break;

            int ext = allocBlock();
            if (ext < 0)
            {
                error = "the files don't fit on the disk";
                return false;
            }
            img.Put32(ext, 0, T_LIST);
            img.Put32(ext, 4, (u32)ext);
            img.Put32(ext, SectorSize - 12, (u32)header);
            img.Put32(ext, SectorSize - 4, ST_FILE);
            img.Put32(listBlock, SectorSize - 8, (u32)ext);
            listBlock = ext;
        }
    }

    // root block
    img.Put32(RootBlock, 0, T_HEADER);
    img.Put32(RootBlock, 12, HashSize);
    img.Put32(RootBlock, SectorSize - 200, 0xffffffff);     // bitmap valid
    img.Put32(RootBlock, SectorSize - 196, BitmapBlock);
    img.PutDate(RootBlock, SectorSize - 92, days, mins, ticks);
    img.PutName(RootBlock, volumeName.empty() ? std::string("MadUAE") : volumeName);
    img.PutDate(RootBlock, SectorSize - 40, days, mins, ticks);
    img.PutDate(RootBlock, SectorSize - 28, days, mins, ticks);
    img.Put32(RootBlock, SectorSize - 4, ST_ROOT);

    for (auto& [path, block] : dirs)
        checksumBlocks.push_back(block);
    for (int b : checksumBlocks)
        img.Checksum(b, 20);

    // bitmap: one bit per block from block 2, set = free
    for (int b = 2; b < Sectors; b++)
    {
        if (used[b])
            continue;
        int bit = b - 2;
        int offset = 4 + (bit / 32) * 4;
        img.Put32(BitmapBlock, offset, img.Get32(BitmapBlock, offset) | (1u << (bit % 32)));
    }
    img.Checksum(BitmapBlock, 0);

    return img.Save(adf, error);
}

#pragma once
//==================================================================================================================================
// Writes 880K Amiga floppy images (ADF: 1760 sectors of 512 bytes, DD).
//
//  - trackloader disks: a bootblock (MadUAE's support/bootblock.asm, assembled to a binary) followed by the program, an Amiga
//    executable, from sector 2. The bootblock reads it with trackdisk.device, loads and relocates its hunks, and runs it.
//  - AmigaOS disks: an OFS (old file system) disk with a standard boot block, any files and folders (for MadUAE's OS template:
//    the program plus s/startup-sequence running it).
//==================================================================================================================================
#include <filesystem>
#include <string>
#include <vector>

namespace Adf
{
    constexpr int SectorSize = 512;
    constexpr int Sectors = 1760;
    constexpr u32 DiskSize = SectorSize * Sectors;

    // the bootblock layout MadUAE's trackloader bootblock follows (support/bootblock.asm):
    //   0 'DOS',0   4 checksum   8 880   12 bra.w start   16 'MADL'   20 program offset (bytes)   24 program size (bytes)
    constexpr int TrackloaderMagicOffset = 16;
    constexpr int TrackloaderOffsetOffset = 20;
    constexpr int TrackloaderSizeOffset = 24;

    bool WriteTrackloader(const std::filesystem::path& adf, const std::vector<u8>& bootblock, const std::vector<u8>& program, std::string& error);

    struct File
    {
        std::string m_path;     // Amiga path on the disk, folders separated by '/', e.g. "s/startup-sequence"
        std::vector<u8> m_data;
    };
    bool WriteOFS(const std::filesystem::path& adf, const std::string& volumeName, const std::vector<File>& files, std::string& error);
}

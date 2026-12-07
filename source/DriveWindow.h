#pragma once

#include "WindowBase.h"
#include <string>
#include <vector>
#include "UaeBridge.h"

// The Amiga's drives: DF0:-DF3: (the connected ones) and the mounted drives HD0:, HD1:... For each: what is in it, and what it
// is doing. Floppies show the motor, the head's track and the sector passing under it, disk DMA, a map of the tracks read and
// written recently and the sectors the last transfer covered. Hard drives show the image or folder, and the blocks or files
// read and written. Each drive lists its latest operations. Delete clears the activity.
class DriveWindow : public WindowBase
{
public:
    DriveWindow();
    ~DriveWindow();

    void Paint(SDL_Renderer* renderer, const Recti& dirtyArea) override;
    bool HandleEvent(SDL_Event* e) override;
    bool Tick() override;
    void SaveTokens(std::vector<std::string>& layoutTokens) override;
    static bool CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx);
    void MessageChild(WindowLayout* layout, struct WindowMessageStruct& msg) override;

protected:
    // what the image file says about the disk (AmigaDOS volume name, file system), read once per image
    struct Partition
    {
        std::string m_name;     // DH0
        u64 m_firstBlock = 0;   // 512 byte blocks from the start of the image
        u64 m_lastBlock = 0;
        std::string m_text;     // "DH0 PFS\3 1.2 GB bootable"
    };
    struct ImageInfo
    {
        std::string m_path;
        bool m_writtenTo = false;
        std::string m_text;
        std::vector<Partition> m_partitions;    // a partitioned hardfile's (RDB)
    };
    const std::string& FloppyImageInfo(int drive, const maduae_floppy_state& fs);
    const ImageInfo& HardfileInfo(int unit, const maduae_hd_config& hd);

    int PaintFloppy(SDL_Renderer* renderer, int drive, const maduae_floppy_state& fs, int x, int y);
    int PaintHardDrive(SDL_Renderer* renderer, int n, bool mounted, const maduae_hd_config& hd, int x, int y);
    int PaintOps(SDL_Renderer* renderer, int unit, const maduae_drive_activity& act, int x, int y, int maxOps);
    void PaintLed(SDL_Renderer* renderer, int x, int y, SDL_Color col);
    std::string Ago(u32 frame) const;
    std::string OpText(int unit, const maduae_drive_op& op) const;

    UaeDrives m_drives;
    u32 m_fps = 50;
    ImageInfo m_imageInfo[MADUAE_DRIVE_UNITS];
    u64 m_tickSeen = 0;
};

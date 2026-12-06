#pragma once

#include "WindowTree.h"
#include "FontRenderer.h"
#include "IconRenderer.h"
#include "WindowManager.h"
#include "Singleton.h"
#include "UaeBridge.h"
#include <array>

#define VERSION "0.1.0"

// machines the Amiga menu offers (WinUAE quickstart configurations)
enum class UaeModel
{
    A500,       // OCS, 68000, 512k chip + 512k slow, Kickstart 1.3
    A500Plus,   // ECS, 68000, 1M chip, Kickstart 2.04
    A600,       // ECS, 68000, 1M chip, Kickstart 2.05
    A1200,      // AGA, 68EC020, 2M chip, Kickstart 3.x
    A4000,      // AGA, 68030, 2M chip + fast, Kickstart 3.x
    Count
};
const char* UaeModelName(UaeModel model);

enum class ThemeColor
{
    TitleBar,
    MenuText,
    MenuItemText,
    MenuItemBackground,
    MenuItemBackgroundSelected,
    WindowBackground,
    WindowClientEmpty,
    LayoutSplit,
    TabBackground,
    TabText,
    TabTextModified,
    TabTextSelected,
    TabHighlight,
    SourceBackground,
    SourceBackgroundSelected,
    ScrollBarBackground,
    ScrollBar,
    ScrollBarSelected,
    Cursor,
    TextHighlight,
    HighlightLine,
    HighlightArea,
    WindowEdgeLight,
    WindowEdgeDark,
    WindowEdgeLightSelected,
    WindowEdgeDarkSelected,

    SearchTitleBack,
    SearchTextBack,
    SearchTextBackSelected,
    SearchTitle,
    SearchText,

    TextGeneral,
    TextOperator,
    TextString,
    TextLabel,
    TextComment,

    MAX
};
constexpr size_t NumThemeColor = static_cast<size_t>(ThemeColor::MAX);

using OutputWatcherFunc = std::function<bool(const std::string&)>;

struct ThemeProperties
{
    bool m_system = false;      // system themes don't get written to properties
    std::string m_name;
    std::array<SDL_Color, NumThemeColor> m_colors;

    const SDL_Color &Col(ThemeColor col)
    {
        return m_colors[(int)col];
    }
    void SetRenderDrawColor(SDL_Renderer *renderer, ThemeColor tc)
    {
        auto& c = m_colors[(int)tc];
        SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
    }
};



class Application : public Singleton<Application>
{
public:
    int Run();

    void Quit() { m_quit = true; }

    void SelectTheme(const char *theme);
    ThemeProperties& GetThemeProperties() { return *m_activeTheme; }

    bool SendShellCommand(const std::string& command);
    void AddShellWatcher(OutputWatcherFunc watchFunc);
    void AddShellWatcherOnce(OutputWatcherFunc watchFunc);

    void ShowLines(bool enable);
    void ShowBytes(bool enable);

    // Amiga menu
    void Uae_SetVolume(int volume);
    void Uae_SetModel(UaeModel model, bool reset);
    void Uae_SetKickstart(const std::string& path, bool reset);   // empty = built-in AROS
    void Uae_InsertDisk(int drive, const std::string& path);      // empty = eject
    void Uae_SetHardDrive(int unit, bool folder, const std::string& path);    // empty path = remove; hard resets
    void Uae_SetPAL(bool enable);
    void Uae_SetFastRam(int mb);
    void Uae_SetSlowRam(int units);                 // 256K units, -1 = the model's own
    bool IsPAL() { return m_uae_pal; }

protected:
    void CreateShellProcess();
    void ProcessShellOutput();
    void DestroyShellProcess();

    void StartEmulator();
    void UpdateAmigaMenus();
    std::vector<std::string> FloppyOptions();   // drive types and disks for DF0..DF2, as option lines

    void CreateSettings();
    void CreateMenus();
    void CreateThemes();
    void AddCustomEvents();
    void LoadThemesFromSettings();
    void SaveThemesToSettings();
    ThemeProperties* FindTheme(const char* name);

    bool m_quit = false;
    ThemeProperties* m_activeTheme;
    std::vector<ThemeProperties*> m_themes;

    SDL_Process* m_shellProcess;
    SDL_IOStream* m_shellInput;
    SDL_IOStream* m_shellOutput;
    std::string m_shellOutputLine;

    WindowMenuItem* m_themeMenu;
    WindowMenuItem* m_showLinesMenu;
    WindowMenuItem* m_showBytesMenu;

    WindowMenuItem* m_uaeModelMenu;
    WindowMenuItem* m_uaeKickstartMenu;
    static constexpr int c_uaeDrives = 3;           // DF0, DF1, DF2
    WindowMenuItem* m_uaeDfMenu[c_uaeDrives];
    static constexpr int c_uaeHardDrives = 2;       // DH0, DH1
    WindowMenuItem* m_uaeDhMenu[c_uaeHardDrives];
    WindowMenuItem* m_uaeVolumeMenu;
    WindowMenuItem* m_uaeVideoStandardMenu;
    WindowMenuItem* m_uaeFastRamMenu;
    WindowMenuItem* m_uaeSlowRamMenu;

    UaeModel m_uae_model = UaeModel::A500;
    std::string m_uae_kickstart;
    std::string m_uae_df[c_uaeDrives];
    UaeHardDrive m_uae_dh[c_uaeHardDrives];
    int m_uae_vol = 100;
    bool m_uae_pal = true;
    int m_uae_fastRam = 0;                          // Zorro II fast RAM, MB (0 to 8)
    int m_uae_slowRam = -1;                         // slow RAM in 256K units (0 to 6), -1 = the model's own
    std::string SlowRamOption() const;              // the bogomem_size line, empty for the model's own

    std::mutex m_watcherLock;
    std::vector<OutputWatcherFunc> m_watchers;
    std::vector<OutputWatcherFunc> m_watchersOnce;
};


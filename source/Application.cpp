#include "common.h"
#include "Application.h"
#include "WindowTree.h"
#include "IconRenderer.h"
#include "WindowBase.h"
#include "WindowMenuList.h"
#include "Settings.h"
#include "SourceFileManager.h"
#include "LogManager.h"
#include "ProjectListWindow.h"
#include "MemViewWindow.h"
#include "CopperWindow.h"
#include "DriveWindow.h"
#include "BlitterWindow.h"
#include "DisplayWindow.h"
#include "SpriteWindow.h"
#include "SoundWindow.h"
#include "OutputWindow.h"
#include "UndoBufferWindow.h"
#include "SearchWindow.h"
#include "EmuScreenWindow.h"
#include "DisAssemblyWindow.h"
#include "UaeBridge.h"
#include "FunctionsWindow.h"
#include "AmigaBuild.h"
#include <filesystem>

u32 CustomEvent_Timer = 0;

typedef void (SDLCALL* SDL_DialogFileCallback)(void* userdata, const char* const* filelist, int filter);

static const char* s_themecolor_name[NumThemeColor] =
{
    "TitleBar",
    "MenuText",
    "MenuItemText",
    "MenuItemBackground",
    "MenuItemBackgroundSelected",
    "WindowBackground",
    "WindowClientEmpty",
    "LayoutSplit",
    "TabBackground",
    "TabText",
    "TabTextModified",
    "TabTextSelected",
    "TabHighlight",
    "SourceBackground",
    "SourceBackgroundSelected",
    "ScrollBarBackground",
    "ScrollBar",
    "ScrollBarSelected",
    "Cursor",
    "TextHighlight",
    "HighlightLine",
    "HighlightArea",
    "WindowEdgeLight",
    "WindowEdgeDark",
    "WindowEdgeLightSelected",
    "WindowEdgeDarkSelected",
    "SearchTitleBack",
    "SearchTextBack",
    "SearchTextBackSelected",
    "SearchTitle",
    "SearchText",
    "TextGeneral",
    "TextOperator",
    "TextString",
    "TextLabel",
    "TextComment"
};

SDL_DialogFileFilter s_filters[] =
{
    { "Asm Files", "asm" },
    { "C Files", "c" },
    { "Text Files", "txt" },
    { "All Files", "*" }
};

SDL_DialogFileFilter s_diskFilters[] =
{
    { "Disk images", "adf;adz;dms;ipf;scp;fdi;zip" },
    { "All Files", "*" }
};

SDL_DialogFileFilter s_hardfileFilters[] =
{
    { "Hard drive images", "hdf;hdz;vhd;img;hda" },
    { "All files", "*" }
};

SDL_DialogFileFilter s_kickstartFilters[] =
{
    { "Kickstart ROMs", "rom;bin;a500;a1200" },
    { "All Files", "*" }
};

// directory the file requestors open in: the one the last file was picked from, else the current directory
static std::string GetLastFileDir()
{
    std::string dir = Settings::Instance().GetString(SETTING_LAST_DIR);
    std::error_code ec;
    if (dir.empty() || !std::filesystem::is_directory(dir, ec))
        dir = std::filesystem::current_path().string();
    return dir;
}

// remember the directory of a file picked from a file requestor.
// SDL may call the dialog callbacks on another thread, so everything the callbacks do runs on the main thread.
static void RunOnMainThread(std::function<void()> func)
{
    auto f = new std::function<void()>(std::move(func));
    SDL_RunOnMainThread([](void* userdata)
        {
            auto f = (std::function<void()>*)userdata;
            (*f)();
            delete f;
        }, f, false);
}

static void RememberFileDir(const char* file)
{
    std::string dir = std::filesystem::path(file).parent_path().string();
    RunOnMainThread([dir]()
        {
            if (!dir.empty())
            {
                Settings::Instance().SetString(SETTING_LAST_DIR, dir);
                Settings::Instance().Save();
            }
        });
}

void LoadFileCallback(void* userdata, const char* const* filelist, int filter)
{
    if (filelist && *filelist)
    {
        RememberFileDir(*filelist);
        std::vector<std::string> paths;
        while (*filelist)
        {
            paths.push_back(std::string(*filelist));
            filelist++;
        }

        SourceFileManager::Instance().RequestLoadFiles(paths);
    }
    else
    {
        Log("No File Selected\n");
    }
}

// File > New Amiga Project: userdata is the template name (data/templates/<name>)
void NewProjectCallback(void* userdata, const char* const* filelist, int filter)
{
    if (filelist && *filelist)
    {
        std::string dir = *filelist;
        std::string templateName = (const char*)userdata;
        RunOnMainThread([dir, templateName]()
            {
                std::string error;
                LogManager::Instance().Clear(LogGroup::Build);
                if (!AmigaBuild::CreateProject(dir, templateName, error))
                {
                    Log(LogGroup::Build, "New project failed: {}\n", error);
                    return;
                }
                Log(LogGroup::Build, "Created a {} project in {}. Ctrl+F5 builds and runs it.\n", templateName, dir);
                Settings::Instance().SetString(SETTING_LAST_DIR, dir);
                Settings::Instance().Save();
                SourceFileManager::Instance().RequestLoadFiles({ (std::filesystem::path(dir) / "main.c").string() });
            });
    }
}

void InsertDiskCallback(void* userdata, const char* const* filelist, int filter)
{
    if (filelist && *filelist)
    {
        RememberFileDir(*filelist);
        std::string path = *filelist;
        int drive = (int)(intptr_t)userdata;
        RunOnMainThread([drive, path]() { Application::Instance().Uae_InsertDisk(drive, path); });
    }
}

void HardfileCallback(void* userdata, const char* const* filelist, int filter)
{
    if (filelist && *filelist)
    {
        RememberFileDir(*filelist);
        std::string path = *filelist;
        int unit = (int)(intptr_t)userdata;
        RunOnMainThread([unit, path]() { Application::Instance().Uae_SetHardDrive(unit, false, path); });
    }
}

void HardDriveFolderCallback(void* userdata, const char* const* filelist, int filter)
{
    if (filelist && *filelist)
    {
        std::string path = *filelist;
        int unit = (int)(intptr_t)userdata;
        RunOnMainThread([path]() { Settings::Instance().SetString(SETTING_LAST_DIR, path); });
        RunOnMainThread([unit, path]() { Application::Instance().Uae_SetHardDrive(unit, true, path); });
    }
}

void KickstartCallback(void* userdata, const char* const* filelist, int filter)
{
    if (filelist && *filelist)
    {
        // not remembered as the last folder: the ROM dialog always opens in data\Roms
        std::string path = *filelist;
        RunOnMainThread([path]() { Application::Instance().Uae_SetKickstart(path, true); });
    }
}

void SaveFileCallback(void* userdata, const char* const* filelist, int filter)
{
    SourceFile* file = (SourceFile*)userdata;
    if (filelist && *filelist)
    {
        RememberFileDir(*filelist);
        SourceFileManager::Instance().RenameFile(file, *filelist);
        SourceFileManager::Instance().SaveFile(file);
    }
    else
    {
        Log("No File Selected\n");
    }
}

void Application::CreateMenus()
{
    auto& wm = WindowManager::Instance();

    auto newFile = []()
        {
            SourceFileManager::Instance().NewFile("");
        };

    auto loadFile = []()
        {
            std::string cwd = GetLastFileDir();

            SDL_ShowOpenFileDialog(
                LoadFileCallback,
                nullptr,
                nullptr,        // parent window
                s_filters,
                SDL_arraysize(s_filters),
                cwd.c_str(),
                true
            );
        };

    auto saveFile = []()
        {
            auto& sm = SourceFileManager::Instance();
            auto file = sm.GetActiveSourceFile();
            if (file)
            {
                if (file->m_path.empty())
                {
                    std::string cwd = GetLastFileDir();

                    SDL_ShowSaveFileDialog(
                        SaveFileCallback,
                        file,
                        nullptr,        // parent window
                        s_filters,
                        SDL_arraysize(s_filters),
                        cwd.c_str()        // default location
                    );
                }
                else
                {
                    sm.SaveFile(file);
                }
            }
        };

    auto saveAsFile = []()
        {
            auto& sm = SourceFileManager::Instance();
            auto file = sm.GetActiveSourceFile();
            if (file)
            {
                std::string cwd = GetLastFileDir();

                SDL_ShowSaveFileDialog(
                    SaveFileCallback,
                    file,
                    nullptr,        // parent window
                    s_filters,
                    SDL_arraysize(s_filters),
                    cwd.c_str()        // default location
                );
            }
        };

    auto exitEditor = []()
        {
            Application::Instance().Quit();
        };

    auto fileMenu = new WindowMenu;
    fileMenu->m_name = "File";

    std::string versionStr = std::format("MadUAE {}", MADUAE_VERSION);
    fileMenu->m_items.push_back(new WindowMenuItem(versionStr, []() {}));
    fileMenu->m_items.push_back(new WindowMenuItem("- - - - - - - - - -", []() {}));
    fileMenu->m_items.push_back(new WindowMenuItem("New", newFile));
    auto newProjectMenu = new WindowMenuItem("New Amiga Project");
    auto newProject = [](const char* templateName)
        {
            std::string cwd = GetLastFileDir();
            SDL_ShowOpenFolderDialog(NewProjectCallback, (void*)templateName, nullptr, cwd.c_str(), false);
        };
    newProjectMenu->m_subMenus.push_back(new WindowMenuItem("Demo / game (trackloader disk)...", [newProject]() { newProject("demo"); }));
    newProjectMenu->m_subMenus.push_back(new WindowMenuItem("AmigaOS program (DOS disk)...", [newProject]() { newProject("os"); }));
    fileMenu->m_items.push_back(newProjectMenu);
    fileMenu->m_items.push_back(new WindowMenuItem("Load", loadFile));
    fileMenu->m_items.push_back(new WindowMenuItem("Save", saveFile));
    fileMenu->m_items.push_back(new WindowMenuItem("SaveAs", saveAsFile));
    fileMenu->m_items.push_back(new WindowMenuItem("Quit MadUAE", exitEditor));
    wm.AddWindowMenu(fileMenu);

    auto styleMenu = new WindowMenu;
    styleMenu->m_name = "Style";
    m_themeMenu = new WindowMenuItem("Theme");
    for (auto theme : m_themes)
    {
        auto activateTheme = [theme]()
            {
                Application::Instance().SelectTheme(theme->m_name.c_str());
                WindowManager::Instance().PaintAll();
            };
        m_themeMenu->m_subMenus.push_back(new WindowMenuItem(theme->m_name, activateTheme));
    }
    styleMenu->m_items.push_back(m_themeMenu);

    m_showLinesMenu = new WindowMenuItem("Line Numbers");
    auto showLinesTrue = []() { Application::Instance().ShowLines(true); };
    auto showLinesFalse = []() { Application::Instance().ShowLines(false); };
    m_showLinesMenu->m_subMenus.push_back(new WindowMenuItem("Show", showLinesTrue));
    m_showLinesMenu->m_subMenus.push_back(new WindowMenuItem("Hide", showLinesFalse));
    styleMenu->m_items.push_back(m_showLinesMenu);

    m_showBytesMenu = new WindowMenuItem("Code Bytes");
    auto showBytesTrue = []() { Application::Instance().ShowBytes(true); };
    auto showBytesFalse = []() { Application::Instance().ShowBytes(false); };
    m_showBytesMenu->m_subMenus.push_back(new WindowMenuItem("Show", showBytesTrue));
    m_showBytesMenu->m_subMenus.push_back(new WindowMenuItem("Hide", showBytesFalse));
    styleMenu->m_items.push_back(m_showBytesMenu);

    wm.AddWindowMenu(styleMenu);

    auto amigaMenu = new WindowMenu;
    amigaMenu->m_name = "Amiga";

    m_uaeModelMenu = new WindowMenuItem("Model");
    for (int m = 0; m < (int)UaeModel::Count; m++)
    {
        auto setModel = [m]() { Application::Instance().Uae_SetModel((UaeModel)m, true); };
        m_uaeModelMenu->m_subMenus.push_back(new WindowMenuItem(UaeModelName((UaeModel)m), setModel));
    }
    amigaMenu->m_items.push_back(m_uaeModelMenu);

    m_uaeKickstartMenu = new WindowMenuItem("Kickstart");
    auto chooseKickstart = []()
        {
            // always data\Roms next to MadUAE.exe (release\data\Roms in a checkout): the place to keep Kickstart ROMs
            std::filesystem::path roms = AmigaBuild::DataDir() / "Roms";
            std::error_code ec;
            std::filesystem::create_directories(roms, ec);
            // the trailing separator makes Windows' dialog open the folder rather than select it as a file name
            std::string dir = roms.lexically_normal().make_preferred().string() + "\\";
            SDL_ShowOpenFileDialog(KickstartCallback, nullptr, nullptr, s_kickstartFilters, SDL_arraysize(s_kickstartFilters), dir.c_str(), false);
        };
    m_uaeKickstartMenu->m_subMenus.push_back(new WindowMenuItem("Choose ROM file...", chooseKickstart));
    m_uaeKickstartMenu->m_subMenus.push_back(new WindowMenuItem("Built-in AROS", []() { Application::Instance().Uae_SetKickstart("", true); }));
    amigaMenu->m_items.push_back(m_uaeKickstartMenu);

    for (int drive = 0; drive < c_uaeDrives; drive++)
    {
        m_uaeDfMenu[drive] = new WindowMenuItem(std::format("DF{}", drive));
        auto insertDisk = [drive]()
            {
                std::string cwd = GetLastFileDir();
                SDL_ShowOpenFileDialog(InsertDiskCallback, (void*)(intptr_t)drive, nullptr, s_diskFilters, SDL_arraysize(s_diskFilters), cwd.c_str(), false);
            };
        m_uaeDfMenu[drive]->m_subMenus.push_back(new WindowMenuItem("Insert disk...", insertDisk));
        m_uaeDfMenu[drive]->m_subMenus.push_back(new WindowMenuItem("Eject", [drive]() { Application::Instance().Uae_InsertDisk(drive, ""); }));
        amigaMenu->m_items.push_back(m_uaeDfMenu[drive]);
    }

    for (int unit = 0; unit < c_uaeHardDrives; unit++)
    {
        m_uaeDhMenu[unit] = new WindowMenuItem(std::format("DH{}", unit));
        auto mountImage = [unit]()
            {
                std::string cwd = GetLastFileDir();
                SDL_ShowOpenFileDialog(HardfileCallback, (void*)(intptr_t)unit, nullptr, s_hardfileFilters, SDL_arraysize(s_hardfileFilters), cwd.c_str(), false);
            };
        auto mountFolder = [unit]()
            {
                std::string cwd = GetLastFileDir();
                SDL_ShowOpenFolderDialog(HardDriveFolderCallback, (void*)(intptr_t)unit, nullptr, cwd.c_str(), false);
            };
        m_uaeDhMenu[unit]->m_subMenus.push_back(new WindowMenuItem("Hard drive image (HDF)...", mountImage));
        m_uaeDhMenu[unit]->m_subMenus.push_back(new WindowMenuItem("Folder...", mountFolder));
        m_uaeDhMenu[unit]->m_subMenus.push_back(new WindowMenuItem("Remove", [unit]() { Application::Instance().Uae_SetHardDrive(unit, false, ""); }));
        amigaMenu->m_items.push_back(m_uaeDhMenu[unit]);
    }

    // slow RAM ("trapdoor" RAM at $C00000): on the chip bus, so as slow as chip RAM, but the custom chips can't reach it.
    // The A500 model has 512K of it; up to 1.5MB fits below the custom chip area.
    m_uaeSlowRamMenu = new WindowMenuItem("Slow RAM");
    m_uaeSlowRamMenu->m_subMenus.push_back(new WindowMenuItem("Model default", []() { Application::Instance().Uae_SetSlowRam(-1); }));
    for (int units : { 0, 2, 4, 6 })
    {
        std::string name = units == 0 ? std::string("None") : units == 2 ? std::string("512 KB") : units == 4 ? std::string("1 MB") : std::string("1.5 MB");
        m_uaeSlowRamMenu->m_subMenus.push_back(new WindowMenuItem(name, [units]() { Application::Instance().Uae_SetSlowRam(units); }));
    }
    amigaMenu->m_items.push_back(m_uaeSlowRamMenu);

    // Zorro II fast RAM: up to 8 MB, which every model's CPU can address. Big hard drive installs (MegaAGS, WHDLoad) need it.
    m_uaeFastRamMenu = new WindowMenuItem("Fast RAM");
    for (int mb : { 0, 1, 2, 4, 8 })
        m_uaeFastRamMenu->m_subMenus.push_back(new WindowMenuItem(mb == 0 ? std::string("None") : std::format("{} MB", mb), [mb]() { Application::Instance().Uae_SetFastRam(mb); }));
    amigaMenu->m_items.push_back(m_uaeFastRamMenu);

    m_uaeVideoStandardMenu = new WindowMenuItem("Video Standard");
    m_uaeVideoStandardMenu->m_subMenus.push_back(new WindowMenuItem("PAL", []() { Application::Instance().Uae_SetPAL(true); }));
    m_uaeVideoStandardMenu->m_subMenus.push_back(new WindowMenuItem("NTSC", []() { Application::Instance().Uae_SetPAL(false); }));
    amigaMenu->m_items.push_back(m_uaeVideoStandardMenu);

    m_uaeVolumeMenu = new WindowMenuItem("Volume");
    for (int v : { 0, 20, 40, 60, 80, 100 })
    {
        std::string name = v == 0 ? "Mute" : v == 100 ? "Max" : std::to_string(v);
        m_uaeVolumeMenu->m_subMenus.push_back(new WindowMenuItem(name, [v]() { Application::Instance().Uae_SetVolume(v); }));
    }
    amigaMenu->m_items.push_back(m_uaeVolumeMenu);

    amigaMenu->m_items.push_back(new WindowMenuItem("Reset", []() { UaeBridge::Instance().Reset(false); }));
    amigaMenu->m_items.push_back(new WindowMenuItem("Hard Reset", []() { UaeBridge::Instance().Reset(true); }));

    wm.AddWindowMenu(amigaMenu);

    auto newWindowProjectList = []()
        {
            WindowManager::Instance().AddWindow(new ProjectListWindow);
            WindowManager::Instance().LayoutWindows();
        };

    auto newWindowCopper = []()
        {
            WindowManager::Instance().AddWindow(new CopperWindow);
            WindowManager::Instance().LayoutWindows();
        };

    auto newWindowDrives = []()
        {
            WindowManager::Instance().AddWindow(new DriveWindow);
            WindowManager::Instance().LayoutWindows();
        };

    auto newWindowBlitter = []()
        {
            WindowManager::Instance().AddWindow(new BlitterWindow);
            WindowManager::Instance().LayoutWindows();
        };

    auto newWindowDisplay = []()
        {
            WindowManager::Instance().AddWindow(new DisplayWindow);
            WindowManager::Instance().LayoutWindows();
        };

    auto newWindowSprites = []()
        {
            WindowManager::Instance().AddWindow(new SpriteWindow);
            WindowManager::Instance().LayoutWindows();
        };

    auto newWindowSound = []()
        {
            WindowManager::Instance().AddWindow(new SoundWindow);
            WindowManager::Instance().LayoutWindows();
        };

    auto newWindowMemView = []()
        {
            WindowManager::Instance().AddWindow(new MemViewWindow);
            WindowManager::Instance().LayoutWindows();
        };

    auto newWindowSystemOutput = []()
        {
            WindowManager::Instance().AddWindow(new OutputWindow(LogGroup::System));
            WindowManager::Instance().LayoutWindows();
        };

    auto newWindowBuildOutput = []()
        {
            WindowManager::Instance().AddWindow(new OutputWindow(LogGroup::Build));
            WindowManager::Instance().LayoutWindows();
        };

    auto newWindowUndoBuffer = []()
        {
            WindowManager::Instance().AddWindow(new UndoBufferWindow);
            WindowManager::Instance().LayoutWindows();
        };

    auto newWindowSearch = []()
        {
            WindowManager::Instance().AddWindow(new SearchWindow);
            WindowManager::Instance().LayoutWindows();
        };

    auto newWindowEmuScreen = []()
        {
            WindowManager::Instance().AddWindow(new EmuScreenWindow);
            WindowManager::Instance().LayoutWindows();
        };



    auto newWindowDisassembly = []()
        {
            WindowManager::Instance().AddWindow(new DisAssemblyWindow);
            WindowManager::Instance().LayoutWindows();
        };

    auto newWindowFunctions = []()
        {
            WindowManager::Instance().AddWindow(new FunctionsWindow);
            WindowManager::Instance().LayoutWindows();
        };

    auto toggleFrameLock = []()
        {
            auto layout = WindowManager::Instance().GetActiveWindowLayout();
            if (layout)
                layout->m_locked = !layout->m_locked;
        };

    auto windowMenu = new WindowMenu;
    windowMenu->m_name = "Windows";
    windowMenu->m_items.push_back(new WindowMenuItem("Project Files", newWindowProjectList ));
    windowMenu->m_items.push_back(new WindowMenuItem("Function List", newWindowFunctions));
    windowMenu->m_items.push_back(new WindowMenuItem("Debug Output", newWindowSystemOutput));
    windowMenu->m_items.push_back(new WindowMenuItem("Build Output", newWindowBuildOutput));
    windowMenu->m_items.push_back(new WindowMenuItem("Undo Buffer", newWindowUndoBuffer));
    windowMenu->m_items.push_back(new WindowMenuItem("Search And Replace", newWindowSearch));
    windowMenu->m_items.push_back(new WindowMenuItem("- - - - - - - - - -", []() {}));
    windowMenu->m_items.push_back(new WindowMenuItem("Emulator Screen", newWindowEmuScreen));
    windowMenu->m_items.push_back(new WindowMenuItem("Memory View", newWindowMemView));
    windowMenu->m_items.push_back(new WindowMenuItem("Disassembly", newWindowDisassembly));
    windowMenu->m_items.push_back(new WindowMenuItem("Copper", newWindowCopper));
    windowMenu->m_items.push_back(new WindowMenuItem("Blitter", newWindowBlitter));
    windowMenu->m_items.push_back(new WindowMenuItem("Display", newWindowDisplay));
    windowMenu->m_items.push_back(new WindowMenuItem("Sprites", newWindowSprites));
    windowMenu->m_items.push_back(new WindowMenuItem("Sound", newWindowSound));
    windowMenu->m_items.push_back(new WindowMenuItem("Drives", newWindowDrives));
    windowMenu->m_items.push_back(new WindowMenuItem("- - - - - - - - - -", []() {}));
    windowMenu->m_items.push_back(new WindowMenuItem("Toggle Frame Lock", toggleFrameLock));
    windowMenu->m_items.push_back(new WindowMenuItem("Save Window Layout", []() { WindowManager::Instance().SaveWindowLayout(); Settings::Instance().Save(); }));
    wm.AddWindowMenu(windowMenu);

    auto buildMenu = new WindowMenu;
    buildMenu->m_name = "Build";

    auto buildCB = []()
        {
            auto& sfm = SourceFileManager::Instance();
            auto file = sfm.GetActiveSourceFile();
            if (file)
            {
                sfm.Compile(file, false);
            }
        };

    buildMenu->m_items.push_back(new WindowMenuItem("Build", buildCB));
    buildMenu->m_items.push_back(new WindowMenuItem("Build and Run", []()
        {
            auto& sfm = SourceFileManager::Instance();
            if (auto file = sfm.GetActiveSourceFile())
                sfm.Compile(file, true);
        }));
    wm.AddWindowMenu(buildMenu);
    wm.LayoutMenu();
}

ThemeProperties* Application::FindTheme(const char* name)
{
    for (auto theme : m_themes)
    {
        if (theme->m_name == name)
            return theme;
    }
    return nullptr;
}

std::pair<std::string, std::string> SplitNameItem(std::string_view text)
{
    const size_t separator = text.find('_');

    if (separator == std::string_view::npos)
        return { std::string(text), {} };

    return {
        std::string(text.substr(0, separator)),
        std::string(text.substr(separator + 1))
    };
}

void Application::LoadThemesFromSettings()
{
    auto& settings = Settings::Instance();
    std::vector<std::string> themeItems = settings.GetItemsStartWith(SETTING_THEME_PREFIX);
    for (auto themeItem : themeItems)
    {
        std::string itemStr = themeItem.substr(6);
        auto split = SplitNameItem(itemStr);

        auto theme = FindTheme(split.first.c_str());
        if (!theme)
        {
            theme = new ThemeProperties;
            theme->m_name = split.first;
            m_themes.push_back(theme);
        }

        for (int i = 0; i < NumThemeColor; i++)
        {
            if (split.second.c_str() == s_themecolor_name[i])
            {
                theme->m_colors[i] = settings.GetColor(themeItem.c_str());
                break;
            }
        }
    }
}
void Application::SaveThemesToSettings()
{
    auto& settings = Settings::Instance();
    for (auto theme : m_themes)
    {
        if (theme->m_system)
            continue;

        for (int i = 0; i < NumThemeColor; i++)
        {
            std::string colorName = std::format("theme_{}_{}", theme->m_name, s_themecolor_name[i]);
            settings.SetColor(colorName.c_str(), theme->m_colors[i]);
        }
    }
}

static Uint32 SDLCALL TimerCallback(void* userdata, SDL_TimerID timerID, Uint32 interval)
{
    SDL_Event event{};
    event.type = CustomEvent_Timer;
    event.user.code = 123;
    event.user.data1 = userdata;

    SDL_PushEvent(&event);

    // Return the next interval.
    // Return 0 to make this a one-shot timer.
    return interval;
}

void Application::AddCustomEvents()
{
    u32 eventRange = SDL_RegisterEvents(1);
    if (eventRange == 0)
    {
        Log("SDL_RegisterEvents failed: %s\n", SDL_GetError());
        return;
    }
    CustomEvent_Timer = eventRange;

    SDL_TimerID timer = SDL_AddTimer(WINDOW_TICK_MS, TimerCallback, nullptr);
    if (timer == 0)
    {
        Log("SDL_AddTimer failed: %s\n", SDL_GetError());
    }
}

void Application::CreateSettings()
{
    Settings::Startup();

    auto &settings = Settings::Instance();
    settings.SetString(SETTING_RENDERER, "direct3d11");
    settings.SetString(SETTING_ACTIVE_THEME, "light" );

    // default themes
    // these can be overriden by settings.txt
    {
        auto& theme = *(new ThemeProperties);
        theme.m_system = true;
        theme.m_name = "Dark";
        theme.m_colors[(int)ThemeColor::TitleBar] = SDL_Color(64, 32, 16, 255);
        theme.m_colors[(int)ThemeColor::MenuText] = SDL_Color(255, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::MenuItemText] = SDL_Color(255, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::MenuItemBackground] = SDL_Color(255, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::MenuItemBackgroundSelected] = SDL_Color(255, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::WindowBackground] = SDL_Color(16, 16, 16, 255);
        theme.m_colors[(int)ThemeColor::WindowClientEmpty] = SDL_Color(32, 32, 32, 255);
        theme.m_colors[(int)ThemeColor::LayoutSplit] = SDL_Color(255, 255, 0, 255);
        theme.m_colors[(int)ThemeColor::TabBackground] = SDL_Color(48, 48, 48, 255);
        theme.m_colors[(int)ThemeColor::TabText] = SDL_Color(200, 200, 200, 255);
        theme.m_colors[(int)ThemeColor::TabTextModified] = SDL_Color(255, 0, 0, 255);
        theme.m_colors[(int)ThemeColor::TabTextSelected] = SDL_Color(255, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::TabHighlight] = SDL_Color(255, 128, 255, 255);
        theme.m_colors[(int)ThemeColor::SourceBackground] = SDL_Color(16, 16, 16, 255);
        theme.m_colors[(int)ThemeColor::SourceBackgroundSelected] = SDL_Color(24, 24, 24, 255);
        theme.m_colors[(int)ThemeColor::ScrollBarBackground] = SDL_Color(32, 0, 32, 255);
        theme.m_colors[(int)ThemeColor::ScrollBar] = SDL_Color(64, 16, 64, 255);
        theme.m_colors[(int)ThemeColor::ScrollBarSelected] = SDL_Color(128, 128, 128, 255);
        theme.m_colors[(int)ThemeColor::Cursor] = SDL_Color(255, 255, 128, 255);
        theme.m_colors[(int)ThemeColor::TextHighlight] = SDL_Color(128, 128, 128, 255);
        theme.m_colors[(int)ThemeColor::HighlightLine] = SDL_Color(32, 32, 32, 255);
        theme.m_colors[(int)ThemeColor::HighlightArea] = SDL_Color(255, 255, 0, 32);
        theme.m_colors[(int)ThemeColor::WindowEdgeLight] = SDL_Color(64, 64, 64, 255);
        theme.m_colors[(int)ThemeColor::WindowEdgeDark] = SDL_Color(0, 0, 0, 255);
        theme.m_colors[(int)ThemeColor::WindowEdgeLightSelected] = SDL_Color(96, 96, 96, 255);
        theme.m_colors[(int)ThemeColor::WindowEdgeDarkSelected] = SDL_Color(0, 0, 0, 255);

        theme.m_colors[(int)ThemeColor::SearchTitleBack] = SDL_Color(32, 32, 32, 255);
        theme.m_colors[(int)ThemeColor::SearchTextBack] = SDL_Color(0, 0, 0, 255);
        theme.m_colors[(int)ThemeColor::SearchTextBackSelected] = SDL_Color(16, 16, 16, 255);
        theme.m_colors[(int)ThemeColor::SearchTitle] = SDL_Color(200, 190, 60, 255);
        theme.m_colors[(int)ThemeColor::SearchText] = SDL_Color(128, 128, 128, 255);

        theme.m_colors[(int)ThemeColor::TextGeneral] = SDL_Color(200, 200, 200, 255);
        theme.m_colors[(int)ThemeColor::TextOperator] = SDL_Color(240, 220, 100, 255);
        theme.m_colors[(int)ThemeColor::TextString] = SDL_Color(128, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::TextLabel] = SDL_Color(64, 64, 255, 255);
        theme.m_colors[(int)ThemeColor::TextComment] = SDL_Color(128, 255, 128, 255);
        m_themes.push_back(&theme);
    }

    {
        auto& theme = *(new ThemeProperties);
        theme.m_system = true;
        theme.m_name = "Workbench Blue";
        theme.m_colors[(int)ThemeColor::TitleBar] = SDL_Color(64, 32, 16, 255);
        theme.m_colors[(int)ThemeColor::MenuText] = SDL_Color(255, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::MenuItemText] = SDL_Color(255, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::MenuItemBackground] = SDL_Color(255, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::MenuItemBackgroundSelected] = SDL_Color(255, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::WindowBackground] = SDL_Color(0, 0, 32, 255);
        theme.m_colors[(int)ThemeColor::WindowClientEmpty] = SDL_Color(8, 16, 48, 255);
        theme.m_colors[(int)ThemeColor::LayoutSplit] = SDL_Color(255, 255, 0, 255);
        theme.m_colors[(int)ThemeColor::TabBackground] = SDL_Color(48, 48, 48, 255);
        theme.m_colors[(int)ThemeColor::TabText] = SDL_Color(200, 200, 200, 255);
        theme.m_colors[(int)ThemeColor::TabTextModified] = SDL_Color(255, 0, 0, 255);
        theme.m_colors[(int)ThemeColor::TabTextSelected] = SDL_Color(255, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::TabHighlight] = SDL_Color(255, 128, 255, 255);
        theme.m_colors[(int)ThemeColor::SourceBackground] = SDL_Color(0, 0, 64, 255);
        theme.m_colors[(int)ThemeColor::SourceBackgroundSelected] = SDL_Color(0, 0, 78, 255);
        theme.m_colors[(int)ThemeColor::ScrollBarBackground] = SDL_Color(0, 32, 132, 255);
        theme.m_colors[(int)ThemeColor::ScrollBar] = SDL_Color(0, 100, 255, 255);
        theme.m_colors[(int)ThemeColor::ScrollBarSelected] = SDL_Color(0, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::Cursor] = SDL_Color(255, 255, 128, 255);
        theme.m_colors[(int)ThemeColor::TextHighlight] = SDL_Color(128, 128, 128, 128);
        theme.m_colors[(int)ThemeColor::HighlightLine] = SDL_Color(0, 16, 96, 255);
        theme.m_colors[(int)ThemeColor::HighlightArea] = SDL_Color(255, 255, 0, 64);
        theme.m_colors[(int)ThemeColor::WindowEdgeLight] = SDL_Color(128, 196, 196, 64);
        theme.m_colors[(int)ThemeColor::WindowEdgeDark] = SDL_Color(0, 0, 0, 255);
        theme.m_colors[(int)ThemeColor::WindowEdgeLightSelected] = SDL_Color(128, 220, 220, 64);
        theme.m_colors[(int)ThemeColor::WindowEdgeDarkSelected] = SDL_Color(0, 0, 0, 255);

        theme.m_colors[(int)ThemeColor::SearchTitleBack] = SDL_Color(16, 32, 64, 255);
        theme.m_colors[(int)ThemeColor::SearchTextBack] = SDL_Color(8, 16, 32, 255);
        theme.m_colors[(int)ThemeColor::SearchTextBackSelected] = SDL_Color(10, 20, 40, 255);
        theme.m_colors[(int)ThemeColor::SearchTitle] = SDL_Color(240, 220, 60, 255);
        theme.m_colors[(int)ThemeColor::SearchText] = SDL_Color(128, 140, 128, 255);

        theme.m_colors[(int)ThemeColor::TextGeneral] = SDL_Color(0, 200, 255, 255);
        theme.m_colors[(int)ThemeColor::TextOperator] = SDL_Color(255, 128, 64, 255);
        theme.m_colors[(int)ThemeColor::TextString] = SDL_Color(200, 170, 128, 255);
        theme.m_colors[(int)ThemeColor::TextLabel] = SDL_Color(255, 240, 64, 255);
        theme.m_colors[(int)ThemeColor::TextComment] = SDL_Color(128, 255, 128, 255);
        m_themes.push_back(&theme);
    }

    {
        auto& theme = *(new ThemeProperties);
        theme.m_system = true;
        theme.m_name = "Light";
        theme.m_colors[(int)ThemeColor::TitleBar] = SDL_Color(64, 32, 16, 255);
        theme.m_colors[(int)ThemeColor::MenuText] = SDL_Color(255, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::MenuItemText] = SDL_Color(255, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::MenuItemBackground] = SDL_Color(255, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::MenuItemBackgroundSelected] = SDL_Color(255, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::WindowBackground] = SDL_Color(64, 64, 64, 255);
        theme.m_colors[(int)ThemeColor::WindowClientEmpty] = SDL_Color(32, 32, 32, 255);
        theme.m_colors[(int)ThemeColor::LayoutSplit] = SDL_Color(255, 255, 0, 255);
        theme.m_colors[(int)ThemeColor::TabBackground] = SDL_Color(100, 100, 100, 255);
        theme.m_colors[(int)ThemeColor::TabText] = SDL_Color(200, 200, 200, 255);
        theme.m_colors[(int)ThemeColor::TabTextSelected] = SDL_Color(255, 255, 255, 255);
        theme.m_colors[(int)ThemeColor::TabTextModified] = SDL_Color(255, 0, 0, 255);
        theme.m_colors[(int)ThemeColor::TabHighlight] = SDL_Color(255, 128, 255, 255);
        theme.m_colors[(int)ThemeColor::SourceBackground] = SDL_Color(180, 170, 160, 255);
        theme.m_colors[(int)ThemeColor::SourceBackgroundSelected] = SDL_Color(200, 180, 150, 255);
        theme.m_colors[(int)ThemeColor::ScrollBarBackground] = SDL_Color(0, 0, 0, 255);
        theme.m_colors[(int)ThemeColor::ScrollBar] = SDL_Color(128, 128, 0, 255);
        theme.m_colors[(int)ThemeColor::ScrollBarSelected] = SDL_Color(255, 255, 0, 255);
        theme.m_colors[(int)ThemeColor::Cursor] = SDL_Color(64, 64, 0, 255);
        theme.m_colors[(int)ThemeColor::TextHighlight] = SDL_Color(128, 128, 128, 255);
        theme.m_colors[(int)ThemeColor::HighlightLine] = SDL_Color(170, 160, 150, 255);
        theme.m_colors[(int)ThemeColor::HighlightArea] = SDL_Color(255, 255, 0, 64);
        theme.m_colors[(int)ThemeColor::WindowEdgeLight] = SDL_Color(164, 164, 164, 64);
        theme.m_colors[(int)ThemeColor::WindowEdgeDark] = SDL_Color(0, 0, 0, 255);
        theme.m_colors[(int)ThemeColor::WindowEdgeLightSelected] = SDL_Color(196, 196, 196, 64);
        theme.m_colors[(int)ThemeColor::WindowEdgeDarkSelected] = SDL_Color(64, 64, 64, 255);

        theme.m_colors[(int)ThemeColor::SearchTitleBack] = SDL_Color(16, 32, 64, 255);
        theme.m_colors[(int)ThemeColor::SearchTextBack] = SDL_Color(8, 16, 32, 255);
        theme.m_colors[(int)ThemeColor::SearchTextBackSelected] = SDL_Color(10, 20, 40, 255);
        theme.m_colors[(int)ThemeColor::SearchTitle] = SDL_Color(240, 220, 60, 255);
        theme.m_colors[(int)ThemeColor::SearchText] = SDL_Color(128, 200, 128, 255);

        theme.m_colors[(int)ThemeColor::TextGeneral] = SDL_Color(0, 0, 0, 255);
        theme.m_colors[(int)ThemeColor::TextOperator] = SDL_Color(0, 0, 255, 255);
        theme.m_colors[(int)ThemeColor::TextString] = SDL_Color(64, 48, 16, 255);
        theme.m_colors[(int)ThemeColor::TextLabel] = SDL_Color(64, 64, 255, 255);
        theme.m_colors[(int)ThemeColor::TextComment] = SDL_Color(0, 96, 0, 255);
        m_themes.push_back(&theme);

        m_activeTheme = &theme;
    }

    // load settings from existing settings file
    Settings::Instance().Load();

    // pull any changed themes
    LoadThemesFromSettings();
}

int Application::Run()
{
    Log("START\n");

    LogManager::Startup();

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD))
    {
        Log("SDL could not initialize! SDL Error: %s\n", SDL_GetError());
        exit(0);
    }
    // dump renderers
    for (int i = 0; i < SDL_GetNumRenderDrivers(); i++)
    {
        auto name = SDL_GetRenderDriver(i);
        Log("RENDERER: %s\n", name);
    }

    CreateShellProcess();

    // create 
    CreateSettings();
    UaeBridge::Startup();
    FontRenderer::Startup();
    IconRenderer::Startup();
    WindowManager::Startup();
    SourceFileManager::Startup();
    AmigaBuild::Startup();
    SourceFileManager::Instance().RestoreFilesFromSettings();

    auto& wm = WindowManager::Instance();

    // Create some test windows
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");

    auto win = new WindowTree(Recti{ 300,100,640,512 });
    win->m_layout.m_locked = true;
    wm.AddWindowTree(win);
    wm.SetActiveTree(win);

    CreateMenus();
    AddCustomEvents();

    auto themeName = Settings::Instance().GetString(SETTING_ACTIVE_THEME);
    SelectTheme(themeName.c_str());

    bool showLines = Settings::Instance().GetBool(SETTING_SHOW_LINES);
    bool showBytes = Settings::Instance().GetBool(SETTING_SHOW_BYTES);
    ShowLines(showLines);
    ShowBytes(showBytes);

    wm.LoadWindowLayout();

    StartEmulator();

    SDL_Event e;
    while (!m_quit)
    {
        while (!m_quit && SDL_PollEvent(&e))
        {
            if (e.type == CustomEvent_Timer)
            {
                WindowManager::Instance().Tick();
                ProcessShellOutput();
                wm.SendDeferredMessages();
            }
            else if (!UaeBridge::Instance().HandleControllerEvent(&e) && !UaeBridge::Instance().HandleMouseEvent(&e))
                wm.HandleEvent(&e);
        }
        UaeBridge::Instance().ExecuteUICmds();

        wm.Paint();

        SourceFileManager::Instance().LoadRequestedFiles(true);
        SourceFileManager::Instance().UpdateDisassemblies();
    }

    UaeBridge::Instance().Quit();
    DestroyShellProcess();
    SourceFileManager::Instance().SaveFilesToSettings();
    WindowManager::Instance().SaveWindowLayout();
    Settings::Instance().Save();

    AmigaBuild::Shutdown();
    SourceFileManager::Shutdown();
    WindowManager::Shutdown();
    IconRenderer::Shutdown();
    FontRenderer::Shutdown();

    return 1;
}

void Application::SelectTheme(const char *themeName)
{
    auto theme = FindTheme(themeName);
    if (!theme)
    {
        theme = m_themes[1];
    }
    if (theme)
    {
        m_activeTheme = theme;
        m_themeMenu->m_name = std::format("Theme : {}", themeName);
        Settings::Instance().SetString(SETTING_ACTIVE_THEME, m_activeTheme->m_name);
        Settings::Instance().Save();
        WindowManager::Instance().LayoutMenu();
    }
}

const char* UaeModelName(UaeModel model)
{
    switch (model)
    {
        case UaeModel::A500: return "A500";
        case UaeModel::A500Plus: return "A500+";
        case UaeModel::A600: return "A600";
        case UaeModel::A1200: return "A1200";
        case UaeModel::A4000: return "A4000";
        default: return "?";
    }
}

// WinUAE quickstart model names (cfgfile.cpp qsmodes)
static const char* QuickstartName(UaeModel model)
{
    switch (model)
    {
        case UaeModel::A500Plus: return "A500+";
        case UaeModel::A600: return "A600";
        case UaeModel::A1200: return "A1200";
        case UaeModel::A4000: return "A4000";
        default: return "A500";
    }
}

static std::string KickstartOption(const std::string& path)
{
    return std::format("kickstart_rom_file={}", path.empty() ? std::string(":AROS") : path);
}

void Application::StartEmulator()
{
    auto& settings = Settings::Instance();
    int model = settings.GetInt(SETTING_UAE_MODEL);
    if (model > 0 && model <= (int)UaeModel::Count)
        m_uae_model = (UaeModel)(model - 1);
    m_uae_kickstart = settings.GetString(SETTING_UAE_KICKSTART);
    m_uae_df[0] = settings.GetString(SETTING_UAE_DF0);
    m_uae_df[1] = settings.GetString(SETTING_UAE_DF1);
    m_uae_df[2] = settings.GetString(SETTING_UAE_DF2);
    static const char* s_dhSettings[c_uaeHardDrives] = { SETTING_UAE_DH0, SETTING_UAE_DH1 };
    for (int unit = 0; unit < c_uaeHardDrives; unit++)
    {
        // "hdf <path>" or "dir <path>"
        std::string value = settings.GetString(s_dhSettings[unit]);
        if (value.size() > 4 && value[3] == ' ')
        {
            m_uae_dh[unit].m_folder = value.compare(0, 3, "dir") == 0;
            m_uae_dh[unit].m_path = value.substr(4);
        }
    }
    int vol = settings.GetInt(SETTING_UAE_VOLUME);
    m_uae_vol = vol > 0 ? vol - 1 : 100;
    m_uae_pal = settings.GetInt(SETTING_UAE_IS_PAL) != 2;
    int fastRam = settings.GetInt(SETTING_UAE_FAST_RAM);
    m_uae_fastRam = fastRam > 0 ? std::clamp(fastRam - 1, 0, 8) : 0;
    int slowRam = settings.GetInt(SETTING_UAE_SLOW_RAM);
    m_uae_slowRam = slowRam > 0 ? std::clamp(slowRam - 1, 0, 6) : -1;

    // the core starts from WinUAE's defaults plus these options (the same lines a .uae config file holds)
    std::vector<std::string> args;
    auto option = [&args](const std::string& line)
        {
            args.push_back("-s");
            args.push_back(line);
        };
    option(std::format("quickstart={},0", QuickstartName(m_uae_model)));     // first: it resets the other options
    option(KickstartOption(m_uae_kickstart));
    option(std::format("ntsc={}", m_uae_pal ? "false" : "true"));
    option(std::format("fastmem_size={}", m_uae_fastRam));
    if (!SlowRamOption().empty())
        option(SlowRamOption());
    for (auto& line : FloppyOptions())
        option(line);
    option("use_gui=no");

    std::string cmdline;
    for (auto& a : args)
        cmdline += a + " ";
    Log(LogGroup::System, "Starting WinUAE core: {}\n", cmdline);

    // hard drives before the core starts, so the first boot has them (no hard reset in the middle of Kickstart)
    UaeBridge::Instance().SetHardDrives(std::vector<UaeHardDrive>(m_uae_dh, m_uae_dh + c_uaeHardDrives));
    UaeBridge::Instance().Start(args);
    UaeBridge::Instance().SetVolume(m_uae_vol);
    UpdateAmigaMenus();
}

void Application::UpdateAmigaMenus()
{
    m_uaeModelMenu->m_name = std::format("Model : {}", UaeModelName(m_uae_model));
    m_uaeKickstartMenu->m_name = std::format("Kickstart : {}", m_uae_kickstart.empty() ? std::string("AROS (built-in)") : std::filesystem::path(m_uae_kickstart).filename().string());
    for (int drive = 0; drive < c_uaeDrives; drive++)
        m_uaeDfMenu[drive]->m_name = std::format("DF{} : {}", drive, m_uae_df[drive].empty() ? std::string("empty") : std::filesystem::path(m_uae_df[drive]).filename().string());
    for (int unit = 0; unit < c_uaeHardDrives; unit++)
    {
        auto& d = m_uae_dh[unit];
        std::string name = d.m_path.empty() ? std::string("none") : std::filesystem::path(d.m_path).lexically_normal().filename().string();
        if (d.m_folder && !d.m_path.empty())
            name += " (folder)";
        m_uaeDhMenu[unit]->m_name = std::format("DH{} : {}", unit, name);
    }
    m_uaeVolumeMenu->m_name = std::format("Volume : {}%", m_uae_vol);
    m_uaeVideoStandardMenu->m_name = std::format("Video Standard : {}", m_uae_pal ? "PAL" : "NTSC");
    {
        int units = m_uae_slowRam >= 0 ? m_uae_slowRam : m_uae_model == UaeModel::A500 ? 2 : 0;
        std::string size = units == 0 ? std::string("none") : units % 4 == 0 ? std::format("{} MB", units / 4) : units == 2 ? std::string("512 KB") : std::format("{} KB", units * 256);
        m_uaeSlowRamMenu->m_name = std::format("Slow RAM : {}{}", size, m_uae_slowRam < 0 ? " (model)" : "");
    }
    m_uaeFastRamMenu->m_name = m_uae_fastRam ? std::format("Fast RAM : {} MB", m_uae_fastRam) : std::string("Fast RAM : none");
    WindowManager::Instance().LayoutMenu();
}

void Application::Uae_SetVolume(int vol)
{
    m_uae_vol = vol;
    UaeBridge::Instance().SetVolume(vol);
    Settings::Instance().SetInt(SETTING_UAE_VOLUME, vol + 1);
    Settings::Instance().Save();
    UpdateAmigaMenus();
}

void Application::Uae_SetModel(UaeModel model, bool reset)
{
    m_uae_model = model;
    auto& bridge = UaeBridge::Instance();
    bridge.SetOption(std::format("quickstart={},0", QuickstartName(model)));
    // quickstart picks its own ROM (none here, MadUAE doesn't scan ROMs): put the chosen one back
    bridge.SetOption(KickstartOption(m_uae_kickstart));
    bridge.SetOption(std::format("ntsc={}", m_uae_pal ? "false" : "true"));
    bridge.SetOption(std::format("fastmem_size={}", m_uae_fastRam));
    if (!SlowRamOption().empty())
        bridge.SetOption(SlowRamOption());
    for (auto& line : FloppyOptions())
        bridge.SetOption(line);
    // quickstart clears the hard drive list too
    bridge.SetHardDrives(std::vector<UaeHardDrive>(m_uae_dh, m_uae_dh + c_uaeHardDrives));
    if (reset)
        bridge.Reset(true);
    Settings::Instance().SetInt(SETTING_UAE_MODEL, (int)model + 1);
    Settings::Instance().Save();
    UpdateAmigaMenus();
}

void Application::Uae_SetKickstart(const std::string& path, bool reset)
{
    m_uae_kickstart = path;
    UaeBridge::Instance().SetOption(KickstartOption(path));
    if (reset)
        UaeBridge::Instance().Reset(true);
    Settings::Instance().SetString(SETTING_UAE_KICKSTART, path);
    Settings::Instance().Save();
    UpdateAmigaMenus();
}

// The models' quickstart configurations only fit DF0 (plus DF1 on some). DF1 / DF2 are turned on as 3.5" DD drives
// when they hold a disk, and DF2 needs DF1 before it.
std::vector<std::string> Application::FloppyOptions()
{
    std::vector<std::string> lines;
    for (int drive = 1; drive < c_uaeDrives; drive++)
    {
        bool needed = false;
        for (int d = drive; d < c_uaeDrives; d++)
            needed |= !m_uae_df[d].empty();
        if (needed)
            lines.push_back(std::format("floppy{}type=0", drive));
    }
    for (int drive = 0; drive < c_uaeDrives; drive++)
    {
        if (!m_uae_df[drive].empty())
            lines.push_back(std::format("floppy{}={}", drive, m_uae_df[drive]));
    }
    return lines;
}

void Application::Uae_InsertDisk(int drive, const std::string& path)
{
    static const char* s_dfSettings[c_uaeDrives] = { SETTING_UAE_DF0, SETTING_UAE_DF1, SETTING_UAE_DF2 };
    if (drive < 0 || drive >= c_uaeDrives)
        return;

    auto& bridge = UaeBridge::Instance();
    if (!path.empty())
    {
        // make sure the drive (and the ones before it) exist. A drive that wasn't there at boot needs a reset
        // before AmigaOS sees it.
        for (int d = 1; d <= drive; d++)
            bridge.SetOption(std::format("floppy{}type=0", d));
    }
    bridge.InsertDisk(drive, path);

    m_uae_df[drive] = path;
    Settings::Instance().SetString(s_dfSettings[drive], path);
    Settings::Instance().Save();
    UpdateAmigaMenus();
}

void Application::Uae_SetHardDrive(int unit, bool folder, const std::string& path)
{
    static const char* s_dhSettings[c_uaeHardDrives] = { SETTING_UAE_DH0, SETTING_UAE_DH1 };
    if (unit < 0 || unit >= c_uaeHardDrives)
        return;
    m_uae_dh[unit].m_folder = folder;
    m_uae_dh[unit].m_path = path;
    Settings::Instance().SetString(s_dhSettings[unit], path.empty() ? std::string() : std::string(folder ? "dir " : "hdf ") + path);
    Settings::Instance().Save();
    UpdateAmigaMenus();

    // AmigaOS only finds drives at boot
    auto& bridge = UaeBridge::Instance();
    bridge.SetHardDrives(std::vector<UaeHardDrive>(m_uae_dh, m_uae_dh + c_uaeHardDrives));
    bridge.Reset(true);
    Log(LogGroup::System, "DH{}: {}{}\n", unit, path.empty() ? std::string("removed") : path, folder ? " (folder)" : "");
}

std::string Application::SlowRamOption() const
{
    return m_uae_slowRam >= 0 ? std::format("bogomem_size={}", m_uae_slowRam) : std::string();
}

void Application::Uae_SetSlowRam(int units)
{
    m_uae_slowRam = units < 0 ? -1 : std::clamp(units, 0, 6);
    Settings::Instance().SetInt(SETTING_UAE_SLOW_RAM, m_uae_slowRam + 1);
    Settings::Instance().Save();
    UpdateAmigaMenus();
    // memory only changes at a hard reset; the model's own amount comes back from its quickstart configuration
    auto& bridge = UaeBridge::Instance();
    if (m_uae_slowRam < 0)
        Uae_SetModel(m_uae_model, true);
    else
    {
        bridge.SetOption(SlowRamOption());
        bridge.Reset(true);
    }
}

void Application::Uae_SetFastRam(int mb)
{
    m_uae_fastRam = std::clamp(mb, 0, 8);
    Settings::Instance().SetInt(SETTING_UAE_FAST_RAM, m_uae_fastRam + 1);
    Settings::Instance().Save();
    UpdateAmigaMenus();
    // memory only changes at a hard reset
    auto& bridge = UaeBridge::Instance();
    bridge.SetOption(std::format("fastmem_size={}", m_uae_fastRam));
    bridge.Reset(true);
}

void Application::Uae_SetPAL(bool enable)
{
    m_uae_pal = enable;
    UaeBridge::Instance().SetOption(std::format("ntsc={}", enable ? "false" : "true"));
    Settings::Instance().SetInt(SETTING_UAE_IS_PAL, enable ? 1 : 2);
    Settings::Instance().Save();
    UpdateAmigaMenus();
}

void Application::ShowLines(bool enable)
{
    std::string result = enable ? "Show" : "Hide";
    m_showLinesMenu->m_name = std::format("Line Numbers : {}", result);
    Settings::Instance().SetBool(SETTING_SHOW_LINES, enable);
    Settings::Instance().Save();
    WindowManager::Instance().LayoutMenu();
}

void Application::ShowBytes(bool enable)
{
    std::string result = enable ? "Show" : "Hide";
    m_showBytesMenu->m_name = std::format("Code Bytes : {}", result);
    Settings::Instance().SetBool(SETTING_SHOW_BYTES, enable);
    Settings::Instance().Save();
    WindowManager::Instance().LayoutMenu();
}

void Application::DestroyShellProcess()
{
    SDL_DestroyProcess(m_shellProcess);
}

void Application::CreateShellProcess()
{
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props, SDL_PROP_PROCESS_CREATE_CMDLINE_STRING, "cmd.exe");
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    m_shellProcess = SDL_CreateProcessWithProperties(props);
    m_shellInput = SDL_GetProcessInput(m_shellProcess);
    m_shellOutput = SDL_GetProcessOutput(m_shellProcess);
}

bool Application::SendShellCommand(const std::string& command)
{
    if (!m_shellInput)
        return false;

    std::string line = command;
    line += '\n';

    const size_t written =
        SDL_WriteIO(m_shellInput, line.data(), line.size());

    return written == line.size();
}

void Application::AddShellWatcher(OutputWatcherFunc watchFunc)
{
    m_watcherLock.lock();
    m_watchers.push_back(watchFunc);
    m_watcherLock.unlock();
}

void Application::AddShellWatcherOnce(OutputWatcherFunc watchFunc)
{
    m_watcherLock.lock();
    m_watchersOnce.push_back(watchFunc);
    m_watcherLock.unlock();
}

void Application::ProcessShellOutput()
{
    if (!m_shellOutput)
        return;

    char buffer[1024];
    size_t bytesRead = SDL_ReadIO(m_shellOutput, buffer, sizeof(buffer));
    for (int i = 0; i < bytesRead; i++)
    {
        if (buffer[i] == '\n')
        {
            Log(LogGroup::Build, m_shellOutputLine);

            m_watcherLock.lock();
            std::string line = m_shellOutputLine;
            for (auto& watch : m_watchers)
            {
                watch(line);
            }
            std::erase_if(m_watchersOnce, [line](auto watcher)->bool {return watcher(line); });
            m_watcherLock.unlock();
 
            m_shellOutputLine.clear();
        }
        else if (buffer[i] != '\t' && buffer[i] != '\r')
        {
            m_shellOutputLine.push_back(buffer[i]);
        }
    }
}

bool StrEqualNoCase(const std::string& a, const std::string& b)
{
    return std::ranges::equal(a, b,
        [](unsigned char lhs, unsigned char rhs)
        {
            return std::tolower(lhs) == std::tolower(rhs);
        });
}


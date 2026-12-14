//==================================================================================================================================
// MadUAE host layer: start-up, paths, logging, configuration hooks, and the maduae_* API used by the MadUAE app (maduae.h).
//==================================================================================================================================
#include "sysconfig.h"
#include "sysdeps.h"

#include <windows.h>
#include <shlobj.h>

#include "options.h"
#include "uae.h"
#include "memory.h"
#include "newcpu.h"
#include "custom.h"
#include "disk.h"
#include "inputdevice.h"
#include "debug.h"
#include "disasm.h"
#include "gui.h"
#include "xwin.h"
#include "savestate.h"
#include "sounddep/sound.h"
#include "filesys.h"
#include "zfile.h"
#include "identify.h"
#include "events.h"
#include "drawing.h"
#include "maduae.h"

#include <mutex>
#include <string>
#include <vector>

//==================================================================================================================================
// paths: everything lives in "uae" next to the exe
//==================================================================================================================================
TCHAR start_path_data[MAX_DPATH];
TCHAR* conlogfile = NULL;
int saveimageoriginalpath = 0;

static void BasePath(TCHAR* out, int size, const TCHAR* sub)
{
    if (!start_path_data[0])
    {
        GetModuleFileName(NULL, start_path_data, MAX_DPATH);
        TCHAR* p = _tcsrchr(start_path_data, '\\');
        if (p)
            p[1] = 0;
        _tcscat(start_path_data, _T("uae\\"));
        CreateDirectory(start_path_data, NULL);
    }
    _tcsncpy(out, start_path_data, size - 1);
    out[size - 1] = 0;
    if (sub && sub[0])
    {
        _tcsncat(out, sub, size - _tcslen(out) - 1);
        CreateDirectory(out, NULL);
    }
}

void fetch_configurationpath(TCHAR* out, int size) { BasePath(out, size, _T("Configurations\\")); }
void fetch_rompath(TCHAR* out, int size) { BasePath(out, size, _T("Roms\\")); }
void fetch_nvrampath(TCHAR* out, int size) { BasePath(out, size, _T("Nvram\\")); }
void fetch_statefilepath(TCHAR* out, int size) { BasePath(out, size, _T("Savestates\\")); }
void fetch_inputfilepath(TCHAR* out, int size) { BasePath(out, size, _T("Savestates\\")); }
void fetch_ripperpath(TCHAR* out, int size) { BasePath(out, size, _T("Rips\\")); }
void fetch_videopath(TCHAR* out, int size) { BasePath(out, size, _T("Videos\\")); }
void fetch_saveimagepath(TCHAR* out, int size, int) { BasePath(out, size, _T("SaveImages\\")); }

bool get_plugin_path(TCHAR* out, int size, const TCHAR* path)
{
    BasePath(out, size, _T("Plugins\\"));
    if (path && path[0])
    {
        _tcsncat(out, path, size - _tcslen(out) - 1);
        _tcsncat(out, _T("\\"), size - _tcslen(out) - 1);
    }
    return true;
}

void fixtrailing(TCHAR* p)
{
    if (_tcslen(p) == 0)
        return;
    if (p[_tcslen(p) - 1] == '/' || p[_tcslen(p) - 1] == '\\')
        return;
    _tcscat(p, _T("\\"));
}

void getpathpart(TCHAR* outpath, int size, const TCHAR* inpath)
{
    _tcsncpy(outpath, inpath, size - 1);
    outpath[size - 1] = 0;
    TCHAR* p = _tcsrchr(outpath, '\\');
    TCHAR* p2 = _tcsrchr(outpath, '/');
    if (p2 > p)
        p = p2;
    if (p)
        p[0] = 0;
    fixtrailing(outpath);
}

void getfilepart(TCHAR* out, int size, const TCHAR* path)
{
    out[0] = 0;
    const TCHAR* p = _tcsrchr(path, '\\');
    const TCHAR* p2 = _tcsrchr(path, '/');
    if (p2 > p)
        p = p2;
    _tcsncpy(out, p ? p + 1 : path, size - 1);
    out[size - 1] = 0;
}

bool samepath(const TCHAR* p1, const TCHAR* p2)
{
    if (!_tcsicmp(p1, p2))
        return true;
    TCHAR a[MAX_DPATH], b[MAX_DPATH];
    _tcscpy(a, p1);
    _tcscpy(b, p2);
    fixtrailing(a);
    fixtrailing(b);
    return !_tcsicmp(a, b);
}

void fullpath(TCHAR* path, int size, bool)
{
    if (!path[0] || (path[0] == '\\' && path[1] == '\\') || path[0] == ':')
        return;
    TCHAR tmp[MAX_DPATH];
    if (GetFullPathName(path, MAX_DPATH, tmp, NULL))
    {
        _tcsncpy(path, tmp, size - 1);
        path[size - 1] = 0;
    }
}

void fullpath(TCHAR* path, int size)
{
    fullpath(path, size, true);
}

TCHAR* target_expand_environment(const TCHAR* path, TCHAR* out, int maxlen)
{
    if (!path)
        return NULL;
    if (out == NULL)
    {
        int len = ExpandEnvironmentStrings(path, NULL, 0);
        if (len <= 0)
            return my_strdup(path);
        TCHAR* s = xmalloc(TCHAR, len + 1);
        ExpandEnvironmentStrings(path, s, len);
        return s;
    }
    if (!ExpandEnvironmentStrings(path, out, maxlen))
        _tcscpy(out, path);
    return out;
}

//==================================================================================================================================
// logging and the debugger console (WinUAE's console debugger isn't used: MadUAE has its own debugger)
//==================================================================================================================================
int console_logging = 0;
int consoleopen = 0;

static void LogText(const TCHAR* text)
{
    char* s = ua(text);
    maduae_host_log(s);
    xfree(s);
}

static void LogFormatted(const TCHAR* format, va_list ap)
{
    TCHAR buffer[4096];
    _vsntprintf(buffer, sizeof buffer / sizeof(TCHAR) - 1, format, ap);
    buffer[sizeof buffer / sizeof(TCHAR) - 1] = 0;
    LogText(buffer);
}

void write_log(const TCHAR* format, ...)
{
    va_list ap;
    va_start(ap, format);
    LogFormatted(format, ap);
    va_end(ap);
}

void write_log(const char* format, ...)
{
    char buffer[4096];
    va_list ap;
    va_start(ap, format);
    vsnprintf(buffer, sizeof buffer - 1, format, ap);
    va_end(ap);
    buffer[sizeof buffer - 1] = 0;
    maduae_host_log(buffer);
}

void write_logx(const TCHAR* format, ...)
{
    va_list ap;
    va_start(ap, format);
    LogFormatted(format, ap);
    va_end(ap);
}

void write_dlog(const TCHAR* format, ...)
{
    va_list ap;
    va_start(ap, format);
    LogFormatted(format, ap);
    va_end(ap);
}

void flush_log(void) {}
void logging_init(void) {}
int read_log(void) { return -1; }

void console_out(const TCHAR* text) { LogText(text); }
void console_out_f(const TCHAR* format, ...)
{
    va_list ap;
    va_start(ap, format);
    LogFormatted(format, ap);
    va_end(ap);
}
void console_flush(void) {}
int console_get(TCHAR* out, int) { out[0] = 0; return -1; }
bool console_isch(void) { return false; }
TCHAR console_getch(void) { return 0; }
void open_console(void) {}
void close_console(void) {}
void reopen_console(void) {}
void activate_console(void) {}
void deactivate_console(void) {}
bool is_console_open(void) { return false; }
bool is_interactive_console(void) { return false; }
void set_console_input_mode(int) {}
TCHAR* setconsolemode(TCHAR* buffer, int) { return buffer; }
void debugger_change(int) {}

void f_out(void* f, const TCHAR* format, ...)
{
    TCHAR text[4096];
    va_list ap;
    va_start(ap, format);
    _vsntprintf(text, sizeof text / sizeof(TCHAR) - 1, format, ap);
    va_end(ap);
    text[sizeof text / sizeof(TCHAR) - 1] = 0;
    if (f)
        _ftprintf((FILE*)f, _T("%s"), text);
    else
        LogText(text);
}

TCHAR* buf_out(TCHAR* buffer, int* bufsize, const TCHAR* format, ...)
{
    if (buffer == NULL)
        return NULL;
    va_list ap;
    va_start(ap, format);
    int count = _vsntprintf(buffer, *bufsize - 1, format, ap);
    va_end(ap);
    if (count < 0)
        count = *bufsize - 1;
    buffer[count] = 0;
    *bufsize -= count;
    return buffer + count;
}

FILE* log_open(const TCHAR*, int, int, TCHAR*) { return NULL; }
void log_close(FILE* f) { if (f) fclose(f); }

//==================================================================================================================================
// machine dependent start-up / configuration hooks
//==================================================================================================================================
static DWORD s_emuThreadId;

int machdep_init(void)
{
    for (int i = 0; i < MAX_AMIGADISPLAYS; i++)
    {
        adisplays[i].picasso_requested_on = 0;
        adisplays[i].picasso_on = 0;
    }
    return 1;
}

void machdep_free(void) {}

bool is_mainthread(void) { return GetCurrentThreadId() == s_emuThreadId; }

int sleep_millis(int ms)
{
    Sleep(ms > 0 ? ms : 0);
    return 0;
}

LONG WIN32_ExceptionFilter(struct _EXCEPTION_POINTERS*, DWORD) { return EXCEPTION_CONTINUE_SEARCH; }
void setup_brkhandler(void) {}

void target_default_options(struct uae_prefs* p, int type)
{
    if (type == 2 || type == 0 || type == 3)
    {
        p->host_active_nocapture_pause = false;
        p->host_active_nocapture_nosound = false;
        p->host_inactive_nosound = false;
        p->host_inactive_pause = false;
        p->host_iconified_nosound = false;
        p->host_iconified_pause = false;
    }
}
static void AddBootDrives(struct uae_prefs* p);

void target_fixup_options(struct uae_prefs* p)
{
    AddBootDrives(p);

    // MadUAE draws its own window, the core never captures the mouse or goes full screen
    p->gfx_apmode[0].gfx_fullscreen = GFX_WINDOW;
    p->gfx_apmode[1].gfx_fullscreen = GFX_WINDOW;
}
void target_save_options(struct zfile*, struct uae_prefs*) {}
int target_parse_option(struct uae_prefs*, const TCHAR*, const TCHAR*, int) { return 0; }
int target_cfgfile_load(struct uae_prefs*, const TCHAR*, int, int) { return 0; }
void target_multipath_modified(struct uae_prefs*) {}
void target_addtorecent(const TCHAR*, int) {}
void target_setdefaultstatefilename(const TCHAR*) {}
void target_run(void)
{
    // the start-up options are final: drives set from now on wait for a hard reset
    extern void maduae_boot_drives_done(void);
    maduae_boot_drives_done();
}
void target_restart(void) {}
void target_quit(void) {}
void target_reset(void) {}
void target_cpu_speed(void) {}
void target_paste_to_keyboard(void) {}
void target_osk_control(int, int, int, int) {}
bool target_osd_keyboard(int) { return false; }
bool target_can_autoswitchdevice(void) { return false; }
bool target_isrelativemode(void) { return true; }
void target_inputdevice_acquire(void) {}
void target_inputdevice_unacquire(bool) {}
int target_checkcapslock(int, int*) { return 0; }
int getcapslockstate(void) { return 0; }
void setcapslockstate(int) {}
void release_keys(void) {}
int translate_message(int, TCHAR* out) { out[0] = 0; return 0; }
uae_u8* target_load_keyfile(struct uae_prefs*, const TCHAR*, int* size, TCHAR*) { *size = 0; return NULL; }
uae_u32 emulib_target_getcpurate(uae_u32, uae_u32* low) { *low = 0; return 0; }
int get_guid_target(uae_u8*) { return 0; }
int target_get_volume_name(struct uaedev_mount_info*, struct uaedev_config_info*, bool, bool, int) { return 0; }

void target_getdate(int* y, int* m, int* d)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    *y = st.wYear;
    *m = st.wMonth;
    *d = st.wDay;
}

//==================================================================================================================================
// GUI: none. Messages go to the log.
//==================================================================================================================================
int gui_init(void) { return 1; }
int gui_update(void) { return 0; }
void gui_exit(void) {}
void gui_display(int) {}
void gui_filename(int, const TCHAR*) {}
void gui_fps(int, int, bool, int, int) {}
void gui_led(int, int, int) {}
void gui_flicker_led(int, int, int) {}
void gui_gameport_axis_change(int, int, int, int) {}
void gui_gameport_button_change(int, int, int) {}
bool gui_ask_disk(int, TCHAR*, int) { return false; }
bool isguiactive(void) { return false; }
void statusline_updated(int) {}

void gui_message(const TCHAR* format, ...)
{
    va_list ap;
    va_start(ap, format);
    LogFormatted(format, ap);
    va_end(ap);
    LogText(_T("\n"));
}

void notify_user(int msg)
{
    write_log(_T("notify_user %d\n"), msg);
}

void notify_user_parms(int msg, const TCHAR* format, ...)
{
    write_log(_T("notify_user %d: "), msg);
    va_list ap;
    va_start(ap, format);
    LogFormatted(format, ap);
    va_end(ap);
    LogText(_T("\n"));
}

//==================================================================================================================================
// debugger views (WinUAE's GUI debugger): unused
//==================================================================================================================================
void update_debug_info(void) {}
void update_disassembly(uae_u32) {}
void update_memdump(uae_u32) {}

//==================================================================================================================================
// maduae_* API
//==================================================================================================================================
static volatile bool s_debugHookArmed;

int maduae_main(int argc, const char** argv)
{
    s_emuThreadId = GetCurrentThreadId();

    // the Amiga <-> host character tables (WinUAE's WinMain does this): without them every file name a folder drive is
    // given converts to an empty string
    static bool unicodeReady = false;
    if (!unicodeReady)
    {
        unicode_init();
        unicodeReady = true;
    }

    // cfgfile expects the WinUAE TCHAR command line
    TCHAR** targv = xcalloc(TCHAR*, argc + 1);
    for (int i = 0; i < argc; i++)
        targv[i] = au(argv[i]);

    extern void maduae_keyboard_init(void);
    extern bool preinit_shm(void);
    maduae_keyboard_init();
    uae_time_init();
    if (!preinit_shm())
    {
        write_log(_T("MadUAE: could not reserve the emulated address space\n"));
        return 1;
    }
    real_main(argc, targv);
    extern void maduae_boot_drives_reset(void);
    maduae_boot_drives_reset();      // a later start queues its drives again

    for (int i = 0; i < argc; i++)
        xfree(targv[i]);
    xfree(targv);
    return 0;
}

void maduae_quit(void)
{
    uae_quit();
}

void maduae_reset(int hard)
{
    // the drive list only changes at a power cycle: the reset rebuilds the drives from currprefs (devices_reset)
    if (hard)
    {
        currprefs.mountitems = changed_prefs.mountitems;
        memcpy(currprefs.mountconfig, changed_prefs.mountconfig, sizeof currprefs.mountconfig);
    }
    uae_reset(hard ? 1 : 0, 0);
}

void maduae_insert_disk(int drive, const char* path)
{
    if (drive < 0 || drive >= 4)
        return;
    if (!path || !path[0])
    {
        disk_eject(drive);
        return;
    }
    TCHAR* tpath = au(path);
    _tcsncpy(changed_prefs.floppyslots[drive].df, tpath, MAX_DPATH - 1);
    disk_insert(drive, tpath);
    xfree(tpath);
}

// does the image start with a Rigid Disk Block (a whole partitioned disk) rather than one bare partition?
static bool IsRdbImage(const TCHAR* path)
{
    struct zfile* f = zfile_fopen(path, _T("rb"), ZFD_NORMAL);
    if (!f)
        return false;
    uae_u8 block[512];
    bool rdb = false;
    for (int i = 0; i < 16 && !rdb; i++)
    {
        if (zfile_fread(block, 1, sizeof block, f) != sizeof block)
            break;
        rdb = block[0] == 'R' && block[1] == 'D' && block[2] == 'S' && block[3] == 'K';
    }
    zfile_fclose(f);
    return rdb;
}

// Drives set before the core starts wait here until the start-up options are read (the first target_fixup_options), so the
// first boot already has them. Adding them later takes a hard reset in the middle of Kickstart's start-up, and some
// installs (MegaAGS) then reboot themselves into a software failure.
struct PendingDrive
{
    int type;
    std::string path, device, volume;
    int readonly, bootpri;
};
static std::vector<PendingDrive> s_bootDrives;
static bool s_bootDrivesAdded = false;      // the core has its start-up options: drives go into changed_prefs now

static int AddDrive(struct uae_prefs* p, int type, const char* path, const char* device, const char* volume, int readonly, int bootpri);

// start-up runs fixup_prefs several times, and the quickstart option clears the drive list in between: add them to
// whichever pass finds the list empty, until target_run
static void AddBootDrives(struct uae_prefs* p)
{
    if (s_bootDrivesAdded || p->mountitems)
        return;
    for (auto& d : s_bootDrives)
        AddDrive(p, d.type, d.path.c_str(), d.device.c_str(), d.volume.c_str(), d.readonly, d.bootpri);
}

void maduae_boot_drives_done(void)
{
    s_bootDrivesAdded = true;
    s_bootDrives.clear();
}

void maduae_boot_drives_reset(void)
{
    s_bootDrivesAdded = false;
}

void maduae_clear_drives(void)
{
    if (!s_bootDrivesAdded)
    {
        s_bootDrives.clear();
        return;
    }
    changed_prefs.mountitems = 0;
    memset(changed_prefs.mountconfig, 0, sizeof changed_prefs.mountconfig);
    for (int i = 0; i < MOUNT_CONFIG_SIZE; i++)
    {
        changed_prefs.mountconfig[i].configoffset = -1;
        changed_prefs.mountconfig[i].unitnum = -1;
    }
}

int maduae_add_drive(int type, const char* path, const char* device, const char* volume, int readonly, int bootpri)
{
    if (!path || !path[0] || !device || !device[0])
        return 0;
    if (!s_bootDrivesAdded)
    {
        s_bootDrives.push_back({ type, path, device, volume ? volume : "", readonly, bootpri });
        return 1;
    }
    return AddDrive(&changed_prefs, type, path, device, volume, readonly, bootpri);
}

static int AddDrive(struct uae_prefs* p, int type, const char* path, const char* device, const char* volume, int readonly, int bootpri)
{
    TCHAR* tpath = au(path);
    struct uaedev_config_info ci;
    bool rdb = type == MADUAE_DRIVE_HDF && IsRdbImage(tpath);
    uci_set_defaults(&ci, rdb);
    ci.type = type == MADUAE_DRIVE_FOLDER ? UAEDEV_DIR : UAEDEV_HDF;
    _tcsncpy(ci.rootdir, tpath, MAX_DPATH - 1);
    TCHAR* tdev = au(device);
    _tcsncpy(ci.devname, tdev, MAX_DPATH - 1);
    xfree(tdev);
    if (type == MADUAE_DRIVE_FOLDER)
    {
        TCHAR* tvol = au(volume && volume[0] ? volume : device);
        _tcsncpy(ci.volname, tvol, MAX_DPATH - 1);
        xfree(tvol);
    }
    ci.readonly = readonly != 0;
    ci.bootpri = bootpri;
    ci.controller_type = HD_CONTROLLER_TYPE_UAE;
    int ok = add_filesys_config(p, -1, &ci) != NULL;
    write_log(_T("MadUAE: %s %s %s%s\n"), ok ? _T("mount") : _T("can't mount"), ci.devname, tpath, rdb ? _T(" (RDB)") : _T(""));
    xfree(tpath);
    return ok;
}

int maduae_set_option(const char* option)
{
    TCHAR* line = au(option);
    TCHAR* eq = _tcschr(line, '=');
    int ok = 0;
    if (eq)
    {
        *eq = 0;
        ok = cfgfile_parse_option(&changed_prefs, line, eq + 1, 0);
        set_config_changed();
    }
    xfree(line);
    return ok;
}

void maduae_set_warp(int enable)
{
    warpmode(enable ? 1 : 0);
}

// silence the sound while the debugger holds the emulator, resume when it runs again
void maduae_pause_sound(int pause)
{
    if (pause)
        pause_sound();
    else
        resume_sound();
}

void maduae_set_volume(int percent)
{
    if (percent < 0)
        percent = 0;
    if (percent > 100)
        percent = 100;
    // WinUAE's master volume is an attenuation: 0 = full volume
    set_volume(100 - percent, percent == 0);
}

//----------------------------------------------------------------------------------------------------------------------------------
// debug hook: armed by setting SPCFLAG_BRK with 'debugging' on, so the CPU calls debug() (debug.cpp) before each instruction.
// debug() hands over to maduae_debug_hook() while the hook is armed (see tools/patches).
//----------------------------------------------------------------------------------------------------------------------------------
extern int debugging;

// custom.cpp (patch p03): every CPU write to $DFF1FE. Collects MADUAE_NOTIFY_MAGIC, high word, low word.
void maduae_custom_noop_write(uae_u16 value)
{
    static int s_notifyState = 0;
    static uae_u32 s_notifyAddr = 0;
    switch (s_notifyState)
    {
    case 0:
        if (value == MADUAE_NOTIFY_MAGIC)
            s_notifyState = 1;
        break;
    case 1:
        s_notifyAddr = (uae_u32)value << 16;
        s_notifyState = 2;
        break;
    default:
        s_notifyAddr |= value;
        s_notifyState = 0;
        maduae_host_notify(s_notifyAddr);
        break;
    }
}

void maduae_set_debug_hook(int enable)
{
    s_debugHookArmed = enable != 0;
    if (enable)
    {
        debugging = 1;
        set_special(SPCFLAG_BRK);
    }
    else
    {
        debugging = 0;
    }
}

// called from debug() on the emulator thread; returns true if MadUAE handled the debugger entry
bool maduae_debug_hook(void)
{
    if (!s_debugHookArmed)
        return false;
    uaecptr pc = munge24(m68k_getpc());
    if (maduae_host_debug_hook(pc) && s_debugHookArmed)
    {
        set_special(SPCFLAG_BRK);
    }
    else
    {
        s_debugHookArmed = false;
        debugging = 0;
    }
    return true;
}

void maduae_get_cpu_state(maduae_cpu_state* s)
{
    // Work SR out from the flags without storing it in regs.sr. This runs from maduae_host_vsync, which in cycle exact
    // modes is called from inside a CPU memory access (the chipset's hsync / vsync run in the middle of an instruction).
    // An exception does MakeSR(), then sets S (and the new interrupt mask), then pushes regs.sr: a MakeSR() in between
    // pushed an SR with S set, so RTE went back to user code in supervisor mode on the wrong stack (a Guru).
    uae_u16 sr = regs.sr;
    MakeSR();
    s->sr = regs.sr;
    regs.sr = sr;
    for (int i = 0; i < 8; i++)
    {
        s->d[i] = m68k_dreg(regs, i);
        s->a[i] = m68k_areg(regs, i);
    }
    s->pc = m68k_getpc();
    s->usp = regs.s ? regs.usp : m68k_areg(regs, 7);
    s->isp = regs.s && !regs.m ? m68k_areg(regs, 7) : regs.isp;
    s->ir = regs.ir;
    s->cpuModel = currprefs.cpu_model;
}

//----------------------------------------------------------------------------------------------------------------------------------
// copper hook: WinUAE records each copper instruction (debug.cpp record_copper) while debug_copper is set; patch p04 passes
// them to maduae_copper_hook().
//----------------------------------------------------------------------------------------------------------------------------------
static volatile bool s_copperHookArmed;

void maduae_set_copper_hook(int enable)
{
    s_copperHookArmed = enable != 0;
    // bit 0 only: records, no console debugger (bits 1 and 2 enter WinUAE's own debugger)
    if (enable)
        debug_copper |= 1;
    else
        debug_copper = 0;
}

void maduae_copper_hook(uaecptr addr, uae_u16 w1, uae_u16 w2, int hpos, int vpos)
{
    if (!s_copperHookArmed)
        return;
    // the core reports either word of the instruction (or the old one for a COPJMP strobe): find its first word
    auto peekWord = [](uaecptr a) -> int
        {
            uae_u8 hi, lo;
            return maduae_peek_byte(a, &hi) && maduae_peek_byte(a + 1, &lo) ? (hi << 8) | lo : -1;
        };
    uaecptr start;
    if (peekWord(addr) == w1 && peekWord(addr + 2) == w2)
        start = addr;
    else if (peekWord(addr - 2) == w1 && peekWord(addr) == w2)
        start = addr - 2;
    else
        return;
    maduae_host_copper_hook(start, w1, w2, hpos, vpos);
}

void maduae_get_copper_state(uint32_t* cop1, uint32_t* cop2, uint32_t* ip)
{
    *cop1 = get_copper_address(1);
    *cop2 = get_copper_address(2);
    *ip = get_copper_address(-1);
}

int maduae_custom_reg_name(int offset, char* out, int outLen)
{
    out[0] = 0;
    uae_u32 adr = 0xdff000 + (offset & 0x1fe);
    for (int i = 0; custd[i].name; i++)
    {
        if (custd[i].adr == adr)
        {
            int n = 0;
            for (const TCHAR* c = custd[i].name; *c && n < outLen - 1; c++)
                out[n++] = (char)*c;
            out[n] = 0;
            return 1;
        }
    }
    return 0;
}

//----------------------------------------------------------------------------------------------------------------------------------
// beam stepping: a chipset event (counted in colour clocks) fires at the target; a frame step re-arms itself until it
// gets there, as line and frame lengths vary.
//----------------------------------------------------------------------------------------------------------------------------------
static uae_u32 s_beamVsync;     // vsync_counter of the target frame
static int s_beamVpos, s_beamHpos;

static void BeamEvent(uae_u32)
{
    int cycles = 0;
    if (vsync_counter < s_beamVsync)
    {
        // about the start of the next frame (the beam can be past maxvpos until vsync: keep going a line at a time)
        cycles = (maxvpos - 1 - vpos) * maxhpos + (maxhpos - agnus_hpos);
        if (cycles <= 0)
            cycles = maxhpos;
    }
    else if (vsync_counter == s_beamVsync && vpos < s_beamVpos - 2)
        cycles = (s_beamVpos - 2 - vpos) * maxhpos;     // close in a line at a time...
    else if (vsync_counter == s_beamVsync && (vpos < s_beamVpos || (vpos == s_beamVpos && agnus_hpos < s_beamHpos)))
        cycles = 1;     // ...then a colour clock at a time (vpos doesn't change exactly at hpos 0)
    if (cycles > 0)
    {
        event2_newevent_x_replace(cycles, 0, BeamEvent);
        return;
    }
    maduae_host_beam_hook();
}

static void BeamHit(uae_u32)
{
    maduae_host_beam_hook();
}

void maduae_beam_break(int mode)
{
    event2_newevent_x_remove(BeamEvent);
    event2_newevent_x_remove(BeamHit);
    switch (mode)
    {
    case MADUAE_BEAM_NEXT_HPOS:
        event2_newevent_x_replace(1, 0, BeamHit);
        break;
    case MADUAE_BEAM_NEXT_LINE:
        event2_newevent_x_replace(maxhpos, 0, BeamHit);
        break;
    case MADUAE_BEAM_NEXT_FRAME:
        s_beamVsync = vsync_counter + 1;
        s_beamVpos = vpos;
        s_beamHpos = agnus_hpos;
        event2_newevent_x_replace(maxhpos, 0, BeamEvent);
        break;
    default:
        break;
    }
}

void maduae_capture_screen(void)
{
    draw_denise_line_queue_flush();
    show_screen(0, 0);
}

void maduae_get_beam(int* vp, int* hp, int* frameLines)
{
    *vp = vpos;
    *hp = agnus_hpos;
    *frameLines = maxvpos;
}

// get_byte_debug() is no good here: without an MMU it is a plain get_byte(), which goes through the bank's read function.
// On custom chip registers that is a real chipset read (on OCS / ECS reading a write only register writes the last bus
// value to it: DMACON, INTENA, BLTSIZE...), on the CIAs it acknowledges interrupts (ICR) and on the UAE boot ROM it takes
// the filesystem's interrupt request. Only RAM and ROM are read, straight from the bank's host memory.
int maduae_peek_byte(uint32_t addr, uint8_t* out)
{
    addrbank* ab = &get_mem_bank(addr);
    if (!ab || !(ab->flags & (ABFLAG_RAM | ABFLAG_ROM | ABFLAG_ROMIN)) || (ab->flags & (ABFLAG_IO | ABFLAG_CIA | ABFLAG_NONE)))
        return 0;
    if (!ab->check || !ab->xlateaddr || !ab->check(addr, 1))
        return 0;
    *out = *ab->xlateaddr(addr);
    return 1;
}

uint32_t maduae_read_memory(uint32_t addr, uint8_t* out, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++)
    {
        if (!maduae_peek_byte(addr + i, &out[i]))
            out[i] = 0;
    }
    return len;
}

uint32_t maduae_disassemble(uint32_t addr, char* out, int outLen)
{
    // the disassembler reads the instruction through the banks' read functions: only disassemble RAM and ROM
    uae_u8 b0, b1;
    if (!maduae_peek_byte(addr, &b0) || !maduae_peek_byte(addr + 1, &b1))
    {
        snprintf(out, outLen, "%08X  (not RAM or ROM)", addr);
        return addr + 2;
    }
    TCHAR buf[256];
    uaecptr next = addr + 2;
    buf[0] = 0;
    m68k_disasm_2(buf, sizeof buf / sizeof(TCHAR), addr, NULL, 0, &next, 1, NULL, NULL, 0xffffffff, 1);
    // strip the trailing newline
    size_t l = _tcslen(buf);
    while (l > 0 && (buf[l - 1] == '\n' || buf[l - 1] == '\r'))
        buf[--l] = 0;
    char* s = ua(buf);
    strncpy(out, s, outLen - 1);
    out[outLen - 1] = 0;
    xfree(s);
    return next;
}

uint32_t maduae_chip_ram_size(void)
{
    return currprefs.chipmem.size;
}

int maduae_memory_regions(maduae_mem_region* out, int max)
{
    // mem_banks maps every 64K of the address space to a bank; a bank shows up again wherever it's mirrored (chip RAM
    // below 2MB, Kickstart at $A80000 and $E00000 as well as $F80000, everything above 16MB on a 24 bit CPU), so each
    // bank is listed once: RAM where it first appears, ROM at its highest copy below 16MB
    const int maxSeen = 256;
    addrbank* seen[maxSeen];
    int seenCount = 0;
    int count = 0;
    for (int i = 0; i < MEMORY_BANKS && count < max; i++)
    {
        addrbank* b = mem_banks[i];
        if (!b || !(b->flags & (ABFLAG_RAM | ABFLAG_ROM)) || (b->flags & (ABFLAG_IO | ABFLAG_CIA | ABFLAG_NONE)) || b->sub_banks || !b->allocated_size)
            continue;
        bool dup = false;
        for (int s = 0; s < seenCount && !dup; s++)
            dup = seen[s] == b;
        if (dup)
            continue;
        if (seenCount < maxSeen)
            seen[seenCount++] = b;

        int home = i;
        if (b->flags & ABFLAG_ROM)
        {
            // ROM's real home is its highest copy in the 24 bit space (Kickstart at $F80000, not its $A80000 / $E00000
            // mirrors); step back to the start of that run
            int top = i > 255 ? i : 255;
            while (top > i && mem_banks[top] != b)
                top--;
            while (top > i && mem_banks[top - 1] == b)
                top--;
            home = top;
            // a 512K ROM fills $F80000-$FFFFFF; a 256K one is mapped twice there, keep the first
        }
        int end = home;
        while (end < MEMORY_BANKS && mem_banks[end] == b)
            end++;
        uint64_t run = (uint64_t)(end - home) << 16;

        maduae_mem_region& r = out[count++];
        r.start = (uint32_t)home << 16;
        r.size = (uint32_t)(run < b->allocated_size ? run : b->allocated_size);
        r.flags = (b->flags & ABFLAG_RAM ? MADUAE_MEM_RAM : 0) | (b->flags & ABFLAG_ROM ? MADUAE_MEM_ROM : 0) | (b->flags & ABFLAG_CHIPRAM ? MADUAE_MEM_CHIP : 0);
        const TCHAR* name = b->name ? b->name : b->label ? b->label : _T("Memory");
        char* s = ua(name);
        strncpy(r.name, s, sizeof r.name - 1);
        r.name[sizeof r.name - 1] = 0;
        xfree(s);
    }
    // lowest address first
    for (int a = 1; a < count; a++)
        for (int c = a; c > 0 && out[c].start < out[c - 1].start; c--)
        {
            maduae_mem_region t = out[c];
            out[c] = out[c - 1];
            out[c - 1] = t;
        }
    return count;
}

//----------------------------------------------------------------------------------------------------------------------------------
// input
//----------------------------------------------------------------------------------------------------------------------------------
void maduae_key(int amigaKeycode, int pressed)
{
    if (amigaKeycode < 0 || amigaKeycode >= 0x80)
        return;
    inputdevice_do_keyboard(amigaKeycode, pressed ? 1 : 0);
}

void maduae_joystick(int port, int bits)
{
    static int s_last[2];
    if (port < 0 || port > 1)
        return;
    static const int events[2][6] =
    {
        { INPUTEVENT_JOY1_UP, INPUTEVENT_JOY1_DOWN, INPUTEVENT_JOY1_LEFT, INPUTEVENT_JOY1_RIGHT, INPUTEVENT_JOY1_FIRE_BUTTON, INPUTEVENT_JOY1_2ND_BUTTON },
        { INPUTEVENT_JOY2_UP, INPUTEVENT_JOY2_DOWN, INPUTEVENT_JOY2_LEFT, INPUTEVENT_JOY2_RIGHT, INPUTEVENT_JOY2_FIRE_BUTTON, INPUTEVENT_JOY2_2ND_BUTTON },
    };
    int changed = bits ^ s_last[port];
    for (int b = 0; b < 6; b++)
    {
        if (changed & (1 << b))
            send_input_event(events[port][b], (bits >> b) & 1, 1, 0);
    }
    s_last[port] = bits;
}

void maduae_mouse(int dx, int dy, int buttons)
{
    static int s_lastButtons;
    if (dx)
        send_input_event(INPUTEVENT_MOUSE1_HORIZ, dx, 0, 0);
    if (dy)
        send_input_event(INPUTEVENT_MOUSE1_VERT, dy, 0, 0);
    static const int events[3] = { INPUTEVENT_JOY1_FIRE_BUTTON, INPUTEVENT_JOY1_2ND_BUTTON, INPUTEVENT_JOY1_3RD_BUTTON };
    int changed = buttons ^ s_lastButtons;
    for (int b = 0; b < 3; b++)
    {
        if (changed & (1 << b))
            send_input_event(events[b], (buttons >> b) & 1, 1, 0);
    }
    s_lastButtons = buttons;
}

//==================================================================================================================================
// drives: what the floppy, hardfile and folder drive code reports (p06 patch, mad_hardfile.cpp), kept for the Drives window
//==================================================================================================================================
static std::mutex s_driveMutex;
static maduae_drive_activity s_driveActivity[MADUAE_DRIVE_UNITS];

uint32_t maduae_frame_counter(void)
{
    return vsync_counter;
}

void maduae_drive_record(int unit, const maduae_drive_op* op)
{
    if (unit < 0 || unit >= MADUAE_DRIVE_UNITS)
        return;
    std::lock_guard lock(s_driveMutex);
    auto& a = s_driveActivity[unit];
    uint32_t frame = vsync_counter ? vsync_counter : 1;     // 0 means never in the track maps
    auto& slot = a.ops[a.count % MADUAE_DRIVE_HISTORY];
    slot = *op;
    slot.name[sizeof slot.name - 1] = 0;
    slot.seq = ++a.count;
    slot.frame = frame;
    bool reads = op->action == 0 || op->action == 'R';
    bool writes = op->write != 0;
    if (writes)
    {
        a.writes++;
        a.writeBytes += op->length;
    }
    else if (reads)
    {
        a.reads++;
        a.readBytes += op->length;
    }
    if (unit < MADUAE_FLOPPY_UNITS)
    {
        int track = op->cyl * 2 + op->side;
        if (track >= 0 && track < MADUAE_FLOPPY_TRACKS)
            (writes ? a.trackWrite : a.trackRead)[track] = frame;
    }
}

void maduae_drive_forget(int unit)
{
    if (unit < 0 || unit >= MADUAE_DRIVE_UNITS)
        return;
    std::lock_guard lock(s_driveMutex);
    memset(&s_driveActivity[unit], 0, sizeof s_driveActivity[unit]);
}

void maduae_get_drive_activity(int unit, maduae_drive_activity* out)
{
    std::lock_guard lock(s_driveMutex);
    if (unit >= 0 && unit < MADUAE_DRIVE_UNITS)
        *out = s_driveActivity[unit];
    else
        memset(out, 0, sizeof *out);
}

void maduae_clear_drive_activity(void)
{
    std::lock_guard lock(s_driveMutex);
    memset(s_driveActivity, 0, sizeof s_driveActivity);
}

void maduae_utf8(char* out, int outLen, const wchar_t* text)
{
    if (outLen <= 0)
        return;
    out[0] = 0;
    if (text && !WideCharToMultiByte(CP_UTF8, 0, text, -1, out, outLen, NULL, NULL))
    {
        // too long: convert what fits (a few characters short, never a broken one)
        std::wstring cut(text);
        while (!cut.empty() && !WideCharToMultiByte(CP_UTF8, 0, cut.c_str(), -1, out, outLen, NULL, NULL))
            cut.resize(cut.size() * 3 / 4);
        if (cut.empty())
            out[0] = 0;
    }
}

static size_t PathLen(const wchar_t* p)
{
    size_t n = wcslen(p);
    while (n > 1 && (p[n - 1] == '\\' || p[n - 1] == '/'))
        n--;
    return n;
}

int maduae_same_path(const wchar_t* a, const wchar_t* b)
{
    if (!a || !b)
        return 0;
    size_t n = PathLen(a);
    if (n != PathLen(b))
        return 0;
    for (size_t i = 0; i < n; i++)
    {
        wchar_t x = a[i] == '/' ? '\\' : towlower(a[i]);
        wchar_t y = b[i] == '/' ? '\\' : towlower(b[i]);
        if (x != y)
            return 0;
    }
    return 1;
}

int maduae_hd_unit_of(const wchar_t* rootdir)
{
    if (!rootdir || !rootdir[0])
        return -1;
    for (int i = 0; i < currprefs.mountitems && i < MADUAE_HD_UNITS; i++)
        if (maduae_same_path(currprefs.mountconfig[i].ci.rootdir, rootdir))
            return MADUAE_UNIT_HD + i;
    return -1;
}

int maduae_get_hd_config(int n, maduae_hd_config* out)
{
    memset(out, 0, sizeof *out);
    if (n < 0 || n >= currprefs.mountitems || n >= MADUAE_HD_UNITS)
        return 0;
    const auto& ci = currprefs.mountconfig[n].ci;
    out->folder = ci.type == UAEDEV_DIR;
    maduae_utf8(out->path, sizeof out->path, ci.rootdir);
    // the names it mounted with (the core renames a device whose name is taken)
    if (!maduae_filesys_names(ci.rootdir, out->device, sizeof out->device, out->volume, sizeof out->volume))
    {
        maduae_utf8(out->device, sizeof out->device, ci.devname);
        maduae_utf8(out->volume, sizeof out->volume, ci.volname);
    }
    out->readonly = ci.readonly;
    out->bootpri = ci.bootpri;
    out->blocksize = ci.blocksize;
    out->surfaces = ci.surfaces;
    out->sectors = ci.sectors;
    out->reserved = ci.reserved;
    return 1;
}

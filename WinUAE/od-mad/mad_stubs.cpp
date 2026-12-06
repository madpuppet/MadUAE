//==================================================================================================================================
// MadUAE: host functions the WinUAE core references for features MadUAE doesn't provide (yet). Each group says what it would
// take to bring the feature back.
//==================================================================================================================================
#include "sysconfig.h"
#include "sysdeps.h"

#include <windows.h>

#include "options.h"
#include "uae.h"
#include "memory.h"
#include "autoconf.h"
#include "inputdevice.h"
#include "xwin.h"
#include "filesys.h"
#include "zfile.h"
#include "gfxboard.h"
#include "traps.h"
#include "ethernet.h"
#include "mp3decoder.h"

//----------------------------------------------------------------------------------------------------------------------------------
// host input devices: none. MadUAE sends Amiga keycodes, joystick and mouse events straight to the core (maduae_key/
// maduae_joystick/maduae_mouse), so the core's own keyboard/mouse/joystick device lists stay empty.
//----------------------------------------------------------------------------------------------------------------------------------
static int NoDevInit(void) { return 1; }
static void NoDevClose(void) {}
static int NoDevAcquire(int, int) { return 0; }
static void NoDevUnacquire(int) {}
static void NoDevRead(void) {}
static int NoDevCount(void) { return 0; }
static TCHAR* NoDevName(int) { return NULL; }
static int NoDevWidgets(int) { return 0; }
static int NoDevWidgetType(int, int, TCHAR*, uae_u32*) { return IDEV_WIDGET_NONE; }
static int NoDevWidgetFirst(int, int) { return 0; }
static int NoDevFlags(int) { return 0; }

struct inputdevice_functions inputdevicefunc_keyboard =
{
    NoDevInit, NoDevClose, NoDevAcquire, NoDevUnacquire, NoDevRead, NoDevCount, NoDevName, NoDevName,
    NoDevWidgets, NoDevWidgetType, NoDevWidgetFirst, NoDevFlags
};
struct inputdevice_functions inputdevicefunc_mouse = inputdevicefunc_keyboard;
struct inputdevice_functions inputdevicefunc_joystick = inputdevicefunc_keyboard;

int input_get_default_keyboard(int) { return 0; }
int input_get_default_mouse(struct uae_input_device*, int, int, int, bool, bool, bool) { return 0; }
int input_get_default_joystick(struct uae_input_device*, int, int, int, int, bool, bool, bool) { return 0; }
int input_get_default_joystick_analog(struct uae_input_device*, int, int, int, bool, bool, bool) { return 0; }
int input_get_default_lightpen(struct uae_input_device*, int, int, int, bool, bool, int) { return 0; }
int is_tablet(void) { return 0; }
int is_touch_lightpen(void) { return 0; }
int tablet_log = 0;
int key_swap_hack = 0;

//----------------------------------------------------------------------------------------------------------------------------------
// hardfiles (HDF images): TODO port od-win32/hardfile_win32.cpp's image file part (or od-unix/hardfile_host.cpp)
//----------------------------------------------------------------------------------------------------------------------------------
int hdf_open_target(struct hardfiledata*, const TCHAR* name)
{
    write_log(_T("MadUAE: hardfiles are not supported yet (%s)\n"), name);
    return 0;
}
void hdf_close_target(struct hardfiledata*) {}
int hdf_dup_target(struct hardfiledata*, const struct hardfiledata*) { return 0; }
int hdf_read_target(struct hardfiledata*, void*, uae_u64, int, uae_u32* error) { *error = 1; return 0; }
int hdf_write_target(struct hardfiledata*, void*, uae_u64, int, uae_u32* error) { *error = 1; return 0; }
int hdf_resize_target(struct hardfiledata*, uae_u64) { return 0; }

//----------------------------------------------------------------------------------------------------------------------------------
// host CD drives / internet files / screenshots / video capture
//----------------------------------------------------------------------------------------------------------------------------------
bool host_cd_is_device(const TCHAR*) { return false; }
int host_cd_next_device(int, TCHAR*, int) { return -1; }
bool host_read_internet_file(const TCHAR*, bool, uae_u8**, int*) { return false; }
int host_internet_file_type(const TCHAR*) { return 0; }
void screenshot(int, int, int) {}
uae_u8* save_screenshot(int, size_t* len) { *len = 0; return NULL; }
uae_u8* save_log(int, size_t* len) { *len = 0; return NULL; }
void pausevideograb(int) {}
uae_s64 getsetpositionvideograb(uae_s64) { return -1; }
int avioutput_requested = 0;
void* AVTask = NULL;
void ldp_render(const char*, int, uae_u8*, struct vidbuffer*, int, int, int, int) {}

//----------------------------------------------------------------------------------------------------------------------------------
// audio pull mode (WASAPI style): not used, MadUAE pushes into an SDL audio stream
//----------------------------------------------------------------------------------------------------------------------------------
int audio_is_pull(void) { return 0; }
int audio_pull_buffer(void) { return 0; }
bool audio_finish_pull(void) { return false; }

//----------------------------------------------------------------------------------------------------------------------------------
// RTG / graphics boards: TODO (needs a PICASSO96 host, see od-unix/rtg.cpp)
//----------------------------------------------------------------------------------------------------------------------------------
// the core walks these banks (expansion_clear etc.), so they must exist, empty
static addrbank s_noGfxBanks[MAX_RTG_BOARDS];
addrbank* gfxmem_banks[MAX_RTG_BOARDS];
static struct GfxBanksInit
{
    GfxBanksInit() { for (int i = 0; i < MAX_RTG_BOARDS; i++) gfxmem_banks[i] = &s_noGfxBanks[i]; }
} s_gfxBanksInit;
float p96vblank = 50.0f;
bool gfxboard_set(int, bool) { return false; }
int gfxboard_get_configtype(struct rtgboardconfig*) { return 0; }
int gfxboard_get_id_from_index(int) { return -1; }
int gfxboard_get_vram_min(struct rtgboardconfig*) { return 0; }
int gfxboard_get_vram_max(struct rtgboardconfig*) { return 0; }
uae_u32 gfxboard_get_romtype(struct rtgboardconfig*) { return 0; }
const TCHAR* gfxboard_get_configname(int) { return NULL; }
void gfxboard_refresh(int) {}

int is_x86_cpu(struct uae_prefs*) { return 0; }

//----------------------------------------------------------------------------------------------------------------------------------
// Amiga clipboard sharing
//----------------------------------------------------------------------------------------------------------------------------------
int clipboard_debug = 0;
int clipboard_log = 0;
void amiga_clipboard_init(TrapContext*) {}
void amiga_clipboard_die(TrapContext*) {}
void amiga_clipboard_task_start(TrapContext*, uaecptr) {}
uaecptr amiga_clipboard_proc_start(TrapContext*) { return 0; }
void amiga_clipboard_got_data(TrapContext*, uaecptr, uae_u32, uae_u32) {}
int amiga_clipboard_want_data(TrapContext*) { return 0; }
void clipboard_unsafeperiod(void) {}
void clipboard_vsync(void) {}

//----------------------------------------------------------------------------------------------------------------------------------
// serial / parallel / printer / sampler: the Amiga side is emulated, nothing is connected on the host side
//----------------------------------------------------------------------------------------------------------------------------------
int isprinter(void) { return 0; }
void doprinter(uae_u8) {}
void initparallel(void) {}
int parallel_direct_write_data(uae_u8, uae_u8) { return 0; }
int parallel_direct_read_data(uae_u8*) { return 0; }
int parallel_direct_write_status(uae_u8, uae_u8) { return 0; }
int parallel_direct_read_status(uae_u8*) { return 0; }
int sampler_init(void) { return 0; }
void sampler_free(void) {}
void sampler_vsync(void) {}
uae_u8 sampler_getsample(int) { return 0; }

//----------------------------------------------------------------------------------------------------------------------------------
// networking
//----------------------------------------------------------------------------------------------------------------------------------
volatile int bsd_int_requested = 0;
void bsdsock_fake_int_handler(void) {}
struct netdriverdata** target_ethernet_enumerate(void) { return NULL; }
void ethernet_enumerate_free(void) {}
void ethernet_pause(int) {}
void ethernet_reset(void) {}

//----------------------------------------------------------------------------------------------------------------------------------
// host filesystem extras
//----------------------------------------------------------------------------------------------------------------------------------
void filesys_addexternals(void) {}

//----------------------------------------------------------------------------------------------------------------------------------
// x87 control word helpers (od-win32/fpux64_80.asm): the core runs with SSE doubles here
//----------------------------------------------------------------------------------------------------------------------------------
extern "C" void _cdecl xfp_fldcw(uae_u16*) {}
void fpux_save(int*) {}
void fpux_restore(int*) {}

int os_64bit = 1;

//----------------------------------------------------------------------------------------------------------------------------------
// MP3 CD audio tracks: TODO (od-win32 decodes them with the Windows ACM codec)
//----------------------------------------------------------------------------------------------------------------------------------
mp3decoder::mp3decoder() { g_mp3stream = NULL; }
mp3decoder::~mp3decoder() {}
uae_u8* mp3decoder::get(struct zfile*, uae_u8*, int) { return NULL; }
uae_u32 mp3decoder::getsize(struct zfile*) { return 0; }

//----------------------------------------------------------------------------------------------------------------------------------
// serial port host side (include/serial_host.h): nothing connected. TODO: a TCP or named pipe serial port would make a nice
// debug channel for Amiga code.
//----------------------------------------------------------------------------------------------------------------------------------
#include "serial_host.h"
int setbaud(int, int) { return 1; }
void getserstat(int* status) { *status = 0; }
void setserstat(int, int) {}
int readser(uae_u8*) { return 0; }
int readseravail(bool* breakcond) { if (breakcond) *breakcond = false; return 0; }
void flushser(void) {}
void writeser(int) {}
int openser(const TCHAR*) { return 0; }
void closeser(void) {}
int checkserwrite(int) { return 1; }
void serialuartbreak(int) {}
void host_serial_hsync(void) {}
bool host_serial_map_available(void) { return false; }
void host_serial_map_send(uae_u32) {}
uae_u32 host_serial_map_receive(void) { return 0; }
void host_serial_map_deactivate(void) {}

//----------------------------------------------------------------------------------------------------------------------------------
// misc globals the Windows host normally owns
//----------------------------------------------------------------------------------------------------------------------------------
int pause_emulation = 0;
int enforcermode = 0;
float sampler_evtime = 0;
TCHAR* write_log_get_ts(void) { return NULL; }

//==================================================================================================================================
// MadUAE display host: the chipset draws into a 32 bit buffer owned here, and every finished frame goes to the host app through
// maduae_host_frame(). There is no window, no filter and no RTG. Modelled on od-unix/graphics.cpp.
//==================================================================================================================================
#include "sysconfig.h"
#include "sysdeps.h"

#include "options.h"
#include "custom.h"
#include "xwin.h"
#include "drawing.h"
#include "memory.h"
#include "uae.h"
#include "devices.h"
#include "inputdevice.h"
#include "sounddep/sound.h"
#include "maduae.h"

int max_uae_width = 8192;
int max_uae_height = 8192;
bool gfx_hdr;
int flashscreen;
extern int pause_emulation;
extern void inputdevice_handle_inputcode(void);
extern void setsystime(void);

static bool s_graphicsInitialized;

static void AllocBuffer(int monid, struct vidbuffer* buffer, int width, int height)
{
    if (buffer->realbufmem && buffer->width_allocated >= width && buffer->height_allocated >= height && buffer->pixbytes == 4)
        return;
    freevidbuffer(monid, buffer);
    allocvidbuffer(monid, buffer, width, height, 32);
    buffer->initialized = true;
}

static void InitDisplayBuffers(void)
{
    struct vidbuf_description* vidinfo = &adisplays[0].gfxvidinfo;

    vidinfo->gfx_resolution_reserved = RES_MAX;
    vidinfo->gfx_vresolution_reserved = VRES_MAX;
    vidinfo->xchange = 1;
    vidinfo->ychange = 1;

    AllocBuffer(0, &vidinfo->drawbuffer, 1920, 1280);
    AllocBuffer(0, &vidinfo->tempbuffer, 2048, 2048);

    vidinfo->drawbuffer.monitor_id = 0;
    vidinfo->tempbuffer.monitor_id = 0;
    vidinfo->outbuffer = &vidinfo->drawbuffer;
    vidinfo->inbuffer = &vidinfo->drawbuffer;
}

int graphics_setup(void)
{
    // 0xAARRGGBB pixels, the same layout as SDL_PIXELFORMAT_ARGB8888
    alloc_colors64k(0, 8, 8, 8, 16, 8, 0, 8, 24, 1, 0);
    notice_new_xcolors();
    return 1;
}

int graphics_init(bool)
{
    InitDisplayBuffers();
    s_graphicsInitialized = true;
    return 1;
}

void graphics_leave(void)
{
    struct vidbuf_description* vidinfo = &adisplays[0].gfxvidinfo;
    freevidbuffer(0, &vidinfo->drawbuffer);
    freevidbuffer(0, &vidinfo->tempbuffer);
    s_graphicsInitialized = false;
}

void graphics_reset(bool) {}

//----------------------------------------------------------------------------------------------------------------------------------
// pause / message pump
//----------------------------------------------------------------------------------------------------------------------------------
void setsoundpaused(void) { pause_sound(); }
void resumesoundpaused(void) { resume_sound(); }

bool setpaused(int priority)
{
    if (pause_emulation > priority)
        return false;
    pause_emulation = priority;
    devices_pause();
    setsoundpaused();
    return true;
}

bool resumepaused(int priority)
{
    if (pause_emulation > priority || !pause_emulation)
        return false;
    devices_unpause();
    resumesoundpaused();
    pause_emulation = 0;
    setsystime();
    return true;
}

void host_priority_set(int) {}

int handle_msgpump(bool)
{
    // idle points (paused, waiting) still have to run the host's queued commands
    maduae_host_vsync();
    return 0;
}

bool handle_events(void)
{
    static int wasPaused;

    handle_msgpump(false);
    if (pause_emulation)
    {
        if (wasPaused == 0)
        {
            setpaused(pause_emulation);
            wasPaused = pause_emulation;
            return true;
        }
        inputdevice_handle_inputcode();
        Sleep(5);
    }
    if (wasPaused && (!pause_emulation || quit_program))
    {
        pause_emulation = wasPaused;
        resumepaused(wasPaused);
        wasPaused = 0;
    }
    return pause_emulation != 0;
}

int check_prefs_changed_gfx(void)
{
    if (!s_graphicsInitialized)
        return 0;
    if (config_changed)
        currprefs.input_mouse_untrap = changed_prefs.input_mouse_untrap;
    if (memcmp(currprefs.gf, changed_prefs.gf, sizeof currprefs.gf) != 0)
    {
        memcpy(currprefs.gf, changed_prefs.gf, sizeof currprefs.gf);
        return 1;
    }
    return 0;
}

//----------------------------------------------------------------------------------------------------------------------------------
// frame output
//----------------------------------------------------------------------------------------------------------------------------------
bool render_screen(int monid, int, bool)
{
    // no filters/scaling: the core uses the whole buffer
    set_custom_limits(-1, -1, -1, -1);
    return true;
}

void show_screen(int monid, int)
{
    if (!s_graphicsInitialized || monid != 0)
        return;

    struct vidbuf_description* vidinfo = &adisplays[monid].gfxvidinfo;
    struct vidbuffer* vb = vidinfo->inbuffer ? vidinfo->inbuffer : &vidinfo->drawbuffer;
    if (!vb->bufmem || vb->outwidth <= 0 || vb->outheight <= 0 || vb->pixbytes != 4)
        return;

    maduae_host_frame((const uint32_t*)vb->bufmem, vb->outwidth, vb->outheight, vb->rowbytes);
}

bool show_screen_maybe(int monid, bool)
{
    show_screen(monid, 0);
    return true;
}

int lockscr(struct vidbuffer* vb, bool, bool)
{
    if (!vb || !vb->bufmem)
        return 0;
    vb->locked = true;
    return 1;
}

void unlockscr(struct vidbuffer* vb, int, int)
{
    if (vb)
        vb->locked = false;
}

//----------------------------------------------------------------------------------------------------------------------------------
// window / display queries: one fixed "window"
//----------------------------------------------------------------------------------------------------------------------------------
int isfullscreen(void) { return 0; }
void toggle_fullscreen(int, int) {}
bool toggle_rtg(int, int) { return false; }
void close_rtg(int, bool) {}
void toggle_mousegrab(void) {}
void setmouseactivexy(int, int, int, int) {}
void setmouseactive(int, int) {}
bool ismouseactive(void) { return true; }

void desktop_coords(int, int* dw, int* dh, int* x, int* y, int* w, int* h)
{
    *dw = 1920; *dh = 1080;
    *x = 0; *y = 0;
    *w = 1920; *h = 1080;
}

bool vsync_switchmode(int, int) { return false; }
void vsync_clear(void) {}
int vsync_isdone(frame_time_t*) { return 1; }
void doflashscreen(void) {}
void updatedisplayarea(int) {}
void flush_line(struct vidbuffer*, int) {}
void flush_block(struct vidbuffer*, int, int) {}
void flush_screen(struct vidbuffer*, int, int) {}
void flush_clear_screen(struct vidbuffer*) {}
bool target_graphics_buffer_update(int, bool) { return true; }
float target_adjust_vblank_hz(int, float hz) { return hz; }
int target_get_display_scanline(int) { return -1; }
float target_getcurrentvblankrate(int) { return 50.0f; }
int target_get_display(const TCHAR*) { return 0; }
const TCHAR* target_get_display_name(int, bool) { return _T("MadUAE"); }
int debuggable(void) { return 1; }
void refreshtitle(void) {}

void getgfxoffset(int, float* dxp, float* dyp, float* mxp, float* myp)
{
    if (dxp) *dxp = 0;
    if (dyp) *dyp = 0;
    if (mxp) *mxp = 1.0f;
    if (myp) *myp = 1.0f;
}

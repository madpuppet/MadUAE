#pragma once
//==================================================================================================================================
// Bridge between the embedded WinUAE core (UAE.lib, see WinUAE/od-mad/maduae.h) and the MadUAE UI. Modelled on Mad64U's
// ViceBridge:
//
//  - the core runs on its own thread (Start). Every maduae_* call has to happen on that thread, so the UI queues work with
//    SendToEmu() and the core runs it from maduae_host_vsync() (once per frame) or while stopped in the debugger.
//  - the core posts work back to the UI with SendToUI(); the UI runs it from ExecuteUICmds() in its main loop.
//  - finished frames are copied into a queue the UI pops (only the newest frame is kept).
//  - debugging: breakpoints, pause and single step use the core's per instruction debug hook (maduae_host_debug_hook). While
//    stopped the emulator thread sits in that hook processing queued commands until Continue / SingleStep.
//  - CPU state, memory and disassembly are captured on the emulator thread into snapshots the UI windows read.
//==================================================================================================================================
#include <deque>
#include <atomic>
#include <mutex>
#include <vector>
#include <map>
#include <string>
#include <functional>
#include "Singleton.h"
#include "../WinUAE/od-mad/maduae.h"

struct UaeFrame
{
    u32* m_pixels = nullptr;    // 0xAARRGGBB, m_width * m_height, owned by whoever popped the frame (delete[])
    int m_width = 0;
    int m_height = 0;
};

struct UaeState
{
    maduae_cpu_state m_cpu = {};
    int m_vpos = 0;             // beam position when the state was captured
    int m_hpos = 0;
    int m_frameLines = 0;
    int m_beamX = 0;            // where the beam position shows in the frame: the pixels one colour clock covers
    int m_beamY = 0;
    int m_beamW = 0;
    int m_beamH = 0;
    u64 m_frame = 0;            // frames emulated
    u32 m_cop1lc = 0;           // copper list pointers
    u32 m_cop2lc = 0;
    u32 m_copIp = 0;            // where the copper is fetching from
    u32 m_copAddr = 0;          // the copper instruction run last (copper hook armed), 0 = none yet
    int m_copHpos = 0;          // and the beam when it ran
    int m_copVpos = 0;
    bool m_copStopped = false;  // the emulator stopped on that copper instruction (breakpoint or copper step)
    bool m_valid = false;       // false until the core has run
};

// the drives as the core has them (captured every frame and when the emulator stops); their activity is read straight from
// the core (GetDriveActivity)
struct UaeDrives
{
    maduae_floppy_state m_floppy[MADUAE_FLOPPY_UNITS] = {};
    maduae_hd_config m_hd[MADUAE_HD_UNITS] = {};
    bool m_hdMounted[MADUAE_HD_UNITS] = {};
    u32 m_frame = 0;            // the core's frame counter, the clock the activity is stamped with
    bool m_valid = false;
};

// the display registers and the blitter (captured every frame and when the emulator stops)
struct UaeGraphics
{
    maduae_gfx_state m_gfx = {};
    maduae_blitter_state m_blitter = {};
    int m_blitStopped = 0;      // the emulator stopped at a blit: 1 its start, 2 its end (BlitStep), 0 not
    bool m_valid = false;
};

// Paula's audio channels and the scope samples (captured every frame and when the emulator stops)
struct UaeAudio
{
    maduae_audio_state m_audio = {};
    u64 m_frame = 0;
    bool m_valid = false;
};

struct UaeDisasmLine
{
    u32 m_addr;
    std::string m_text;
};

// a block of Amiga memory (or disassembly) a window wants to see; re-captured every frame and whenever the emulator stops
struct UaeWatch
{
    u32 m_addr = 0;
    u32 m_length = 0;           // bytes to capture
    int m_disasmLines = 0;      // instructions to disassemble from m_addr
    u32 m_version = 0;
    std::vector<u8> m_memory;
    std::vector<UaeDisasmLine> m_disasm;
};

// RAM or ROM in the Amiga's address space (maduae_memory_regions)
struct UaeMemRegion
{
    u32 m_start = 0;
    u32 m_size = 0;
    int m_flags = 0;            // MADUAE_MEM_RAM / ROM / CHIP
    std::string m_name;
    bool operator==(const UaeMemRegion&) const = default;
};

// a program built from MadUAE's templates reported where it was loaded (support/crt0_*.asm writes MADUAE_NOTIFY_MAGIC and
// the address of its "MDBG" block to $DFF1FE). Captured on the emulator thread while it holds the program at that point.
struct UaeProgramInfo
{
    u32 m_infoAddr = 0;
    std::vector<u32> m_sections;        // runtime address of each section marker (__mdbg_text, __mdbg_data, ...)
    std::vector<u8> m_textBytes;        // the first bytes at the text marker, to check the program is the one we built
};

// a run of code from one source line: the emulator's source line stepping looks the PC up in these
struct UaeLineRange
{
    u32 m_start = 0;
    u32 m_end = 0;              // exclusive
    int m_key = 0;              // the file and line, never 0
};

// a hard drive: an HDF image, or a host folder mounted as an Amiga volume
struct UaeHardDrive
{
    bool m_folder = false;
    std::string m_path;         // empty = no drive
};

struct UaeBreakpoint
{
    int m_id = 0;
    u32 m_addr = 0;
    int m_fileID = 0;
    int m_lineID = 0;
    bool m_once = false;
};

class UaeBridge : public Singleton<UaeBridge>
{
public:
    using Cmd = std::function<void()>;

    // start the core on its own thread. args are WinUAE command line arguments (without the program name), e.g.
    // { "-s", "kickstart_rom_file=c:\\roms\\kick13.rom", "-s", "floppy0=game.adf" }
    void Start(const std::vector<std::string>& args);
    bool IsRunning() { return m_running; }
    void Quit();

    // queue work for the emulator thread / the UI thread
    void SendToEmu(Cmd cmd);
    void SendToUI(Cmd cmd);
    void ExecuteEmuCmds();      // emulator thread
    void ExecuteUICmds();       // UI thread

    bool PopFrame(UaeFrame& frame);

    // machine control
    void Reset(bool hard);
    void InsertDisk(int drive, const std::string& path);
    // DH0, DH1... in order (empty paths are skipped). Takes effect at the next hard reset.
    void SetHardDrives(const std::vector<UaeHardDrive>& drives);
    void SetOption(const std::string& option);      // WinUAE config line, e.g. "chipset=aga"
    void SetWarp(bool enable);
    void SetVolume(int percent);

    // debugger
    void Pause();
    void Continue();
    void SingleStep();
    void MultiStep();           // 64 instructions
    bool HasStopped() { return m_stopped; }
    int SetBreakpoint(int fileID, int lineID, u32 addr, bool oneShot);
    // copper debugging: breakpoints on copper instructions (the address of the first word), stepping one copper
    // instruction. A copper view keeps the copper hook armed so the state says which instruction the copper is on.
    void SetCopperBreakpoint(u32 addr, bool set);
    void CopperStep();
    // run until the beam gets to the next colour clock / the same position on the next line / in the next frame
    // (MADUAE_BEAM_NEXT_*)
    void BeamStep(int mode);
    // run until the next blit starts (end false) / the running or next blit finishes (end true)
    void BlitStep(bool end);
    // a breakpoint on blits starting: the emulator stops each time one starts (Continue runs on to the next)
    void SetBlitBreakpoint(bool on);
    void AddCopperView();
    void RemoveCopperView();
    void ClearBreakpoint(int breakpointID);
    void SetActiveFileID(int fileID) { m_activeFileID = fileID; }
    int GetActiveFileID() { return m_activeFileID; }
    int GetActiveLine() { return m_activeLine; }        // the source line (1 based) the emulator stopped on, 0 = none

    // source line stepping. The map is the running program's line table (sorted by start). StepLine runs until the CPU
    // reaches another source line of the program; 'over' runs the calls the line makes, rather than stopping in them.
    void SetLineMap(std::vector<UaeLineRange> map);
    void StepLine(bool over);

    UaeState GetState();
    UaeDrives GetDrives();
    UaeGraphics GetGraphics();
    void GetAudio(UaeAudio& out);
    void SetAudioMask(int mask);        // bit n set: audio channel n is heard
    void GetDriveActivity(int unit, maduae_drive_activity& out) { maduae_get_drive_activity(unit, &out); }
    void ClearDriveActivity() { maduae_clear_drive_activity(); }

    // memory / disassembly watches: a window registers one and reads it back. Returns the watch id.
    int AddWatch();
    void RemoveWatch(int id);
    void SetWatch(int id, u32 addr, u32 length, int disasmLines);
    // copy the watch out if it changed since 'version'. Returns true if 'out' was updated.
    bool GetWatch(int id, UaeWatch& out, u32& version);
    // the memory map, captured with the watches while any exist; false (and out untouched) if version is current
    bool GetMemoryRegions(std::vector<UaeMemRegion>& out, u32& version);

    // input (UI thread). Keys are raw Amiga keycodes (see AmigaKeyFromScancode)
    void Key(int amigaKeycode, bool pressed);
    void Joystick(int port, int bits);
    void Mouse(int dx, int dy, int buttons);
    bool HandleControllerEvent(SDL_Event* e);
    // host mouse -> Amiga mouse (game port 0). The emulator screen captures the mouse when clicked; while captured every
    // mouse event goes to the Amiga. Middle click / Ctrl+M / losing focus releases it. Returns true if the event was consumed.
    void CaptureMouse(SDL_Window* window);
    void ReleaseMouse();
    bool IsMouseCaptured() { return m_mouseWindow != nullptr; }
    bool HandleMouseEvent(SDL_Event* e);
    static int AmigaKeyFromScancode(SDL_Scancode sc);

    // emulator thread callbacks (from the maduae_host_* functions)
    void OnFrame(const uint32_t* pixels, int width, int height, int pitchBytes);
    void OnVsync();
    int OnDebugHook(u32 pc);
    void OnCopperHook(u32 addr, u16 w1, u16 w2, int hpos, int vpos);
    void OnBeamHook();
    void OnBlitHook(int end);
    void ResumeFromEmu(int steps);      // run on, stopping again after 'steps' instructions (0 = run free)
    void OnNotify(u32 infoAddr);

protected:
    void UpdateDebugHook();
    void UpdateCopperHook();
    void UpdateBlitHook();
    bool WantDebugHook() const;
    int LineKeyAt(u32 pc) const;
    bool LineStepDone(u32 pc);
    void Stop(u32 pc, const UaeBreakpoint* bp);
    void HoldForProgramInfo(u32 pc);    // stop quietly while the UI binds the program's debug info and breakpoints
    void WaitWhileStopped();
    void CaptureState();
    void CaptureWatches();

    std::atomic<bool> m_running{ false };
    std::atomic<bool> m_stopped{ false };
    int m_activeFileID = 0;
    int m_activeLine = 0;
    int m_nextBreakpointID = 1;
    int m_nextWatchID = 1;

    std::mutex m_emuMutex;
    std::vector<Cmd> m_toEmu;
    std::mutex m_uiMutex;
    std::vector<Cmd> m_toUI;

    std::mutex m_frameMutex;
    UaeFrame m_frame;           // newest frame not yet popped

    std::mutex m_stateMutex;
    UaeState m_state;
    UaeDrives m_drives;
    UaeGraphics m_graphics;
    UaeAudio m_audio;

    std::mutex m_watchMutex;
    std::map<int, UaeWatch> m_watches;
    std::vector<UaeMemRegion> m_memRegions;
    u32 m_memRegionsVersion = 0;

    // emulator thread only
    std::vector<UaeBreakpoint> m_breakpoints;
    bool m_pauseRequested = false;
    int m_stepsLeft = 0;        // instructions to run before stopping again, 0 = run free
    std::vector<UaeLineRange> m_lineMap;
    int m_lineStep = 0;         // 1 = stepping into, 2 = stepping over, 0 = not line stepping
    int m_lineStepKey = 0;      // the line the step started on
    u32 m_lineStepSP = 0;       // a7 when it started
    u16 m_lineStepS = 0;        // and the supervisor bit
    bool m_hookArmed = false;
    std::vector<u32> m_copperBreakpoints;
    bool m_copperStep = false;
    int m_copperViews = 0;
    bool m_copperHookArmed = false;
    u32 m_copAddr = 0;
    int m_copHpos = 0;
    int m_copVpos = 0;
    bool m_copStopped = false;
    int m_blitStep = 0;         // BlitStep: 1 stop at the next blit start, 2 at the next blit end
    int m_blitStopped = 0;
    bool m_blitBreak = false;   // SetBlitBreakpoint (emulator thread)
    bool m_notifyPending = false;
    u32 m_notifyAddr = 0;
    u64 m_frameCount = 0;
    bool m_capturingScreen = false;     // OnFrame is the frame drawn so far (a stop), not a new frame

    // gamepads -> Amiga joystick port (port 1)
    std::vector<SDL_Gamepad*> m_gamepads;
    int m_sentJoystick = 0;

    SDL_Window* m_mouseWindow = nullptr;
    int m_mouseButtons = 0;
};

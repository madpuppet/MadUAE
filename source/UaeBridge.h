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
    u64 m_frame = 0;            // frames emulated
    bool m_valid = false;       // false until the core has run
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
    void ClearBreakpoint(int breakpointID);
    void SetActiveFileID(int fileID) { m_activeFileID = fileID; }
    int GetActiveFileID() { return m_activeFileID; }

    UaeState GetState();

    // memory / disassembly watches: a window registers one and reads it back. Returns the watch id.
    int AddWatch();
    void RemoveWatch(int id);
    void SetWatch(int id, u32 addr, u32 length, int disasmLines);
    // copy the watch out if it changed since 'version'. Returns true if 'out' was updated.
    bool GetWatch(int id, UaeWatch& out, u32& version);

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
    void ResumeFromEmu(int steps);      // run on, stopping again after 'steps' instructions (0 = run free)

protected:
    void UpdateDebugHook();
    void Stop(u32 pc, const UaeBreakpoint* bp);
    void CaptureState();
    void CaptureWatches();

    std::atomic<bool> m_running{ false };
    std::atomic<bool> m_stopped{ false };
    int m_activeFileID = 0;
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

    std::mutex m_watchMutex;
    std::map<int, UaeWatch> m_watches;

    // emulator thread only
    std::vector<UaeBreakpoint> m_breakpoints;
    bool m_pauseRequested = false;
    int m_stepsLeft = 0;        // instructions to run before stopping again, 0 = run free
    bool m_hookArmed = false;
    u64 m_frameCount = 0;

    // gamepads -> Amiga joystick port (port 1)
    std::vector<SDL_Gamepad*> m_gamepads;
    int m_sentJoystick = 0;

    SDL_Window* m_mouseWindow = nullptr;
    int m_mouseButtons = 0;
};

#include "common.h"
#include "UaeBridge.h"
#include "WindowManager.h"
#include "WindowLayout.h"
#include "WindowTree.h"
#include "SourceFileManager.h"
#include "LogManager.h"
#include <thread>
#include <algorithm>

//==================================================================================================================================
// core -> host callbacks (emulator thread)
//==================================================================================================================================
extern "C" void maduae_host_frame(const uint32_t* pixels, int width, int height, int pitchBytes)
{
    UaeBridge::Instance().OnFrame(pixels, width, height, pitchBytes);
}

extern "C" void maduae_host_vsync(void)
{
    UaeBridge::Instance().OnVsync();
}

extern "C" int maduae_host_debug_hook(uint32_t pc)
{
    return UaeBridge::Instance().OnDebugHook(pc);
}

extern "C" void maduae_host_copper_hook(uint32_t addr, uint16_t w1, uint16_t w2, int hpos, int vpos)
{
    UaeBridge::Instance().OnCopperHook(addr, w1, w2, hpos, vpos);
}

extern "C" void maduae_host_beam_hook(void)
{
    UaeBridge::Instance().OnBeamHook();
}

extern "C" void maduae_host_blit_hook(int end)
{
    UaeBridge::Instance().OnBlitHook(end);
}

extern "C" void maduae_host_notify(uint32_t addr)
{
    UaeBridge::Instance().OnNotify(addr);
}

// WinUAE logs a lot (every config line, every chipset mode change), so it goes to its own file rather than the Debug
// Output window
extern "C" void maduae_host_log(const char* text)
{
    static FILE* s_log = fopen("uae_log.txt", "w");
    if (s_log)
    {
        fputs(text, s_log);
        fflush(s_log);
    }
#if defined(_WIN64)
    OutputDebugStringA(text);
#endif
}

//==================================================================================================================================
// start / quit
//==================================================================================================================================
void UaeBridge::Start(const std::vector<std::string>& args)
{
    if (m_running)
        return;
    m_running = true;

    auto emulator = [this, args]()
        {
            std::vector<const char*> argv;
            argv.push_back("maduae.exe");
            for (auto& a : args)
                argv.push_back(a.c_str());
            maduae_main((int)argv.size(), argv.data());
            m_running = false;
            Log(LogGroup::System, "Emulator stopped\n");
        };
    std::thread(emulator).detach();
}

void UaeBridge::Quit()
{
    if (!m_running)
        return;
    SendToEmu([]() { maduae_quit(); });
    m_stopped = false;

    // give the core a moment to shut down (sound, threads) before the process exits
    for (int i = 0; i < 100 && m_running; i++)
        SDL_Delay(10);
}

//==================================================================================================================================
// command queues
//==================================================================================================================================
void UaeBridge::SendToEmu(Cmd cmd)
{
    std::lock_guard lock(m_emuMutex);
    m_toEmu.push_back(std::move(cmd));
}

void UaeBridge::SendToUI(Cmd cmd)
{
    std::lock_guard lock(m_uiMutex);
    m_toUI.push_back(std::move(cmd));
}

void UaeBridge::ExecuteEmuCmds()
{
    std::vector<Cmd> run;
    {
        std::lock_guard lock(m_emuMutex);
        run.swap(m_toEmu);
    }
    for (auto& cmd : run)
        cmd();
}

void UaeBridge::ExecuteUICmds()
{
    std::vector<Cmd> run;
    {
        std::lock_guard lock(m_uiMutex);
        run.swap(m_toUI);
    }
    for (auto& cmd : run)
        cmd();
}

//==================================================================================================================================
// frames
//==================================================================================================================================
void UaeBridge::OnFrame(const uint32_t* pixels, int width, int height, int pitchBytes)
{
    if (!m_capturingScreen)
        m_frameCount++;

    u32* copy = new u32[width * height];
    for (int y = 0; y < height; y++)
        memcpy(copy + y * width, (const u8*)pixels + (size_t)y * pitchBytes, width * 4);

    std::lock_guard lock(m_frameMutex);
    delete[] m_frame.m_pixels;      // the UI didn't take the previous one: drop it
    m_frame.m_pixels = copy;
    m_frame.m_width = width;
    m_frame.m_height = height;
}

bool UaeBridge::PopFrame(UaeFrame& frame)
{
    std::lock_guard lock(m_frameMutex);
    if (!m_frame.m_pixels)
        return false;
    frame = m_frame;
    m_frame = UaeFrame();
    return true;
}

void UaeBridge::OnVsync()
{
    ExecuteEmuCmds();
    CaptureState();
    CaptureWatches();
}

//==================================================================================================================================
// machine control
//==================================================================================================================================
void UaeBridge::Reset(bool hard)
{
    SendToEmu([hard]() { maduae_reset(hard ? 1 : 0); });
    Continue();
}

void UaeBridge::InsertDisk(int drive, const std::string& path)
{
    SendToEmu([drive, path]() { maduae_insert_disk(drive, path.c_str()); });
}

void UaeBridge::SetHardDrives(const std::vector<UaeHardDrive>& drives)
{
    // before Start the core isn't running yet: it queues them for the first boot; after, the emulator thread changes
    // them for the next hard reset
    auto set = [drives]()
        {
            maduae_clear_drives();
            for (size_t i = 0; i < drives.size(); i++)
            {
                auto& d = drives[i];
                if (d.m_path.empty())
                    continue;
                // a folder's volume is named after it ("Work" for C:\Amiga\Work)
                std::string device = std::format("DH{}", i);
                std::string volume = std::filesystem::path(d.m_path).lexically_normal().filename().string();
                if (volume.empty())
                    volume = device;
                // DH0 boots before DH1 (floppies, bootpri 5, still boot first)
                maduae_add_drive(d.m_folder ? MADUAE_DRIVE_FOLDER : MADUAE_DRIVE_HDF, d.m_path.c_str(), device.c_str(), volume.c_str(), 0, -(int)i);
            }
        };
    if (m_running)
        SendToEmu(set);
    else
        set();
}

void UaeBridge::SetOption(const std::string& option)
{
    SendToEmu([option]()
        {
            if (!maduae_set_option(option.c_str()))
                maduae_host_log(std::format("MadUAE: unknown option '{}'\n", option).c_str());
        });
}

void UaeBridge::SetWarp(bool enable)
{
    SendToEmu([enable]() { maduae_set_warp(enable); });
}

void UaeBridge::SetVolume(int percent)
{
    SendToEmu([percent]() { maduae_set_volume(percent); });
}

//==================================================================================================================================
// debugger
//==================================================================================================================================

// the debug hook costs speed, so it is only armed while something needs it
bool UaeBridge::WantDebugHook() const
{
    return !m_breakpoints.empty() || m_pauseRequested || m_stepsLeft > 0 || m_lineStep != 0 || m_notifyPending;
}

void UaeBridge::UpdateDebugHook()
{
    bool want = WantDebugHook();
    if (want || m_hookArmed)
        maduae_set_debug_hook(want ? 1 : 0);
    m_hookArmed = want;
}

void UaeBridge::Pause()
{
    SendToEmu([this]()
        {
            if (!m_stopped)
            {
                m_pauseRequested = true;
                UpdateDebugHook();
            }
        });
}

void UaeBridge::Continue()
{
    SendToEmu([this]() { ResumeFromEmu(0); });
}

void UaeBridge::SingleStep()
{
    SendToEmu([this]() { ResumeFromEmu(1); });
}

void UaeBridge::MultiStep()
{
    SendToEmu([this]() { ResumeFromEmu(64); });
}

void UaeBridge::SetLineMap(std::vector<UaeLineRange> map)
{
    SendToEmu([this, map = std::move(map)]() mutable { m_lineMap = std::move(map); });
}

void UaeBridge::StepLine(bool over)
{
    SendToEmu([this, over]()
        {
            if (!m_stopped)
                return;
            maduae_cpu_state cpu;
            maduae_get_cpu_state(&cpu);
            int key = LineKeyAt(cpu.pc);
            ResumeFromEmu(key ? 0 : 1);         // not on a source line (in ROM, say): one instruction
            if (key)
            {
                m_lineStepKey = key;
                m_lineStepSP = cpu.a[7];
                m_lineStepS = cpu.sr & 0x2000;
                m_lineStep = over ? 2 : 1;
                UpdateDebugHook();
            }
        });
}

int UaeBridge::LineKeyAt(u32 pc) const
{
    auto it = std::upper_bound(m_lineMap.begin(), m_lineMap.end(), pc, [](u32 a, const UaeLineRange& r) { return a < r.m_start; });
    if (it == m_lineMap.begin())
        return 0;
    --it;
    return pc < it->m_end ? it->m_key : 0;
}

// is the line step over at pc (the next instruction to run)?
bool UaeBridge::LineStepDone(u32 pc)
{
    maduae_cpu_state cpu;
    maduae_get_cpu_state(&cpu);
    if ((cpu.sr & 0x2000) != m_lineStepS)
        return false;               // an interrupt or a trap is running: wait until it returns
    int key = LineKeyAt(pc);
    if (key == 0)
        return false;               // in code with no source (ROM, the OS): run on until the program comes back
    if (m_lineStep == 2 && cpu.a[7] < m_lineStepSP)
        return false;               // inside a call the line made
    return key != m_lineStepKey;
}

int UaeBridge::SetBreakpoint(int fileID, int lineID, u32 addr, bool oneShot)
{
    UaeBreakpoint bp;
    bp.m_id = m_nextBreakpointID++;
    bp.m_addr = addr;
    bp.m_fileID = fileID;
    bp.m_lineID = lineID;
    bp.m_once = oneShot;
    SendToEmu([this, bp]()
        {
            m_breakpoints.push_back(bp);
            UpdateDebugHook();
        });
    return bp.m_id;
}

void UaeBridge::ClearBreakpoint(int breakpointID)
{
    SendToEmu([this, breakpointID]()
        {
            std::erase_if(m_breakpoints, [breakpointID](const UaeBreakpoint& bp) { return bp.m_id == breakpointID; });
            UpdateDebugHook();
        });
}

// called before every instruction while the hook is armed
int UaeBridge::OnDebugHook(u32 pc)
{
    if (m_notifyPending)
    {
        m_notifyPending = false;
        HoldForProgramInfo(pc);
    }

    // breakpoints stop a step too (one inside a function a step over runs)
    UaeBreakpoint hit;
    bool hitBreakpoint = false;
    for (auto& bp : m_breakpoints)
    {
        if (bp.m_addr == pc)
        {
            hit = bp;
            hitBreakpoint = true;
            break;
        }
    }

    bool stop = hitBreakpoint || m_pauseRequested;
    if (m_lineStep)
        stop = stop || LineStepDone(pc);
    else if (m_stepsLeft > 0)
        stop = --m_stepsLeft == 0 || stop;
    if (stop)
    {
        m_stepsLeft = 0;
        m_lineStep = 0;
        Stop(pc, hitBreakpoint ? &hit : nullptr);
    }

    bool want = WantDebugHook();
    m_hookArmed = want;
    return want ? 1 : 0;
}

//==================================================================================================================================
// copper debugger
//==================================================================================================================================
void UaeBridge::UpdateCopperHook()
{
    bool want = m_copperViews > 0 || m_copperStep || !m_copperBreakpoints.empty();
    if (want != m_copperHookArmed)
        maduae_set_copper_hook(want ? 1 : 0);
    m_copperHookArmed = want;
}

void UaeBridge::SetCopperBreakpoint(u32 addr, bool set)
{
    SendToEmu([this, addr, set]()
        {
            std::erase(m_copperBreakpoints, addr);
            if (set)
                m_copperBreakpoints.push_back(addr);
            UpdateCopperHook();
        });
}

// run (or stop running) until the copper has run one more instruction
void UaeBridge::CopperStep()
{
    SendToEmu([this]()
        {
            ResumeFromEmu(0);
            m_copperStep = true;
            UpdateCopperHook();
        });
}

void UaeBridge::AddCopperView()
{
    SendToEmu([this]() { m_copperViews++; UpdateCopperHook(); });
}

void UaeBridge::RemoveCopperView()
{
    SendToEmu([this]() { m_copperViews--; UpdateCopperHook(); });
}

// called for each copper instruction while the copper hook is armed (the chipset is mid cycle: Stop holds it there)
void UaeBridge::OnCopperHook(u32 addr, u16 w1, u16 w2, int hpos, int vpos)
{
    (void)w1;
    (void)w2;
    // the core can report an instruction twice (when it loads and when it finishes)
    if (addr == m_copAddr && vpos == m_copVpos)
        return;
    m_copAddr = addr;
    m_copHpos = hpos;
    m_copVpos = vpos;

    bool stop = m_copperStep || std::find(m_copperBreakpoints.begin(), m_copperBreakpoints.end(), addr) != m_copperBreakpoints.end();
    if (!stop)
        return;
    m_copperStep = false;
    UpdateCopperHook();
    maduae_cpu_state cpu;
    maduae_get_cpu_state(&cpu);
    m_copStopped = true;
    Stop(cpu.pc, nullptr);
    m_copStopped = false;
}

void UaeBridge::BlitStep(bool end)
{
    SendToEmu([this, end]()
        {
            ResumeFromEmu(0);
            m_blitStep = end ? 2 : 1;
            UpdateBlitHook();
        });
}

void UaeBridge::SetBlitBreakpoint(bool on)
{
    SendToEmu([this, on]()
        {
            m_blitBreak = on;
            UpdateBlitHook();
        });
}

void UaeBridge::UpdateBlitHook()
{
    maduae_set_blit_hook(m_blitStep || m_blitBreak ? 1 : 0);
}

// a blit starting or finishing while BlitStep waits for one, or starting with the blit breakpoint set (the chipset is
// mid cycle: Stop holds it there)
void UaeBridge::OnBlitHook(int end)
{
    bool stepDone = m_blitStep == (end ? 2 : 1);
    if (!stepDone && !(m_blitBreak && !end))
        return;
    m_blitStep = 0;
    UpdateBlitHook();
    maduae_cpu_state cpu;
    maduae_get_cpu_state(&cpu);
    m_blitStopped = end ? 2 : 1;
    Stop(cpu.pc, nullptr);
    m_blitStopped = 0;
}

void UaeBridge::BeamStep(int mode)
{
    SendToEmu([this, mode]()
        {
            ResumeFromEmu(0);
            maduae_beam_break(mode);
        });
}

// the beam got where BeamStep asked (from the chipset's event loop)
void UaeBridge::OnBeamHook()
{
    maduae_cpu_state cpu;
    maduae_get_cpu_state(&cpu);
    Stop(cpu.pc, nullptr);
}

// hold the emulator at pc until the UI says Continue / SingleStep
void UaeBridge::Stop(u32 pc, const UaeBreakpoint* bp)
{
    m_pauseRequested = false;
    m_stopped = true;
    maduae_pause_sound(1);

    // one shot breakpoints (run to line) go as soon as anything stops the emulator here
    std::erase_if(m_breakpoints, [pc](const UaeBreakpoint& b) { return b.m_once && b.m_addr == pc; });

    CaptureState();
    CaptureWatches();

    // show the frame as far as it has been drawn
    m_capturingScreen = true;
    maduae_capture_screen();
    m_capturingScreen = false;

    int fileID = bp ? bp->m_fileID : 0;
    SendToUI([this, fileID, pc]()
        {
            // the source line the program stopped on (opening its file if need be), else the breakpoint's file
            auto& sfm = SourceFileManager::Instance();
            int line = 0;
            SourceFile* file = sfm.FindSourceLine(pc, line);
            if (!file)
                file = sfm.FindFileByID(fileID ? fileID : GetActiveFileID());
            if (file)
            {
                m_activeFileID = file->m_fileID;

                // bring its tab to the front
                WindowTree* tree = nullptr;
                WindowLayout* layout = nullptr;
                WindowBase* window = nullptr;
                if (WindowManager::Instance().FindWindowByFile(file, tree, layout, window) && layout && window)
                {
                    layout->ActivateWindow(window);
                    if (tree)
                        tree->m_dirty = true;
                }
            }
            m_activeLine = line;

            WindowMessageStruct msg;
            msg.m_type = WindowMessage::Window_BreakpointHit;
            msg.m_flags = WMF_EarlyOut | WMF_Window | WMF_TabActive;
            msg.m_sourceFile = file;
            if (msg.m_sourceFile)
                WindowManager::Instance().Message(msg);
        });

    WaitWhileStopped();
}

// called from inside the CPU's write to $DFF1FE: only note it, the debug hook acts before the next instruction
void UaeBridge::OnNotify(u32 infoAddr)
{
    m_notifyAddr = infoAddr;
    m_notifyPending = true;
    UpdateDebugHook();
}

void UaeBridge::HoldForProgramInfo(u32 pc)
{
    // the block: 'MDBG', version.w, count.w, count x section marker address (see support/crt0_*.asm)
    u8 head[8];
    maduae_read_memory(m_notifyAddr, head, sizeof head);
    u32 magic = ((u32)head[0] << 24) | ((u32)head[1] << 16) | ((u32)head[2] << 8) | head[3];
    int version = (head[4] << 8) | head[5];
    int count = (head[6] << 8) | head[7];
    if (magic != 0x4d444247 || version != 1 || count < 1 || count > 16)
    {
        Log(LogGroup::Build, "Ignored a program notify at ${:08x}: no MDBG block there\n", m_notifyAddr);
        return;
    }

    UaeProgramInfo info;
    info.m_infoAddr = m_notifyAddr;
    std::vector<u8> table(count * 4);
    maduae_read_memory(m_notifyAddr + 8, table.data(), (u32)table.size());
    for (int i = 0; i < count; i++)
        info.m_sections.push_back(((u32)table[i * 4] << 24) | ((u32)table[i * 4 + 1] << 16) | ((u32)table[i * 4 + 2] << 8) | table[i * 4 + 3]);
    info.m_textBytes.resize(256);
    maduae_read_memory(info.m_sections[0], info.m_textBytes.data(), (u32)info.m_textBytes.size());

    // stop without telling the windows (it isn't a breakpoint): the UI binds the debug info, sets the breakpoints at their
    // runtime addresses and continues, so a breakpoint on the program's first line still hits
    m_pauseRequested = false;
    m_stopped = true;
    maduae_pause_sound(1);
    CaptureState();
    SendToUI([info]() { SourceFileManager::Instance().OnProgramLoaded(info); });
    WaitWhileStopped();
    (void)pc;
}

void UaeBridge::WaitWhileStopped()
{
    while (m_stopped)
    {
        SDL_Delay(1);
        bool any;
        {
            std::lock_guard lock(m_emuMutex);
            any = !m_toEmu.empty();
        }
        if (any)
        {
            ExecuteEmuCmds();
            // windows may have moved their watches, or memory was changed
            CaptureWatches();
        }
    }

    maduae_pause_sound(0);
}

void UaeBridge::ResumeFromEmu(int steps)
{
    maduae_beam_break(MADUAE_BEAM_CANCEL);
    if (m_blitStep)
    {
        m_blitStep = 0;
        UpdateBlitHook();
    }
    if (m_copperStep)
    {
        m_copperStep = false;
        UpdateCopperHook();
    }
    m_stepsLeft = steps;
    m_lineStep = 0;
    m_pauseRequested = false;
    m_stopped = false;
    UpdateDebugHook();
}

//==================================================================================================================================
// state snapshots
//==================================================================================================================================
void UaeBridge::CaptureState()
{
    UaeState s;
    maduae_get_cpu_state(&s.m_cpu);
    maduae_get_beam(&s.m_vpos, &s.m_hpos, &s.m_frameLines);
    maduae_beam_to_pixel(s.m_hpos, s.m_vpos, &s.m_beamX, &s.m_beamY, &s.m_beamW, &s.m_beamH);
    s.m_frame = m_frameCount;
    maduae_get_copper_state(&s.m_cop1lc, &s.m_cop2lc, &s.m_copIp);
    s.m_copAddr = m_copperHookArmed ? m_copAddr : 0;
    s.m_copHpos = m_copHpos;
    s.m_copVpos = m_copVpos;
    s.m_copStopped = m_copStopped;
    s.m_valid = true;

    UaeDrives d;
    for (int i = 0; i < MADUAE_FLOPPY_UNITS; i++)
        maduae_get_floppy_state(i, &d.m_floppy[i]);
    for (int i = 0; i < MADUAE_HD_UNITS; i++)
        d.m_hdMounted[i] = maduae_get_hd_config(i, &d.m_hd[i]) != 0;
    d.m_frame = maduae_frame_counter();
    d.m_valid = true;

    UaeGraphics g;
    maduae_get_gfx_state(&g.m_gfx);
    maduae_get_blitter_state(&g.m_blitter);
    g.m_blitStopped = m_blitStopped;
    g.m_valid = true;

    std::lock_guard lock(m_stateMutex);
    m_state = s;
    m_drives = d;
    m_graphics = g;
    maduae_get_audio_state(&m_audio.m_audio);
    m_audio.m_frame = m_frameCount;
    m_audio.m_valid = true;
}

void UaeBridge::GetAudio(UaeAudio& out)
{
    std::lock_guard lock(m_stateMutex);
    out = m_audio;
}

void UaeBridge::SetAudioMask(int mask)
{
    SendToEmu([mask]() { maduae_set_audio_mask(mask); });
}

UaeState UaeBridge::GetState()
{
    std::lock_guard lock(m_stateMutex);
    return m_state;
}

UaeDrives UaeBridge::GetDrives()
{
    std::lock_guard lock(m_stateMutex);
    return m_drives;
}

UaeGraphics UaeBridge::GetGraphics()
{
    std::lock_guard lock(m_stateMutex);
    return m_graphics;
}

int UaeBridge::AddWatch()
{
    std::lock_guard lock(m_watchMutex);
    int id = m_nextWatchID++;
    m_watches[id] = UaeWatch();
    return id;
}

void UaeBridge::RemoveWatch(int id)
{
    std::lock_guard lock(m_watchMutex);
    m_watches.erase(id);
}

void UaeBridge::SetWatch(int id, u32 addr, u32 length, int disasmLines)
{
    std::lock_guard lock(m_watchMutex);
    auto it = m_watches.find(id);
    if (it == m_watches.end())
        return;
    auto& w = it->second;
    if (w.m_addr == addr && w.m_length == length && w.m_disasmLines == disasmLines)
        return;
    w.m_addr = addr;
    w.m_length = length;
    w.m_disasmLines = disasmLines;

    // while stopped the emulator thread only captures after a command: queue an empty one
    if (m_stopped)
        SendToEmu([]() {});
}

bool UaeBridge::GetWatch(int id, UaeWatch& out, u32& version)
{
    std::lock_guard lock(m_watchMutex);
    auto it = m_watches.find(id);
    if (it == m_watches.end() || it->second.m_version == version)
        return false;
    out = it->second;
    version = out.m_version;
    return true;
}

bool UaeBridge::GetMemoryRegions(std::vector<UaeMemRegion>& out, u32& version)
{
    std::lock_guard lock(m_watchMutex);
    if (m_memRegionsVersion == version)
        return false;
    out = m_memRegions;
    version = m_memRegionsVersion;
    return true;
}

void UaeBridge::CaptureWatches()
{
    // read the requests, capture without holding the lock, then store
    std::vector<std::pair<int, UaeWatch>> requests;
    {
        std::lock_guard lock(m_watchMutex);
        if (m_watches.empty())
            return;
        for (auto& [id, w] : m_watches)
        {
            UaeWatch r;
            r.m_addr = w.m_addr;
            r.m_length = w.m_length;
            r.m_disasmLines = w.m_disasmLines;
            requests.emplace_back(id, std::move(r));
        }
    }

    for (auto& [id, w] : requests)
    {
        if (w.m_length)
        {
            w.m_memory.resize(w.m_length);
            maduae_read_memory(w.m_addr, w.m_memory.data(), w.m_length);
        }
        u32 addr = w.m_addr;
        for (int i = 0; i < w.m_disasmLines; i++)
        {
            char text[256];
            u32 next = maduae_disassemble(addr, text, sizeof text);
            w.m_disasm.push_back({ addr, text });
            addr = next > addr ? next : addr + 2;
        }
    }

    // the memory map changes with the model, fast RAM and autoconfig at boot
    maduae_mem_region raw[32];
    int n = maduae_memory_regions(raw, (int)std::size(raw));
    std::vector<UaeMemRegion> regions;
    for (int i = 0; i < n; i++)
        regions.push_back({ raw[i].start, raw[i].size, raw[i].flags, raw[i].name });

    std::lock_guard lock(m_watchMutex);
    if (regions != m_memRegions)
    {
        std::string text = "MadUAE: memory map\n";
        for (auto& r : regions)
            text += std::format("  {:08x}-{:08x} {}{}{} {}\n", r.m_start, r.m_start + (r.m_size - 1), r.m_flags & MADUAE_MEM_RAM ? "RAM" : "", r.m_flags & MADUAE_MEM_ROM ? "ROM" : "", r.m_flags & MADUAE_MEM_CHIP ? " chip" : "", r.m_name);
        maduae_host_log(text.c_str());
        m_memRegions = std::move(regions);
        m_memRegionsVersion++;
    }
    for (auto& [id, w] : requests)
    {
        auto it = m_watches.find(id);
        if (it == m_watches.end())
            continue;
        auto& dst = it->second;
        // the window may have moved the watch while capturing: keep its new request
        if (dst.m_addr != w.m_addr || dst.m_length != w.m_length || dst.m_disasmLines != w.m_disasmLines)
            continue;
        if (dst.m_memory == w.m_memory && dst.m_disasm.size() == w.m_disasm.size() &&
            std::equal(dst.m_disasm.begin(), dst.m_disasm.end(), w.m_disasm.begin(),
                [](const UaeDisasmLine& a, const UaeDisasmLine& b) { return a.m_addr == b.m_addr && a.m_text == b.m_text; }))
            continue;
        dst.m_memory = std::move(w.m_memory);
        dst.m_disasm = std::move(w.m_disasm);
        dst.m_version++;
    }
}

//==================================================================================================================================
// input
//==================================================================================================================================
void UaeBridge::Key(int amigaKeycode, bool pressed)
{
    SendToEmu([amigaKeycode, pressed]() { maduae_key(amigaKeycode, pressed ? 1 : 0); });
}

void UaeBridge::Joystick(int port, int bits)
{
    SendToEmu([port, bits]() { maduae_joystick(port, bits); });
}

void UaeBridge::Mouse(int dx, int dy, int buttons)
{
    SendToEmu([dx, dy, buttons]() { maduae_mouse(dx, dy, buttons); });
}

// Amiga raw keycodes by PC key position (the Amiga keyboard layout is close to a US PC one)
int UaeBridge::AmigaKeyFromScancode(SDL_Scancode sc)
{
    switch (sc)
    {
        case SDL_SCANCODE_GRAVE: return 0x00;
        case SDL_SCANCODE_1: return 0x01;
        case SDL_SCANCODE_2: return 0x02;
        case SDL_SCANCODE_3: return 0x03;
        case SDL_SCANCODE_4: return 0x04;
        case SDL_SCANCODE_5: return 0x05;
        case SDL_SCANCODE_6: return 0x06;
        case SDL_SCANCODE_7: return 0x07;
        case SDL_SCANCODE_8: return 0x08;
        case SDL_SCANCODE_9: return 0x09;
        case SDL_SCANCODE_0: return 0x0a;
        case SDL_SCANCODE_MINUS: return 0x0b;
        case SDL_SCANCODE_EQUALS: return 0x0c;
        case SDL_SCANCODE_BACKSLASH: return 0x0d;
        case SDL_SCANCODE_KP_0: return 0x0f;

        case SDL_SCANCODE_Q: return 0x10;
        case SDL_SCANCODE_W: return 0x11;
        case SDL_SCANCODE_E: return 0x12;
        case SDL_SCANCODE_R: return 0x13;
        case SDL_SCANCODE_T: return 0x14;
        case SDL_SCANCODE_Y: return 0x15;
        case SDL_SCANCODE_U: return 0x16;
        case SDL_SCANCODE_I: return 0x17;
        case SDL_SCANCODE_O: return 0x18;
        case SDL_SCANCODE_P: return 0x19;
        case SDL_SCANCODE_LEFTBRACKET: return 0x1a;
        case SDL_SCANCODE_RIGHTBRACKET: return 0x1b;
        case SDL_SCANCODE_KP_1: return 0x1d;
        case SDL_SCANCODE_KP_2: return 0x1e;
        case SDL_SCANCODE_KP_3: return 0x1f;

        case SDL_SCANCODE_A: return 0x20;
        case SDL_SCANCODE_S: return 0x21;
        case SDL_SCANCODE_D: return 0x22;
        case SDL_SCANCODE_F: return 0x23;
        case SDL_SCANCODE_G: return 0x24;
        case SDL_SCANCODE_H: return 0x25;
        case SDL_SCANCODE_J: return 0x26;
        case SDL_SCANCODE_K: return 0x27;
        case SDL_SCANCODE_L: return 0x28;
        case SDL_SCANCODE_SEMICOLON: return 0x29;
        case SDL_SCANCODE_APOSTROPHE: return 0x2a;
        case SDL_SCANCODE_NONUSHASH: return 0x2b;
        case SDL_SCANCODE_KP_4: return 0x2d;
        case SDL_SCANCODE_KP_5: return 0x2e;
        case SDL_SCANCODE_KP_6: return 0x2f;

        case SDL_SCANCODE_NONUSBACKSLASH: return 0x30;
        case SDL_SCANCODE_Z: return 0x31;
        case SDL_SCANCODE_X: return 0x32;
        case SDL_SCANCODE_C: return 0x33;
        case SDL_SCANCODE_V: return 0x34;
        case SDL_SCANCODE_B: return 0x35;
        case SDL_SCANCODE_N: return 0x36;
        case SDL_SCANCODE_M: return 0x37;
        case SDL_SCANCODE_COMMA: return 0x38;
        case SDL_SCANCODE_PERIOD: return 0x39;
        case SDL_SCANCODE_SLASH: return 0x3a;
        case SDL_SCANCODE_KP_PERIOD: return 0x3c;
        case SDL_SCANCODE_KP_7: return 0x3d;
        case SDL_SCANCODE_KP_8: return 0x3e;
        case SDL_SCANCODE_KP_9: return 0x3f;

        case SDL_SCANCODE_SPACE: return 0x40;
        case SDL_SCANCODE_BACKSPACE: return 0x41;
        case SDL_SCANCODE_TAB: return 0x42;
        case SDL_SCANCODE_KP_ENTER: return 0x43;
        case SDL_SCANCODE_RETURN: return 0x44;
        case SDL_SCANCODE_ESCAPE: return 0x45;
        case SDL_SCANCODE_DELETE: return 0x46;
        case SDL_SCANCODE_KP_MINUS: return 0x4a;
        case SDL_SCANCODE_UP: return 0x4c;
        case SDL_SCANCODE_DOWN: return 0x4d;
        case SDL_SCANCODE_RIGHT: return 0x4e;
        case SDL_SCANCODE_LEFT: return 0x4f;
        case SDL_SCANCODE_F1: return 0x50;
        case SDL_SCANCODE_F2: return 0x51;
        case SDL_SCANCODE_F3: return 0x52;
        case SDL_SCANCODE_F4: return 0x53;
        case SDL_SCANCODE_F5: return 0x54;
        case SDL_SCANCODE_F6: return 0x55;
        case SDL_SCANCODE_F7: return 0x56;
        case SDL_SCANCODE_F8: return 0x57;
        case SDL_SCANCODE_F9: return 0x58;
        case SDL_SCANCODE_F10: return 0x59;
        case SDL_SCANCODE_NUMLOCKCLEAR: return 0x5a;    // keypad (
        case SDL_SCANCODE_SCROLLLOCK: return 0x5b;      // keypad )
        case SDL_SCANCODE_KP_DIVIDE: return 0x5c;
        case SDL_SCANCODE_KP_MULTIPLY: return 0x5d;
        case SDL_SCANCODE_KP_PLUS: return 0x5e;
        case SDL_SCANCODE_F11: return 0x5f;             // HELP
        case SDL_SCANCODE_HOME: return 0x5f;            // HELP

        case SDL_SCANCODE_LSHIFT: return 0x60;
        case SDL_SCANCODE_RSHIFT: return 0x61;
        case SDL_SCANCODE_CAPSLOCK: return 0x62;
        case SDL_SCANCODE_LCTRL: return 0x63;
        case SDL_SCANCODE_LALT: return 0x64;
        case SDL_SCANCODE_RALT: return 0x65;
        case SDL_SCANCODE_LGUI: return 0x66;            // left Amiga
        case SDL_SCANCODE_RGUI: return 0x67;            // right Amiga
        case SDL_SCANCODE_APPLICATION: return 0x67;     // right Amiga
        case SDL_SCANCODE_RCTRL: return 0x67;           // right Amiga (the Windows keys are often taken by the OS)
        default: return -1;
    }
}

// first gamepad (left stick / d-pad, A fire, B second button) -> Amiga joystick port (game port 1)
bool UaeBridge::HandleControllerEvent(SDL_Event* e)
{
    switch (e->type)
    {
        case SDL_EVENT_GAMEPAD_ADDED:
        {
            SDL_Gamepad* pad = SDL_OpenGamepad(e->gdevice.which);
            if (pad)
                m_gamepads.push_back(pad);
            return true;
        }
        case SDL_EVENT_GAMEPAD_REMOVED:
        {
            std::erase_if(m_gamepads, [e](SDL_Gamepad* pad)
                {
                    if (SDL_GetGamepadID(pad) != e->gdevice.which)
                        return false;
                    SDL_CloseGamepad(pad);
                    return true;
                });
            break;
        }
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            break;
        default:
            return false;
    }

    int bits = 0;
    if (!m_gamepads.empty())
    {
        SDL_Gamepad* pad = m_gamepads[0];
        const int dead = 12000;
        int x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
        int y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
        if (y < -dead || SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP)) bits |= 1;
        if (y > dead || SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) bits |= 2;
        if (x < -dead || SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) bits |= 4;
        if (x > dead || SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) bits |= 8;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH)) bits |= 16;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_EAST)) bits |= 32;
    }
    if (bits != m_sentJoystick)
    {
        m_sentJoystick = bits;
        Joystick(1, bits);
    }
    return true;
}

//==================================================================================================================================
// mouse
//==================================================================================================================================
void UaeBridge::CaptureMouse(SDL_Window* window)
{
    if (!window || m_mouseWindow == window)
        return;
    ReleaseMouse();
    if (!SDL_SetWindowRelativeMouseMode(window, true))
    {
        Log(LogGroup::System, "Mouse capture failed: {}\n", SDL_GetError());
        return;
    }
    m_mouseWindow = window;
    m_mouseButtons = 0;
}

void UaeBridge::ReleaseMouse()
{
    if (!m_mouseWindow)
        return;
    SDL_SetWindowRelativeMouseMode(m_mouseWindow, false);
    m_mouseWindow = nullptr;
    if (m_mouseButtons)
    {
        m_mouseButtons = 0;
        Mouse(0, 0, 0);
    }
}

bool UaeBridge::HandleMouseEvent(SDL_Event* e)
{
    if (!m_mouseWindow)
        return false;

    switch (e->type)
    {
        case SDL_EVENT_MOUSE_MOTION:
            if (e->motion.xrel != 0 || e->motion.yrel != 0)
                Mouse((int)e->motion.xrel, (int)e->motion.yrel, m_mouseButtons);
            return true;

        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
        {
            int bit = 0;
            if (e->button.button == SDL_BUTTON_LEFT)
                bit = 1;
            else if (e->button.button == SDL_BUTTON_RIGHT)
                bit = 2;
            else if (e->button.button == SDL_BUTTON_MIDDLE && e->button.down)
            {
                ReleaseMouse();
                return true;
            }
            if (bit)
            {
                m_mouseButtons = e->button.down ? (m_mouseButtons | bit) : (m_mouseButtons & ~bit);
                Mouse(0, 0, m_mouseButtons);
            }
            return true;
        }

        case SDL_EVENT_MOUSE_WHEEL:
            return true;

        case SDL_EVENT_WINDOW_FOCUS_LOST:
            if (SDL_GetWindowFromID(e->window.windowID) == m_mouseWindow)
                ReleaseMouse();
            return false;       // the window manager still wants to see it

        default:
            return false;
    }
}

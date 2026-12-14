# MadUAE

An editor/debugger IDE for Amiga development, built from the Mad64U app shell (C++20, SDL3) with the
[WinUAE](https://github.com/tonioni/WinUAE) emulation core embedded in place of VICE.

Status: early. The app boots the Amiga (built-in AROS ROM or your own Kickstart), shows the display, plays sound, takes
keyboard / mouse / gamepad input and has a 68k debugger (pause, step, breakpoints, registers, disassembly, memory view).
It builds C, C++ and 68000 assembler projects into bootable ADFs and debugs them at source level (see "Writing Amiga
programs").

## Installing a release

A GitHub release has two downloads:

* `MadUAE-<version>-windows-x64.zip`: the app. Unzip it anywhere.
* `MadUAE-toolchain-windows-x64.zip`: the compiler and assembler for Amiga projects (about 40 MB, 150 MB unpacked).
  Put it in the folder you unzipped MadUAE into, or the folder above it, and run `install.bat` there. That unpacks it
  to `tools\m68k-amiga-elf\` next to `MadUAE.exe`. Without the zip, `install.bat` downloads it from the latest
  release.

## Building

Requirements: Visual Studio 2026 (toolset v145) or Visual Studio 2022 (the projects switch to v143 there), with the C++
desktop workload. SDL3, SDL3_ttf and SDL3_image headers and
libraries are in `include/` and `lib/x64/` (copied from Mad64U).

* In Visual Studio: open `MadUAE.sln`, choose `Debug | x64`, build. The solution builds `WinUAE\UAE.vcxproj` (the core as
  a static library) first, then `MadUAE.vcxproj`.
* From a shell: `tools/build.sh` (finds MSBuild with vswhere, builds `MadUAE.sln` in Debug|x64). Pass a project to build
  only that, e.g. `tools/build.sh WinUAE/UAE.vcxproj`.

The post-build step copies the exe to `release\MadUAE_Debug.exe` (`release\MadUAE.exe` for Release). Run it from
`release\`: fonts and icons load from `release\data\`. `MadUAE.vcxproj.user` sets the debugger working directory to
`release\`.

The first core build takes several minutes (about 150 WinUAE source files, including the generated CPU emulators).

### GitHub Actions

* `.github/workflows/msbuild.yml` (each push to main, each pull request, each `v*` tag):
  1. builds `MadUAE.sln` Release|x64
  2. zips `release\` without the debug exe, logs and ROMs as `MadUAE-<ref>-windows-x64.zip`
  3. packages the toolchain with `tools\package_toolchain.ps1`
  4. uploads both zips as artifacts
  
  A `v*` tag also makes a GitHub release with both zips.
* `.github/workflows/release-existing.yml` (run by hand with a new tag): turns the latest successful main build's
  artifacts into a release, without building again.

`tools\package_toolchain.ps1` fetches the toolchain with `setup_toolchain.ps1` if it isn't already there. It leaves out
gdb, lto-dump and lto1, which MadUAE's build doesn't use, and adds a README with the source and licences. Then it writes
`MadUAE-toolchain-windows-x64.zip`, which holds one folder, `m68k-amiga-elf\`. `release\install.bat` expects that exact
name.

## Running

* **Amiga > Kickstart**: pick a Kickstart ROM file, or use the built-in AROS replacement ROM (the default; it boots few
  games). The file dialog always opens in `data\Roms` next to MadUAE.exe (`release\data\Roms` in a checkout, ignored by
  git), so keep your ROMs there. Kickstart ROMs are copyrighted and not included: use your own dump or Amiga Forever.
* **Amiga > DF0 / DF1 / DF2**: insert / eject an ADF (also ADZ, DMS, IPF, SCP...).
* **Amiga > DH0 / DH1**: mount a hard drive image (HDF, with or without an RDB) or a Windows folder as an Amiga drive,
  or remove it. The drives are remembered and mounted at start-up; changing one hard resets, since AmigaOS only finds
  drives at boot. DH0 boots first. An image with an RDB keeps its own partition names (MegaAGS.hdf mounts as DH0 and
  DH1), and WinUAE renames a clashing folder drive (to DH3, say). Images open read / write unless the file is read
  only. Hard drives need a real Kickstart (most images don't boot on the built-in AROS). MegaAGS boots on the A1200
  with Kickstart 3.1 and 8 MB of fast RAM.
* **Amiga > Slow RAM**: the model's own (512 KB on the A500, none on the others), none, 512 KB, 1 MB or 1.5 MB of
  "trapdoor" RAM at $C00000. It shares the chip bus, so it's as slow as chip RAM, but the custom chips can't use it.
  Some old games need it, a few crash with it. Changing it hard resets.
* **Amiga > Fast RAM**: none, 1, 2, 4 or 8 MB of Zorro II fast RAM on top of the model's own memory (every model's CPU
  can address it). Big hard drive installs and WHDLoad need it. Changing it hard resets.
* **Amiga > Model**: A500, A500+, A600, A1200, A4000 (WinUAE quickstart configurations). Changing it hard resets.
* **Amiga > Video Standard / Volume / Reset / Hard Reset**.
* **Windows > Emulator Screen**: the Amiga display. Keys go to the Amiga while it has focus (keys map by position: Home
  or F11 = HELP, Windows keys or right Ctrl = Amiga keys). Click the screen to give the mouse to the Amiga; middle click
  or Ctrl+M releases it. Ctrl+W toggles warp. The first gamepad drives the joystick port.
  Header buttons: run, pause, single step (Shift: 64 steps), zoom.
  While the emulator is stopped the screen shows the frame as far as it has been drawn (the lines below the beam are
  the previous frame's), and a yellow box marks the pixels the beam is drawing this colour clock, with a line across
  and down the screen through it. F10 then runs the beam to the next colour clock, Shift+F10 to the same position on
  the next line, Ctrl+F10 to the same position in the next frame (hold to repeat). While running, F10 is the Amiga's.
* **Windows > Disassembly**: registers plus a disassembly from the PC. Click a line to toggle a breakpoint. F11 steps.
* **Windows > Copper**: the copper list the copper is running (from COP1LC, or COP2LC while the copper is in that
  list), one instruction per row: address, the two words, and MOVE (with the register's name), WAIT or SKIP decoded. The
  instruction the copper ran last is highlighted, with the beam position it ran at. Click the gutter (or double click a
  row, or F9 on the selected row) to toggle a copper breakpoint: the emulator stops when the copper runs that
  instruction. F10 runs the copper one instruction (from stopped or running), F5 continues; Up / Down move the
  selection. While stopped the view follows the copper.
* **Windows > Blitter**: busy or idle, the latest blits (when, size, channels, minterm, destination, whether the CPU
  or the copper started it), and the selected blit decoded: channels, shifts, the minterm as a formula, fill or line
  mode (octant), size, masks, and each channel's start / current pointer, modulo and data register. Under that each
  channel's memory is drawn as a bitmap (A red, B green, C blue, D white; A's masked bits dim; a descending blit drawn
  as the memory lies). A cycle exact blit in progress tints the lines done and boxes the word being done. A line shows
  the bitplane around its start, the start pixel yellow.
  F10 runs to the next blit start, Shift+F10 to the next blit end (stopped at the start the sources are what will be
  blitted and D what is there before; at the end D is the result). F9 (or a click on the "break when a blit starts"
  row) toggles a breakpoint that stops the emulator each time a blit starts, until it is cleared or the window closed.
  F5 continues. Up / Down (or a click in the list)
  pick an older / newer blit, Home goes back to the latest. Running, the pictures show memory as it was at the last
  frame.
* **Windows > Display**: DMACON, BPLCON0-4, DIWSTRT / DIWSTOP (/ DIWHIGH), DDFSTRT / DDFSTOP, the modulos and FMODE,
  decoded, each with who wrote it last (the CPU's PC or the copper instruction); the bitplane pointers as set and where
  DMA is now.
* **Windows > Sprites**: each sprite's pointer (as set, and now), position and lines, and a picture of the first sprite
  in its list in its colours.
* **Windows > Sound**: Paula's four channels. The top line shows the clock (PAL / NTSC), the output rate, the audio DMA
  bits, the LED filter and ADKCON. Each channel shows:
  * what it is doing (idle, starting, or playing by DMA or by CPU writes to AUDxDAT), its interrupt, and a level meter.
  * LC, LEN, PER (as Hz and the nearest note, ProTracker octaves), VOL and DAT, each with who wrote it last. Players
    set LC / LEN for the next loop as soon as a sample starts, so LC also shows the sample actually playing and how far
    through it DMA is.
  * a scope of what the channel puts into the mix, lined up on a rising zero crossing.
  * the sample in memory with where DMA fetches next.
  1-4 (or a click on a channel's box) mute / unmute a channel. A muted channel's scope still moves; closing the window
  unmutes all four.
* **Windows > Drives**: DF0: (and DF1:-DF3: when connected) and the mounted drives HD0:, HD1: (more when mounted).
  A floppy shows its image (type, density, geometry, and for a plain ADF the volume name, file system and whether it
  boots), the motor, selection, ready, the head's cylinder and side and the AmigaDOS sector passing under it, disk DMA
  in progress (direction, pointer, words left, sync), a map of all tracks lit green when read and red when written
  (fading over 5 seconds, the head's track boxed), and the sectors of the track under the head that the last transfer
  covered. A hard drive shows its DOS device name, a hardfile's size and partitions (read from its RDB) or a folder's
  volume name, and boot priority. Every drive shows its read / write totals and its latest operations: floppy DMA by
  track and sectors, hardfile reads / writes by block (and partition), folder drive packets with the file they name.
  The light by each name is lit while the drive is busy. Delete clears the activity; ejecting or swapping a floppy
  clears that drive's.
* **Windows > Memory View**: the Amiga's memory as the core maps it now, one kind at a time: the Chip / Slow / Fast /
  ROM buttons in its header (or Tab / Shift+Tab) pick which. Each region of that kind gets a title row (name, address
  range, size), then its bytes with an ASCII column, refreshed every frame. A dim button means this configuration has
  none of that kind. The custom chip and CIA registers and unmapped space are never read (reading those registers has
  side effects). Page Up / Page Down, Home / End and the arrow keys scroll; Ctrl+Page Up / Ctrl+Page Down jump between
  regions. uae_log.txt lists the memory map
  whenever it changes.

Settings live in `%APPDATA%\Madpuppet\MadUAE\`. The core's log goes to `release\uae_log.txt`, and WinUAE's own data
folders (Roms, Configurations, ...) go in `release\uae\`.

## Writing Amiga programs

### The toolchain

MadUAE builds with GCC 15.2 for `m68k-amiga-elf` and vasm, taken from Bartman/Abyss's
[vscode-amiga-debug](https://github.com/BartmanAbyss/vscode-amiga-debug) (GPL-3.0). Releases ship it as a separate zip
that `install.bat` installs (see "Installing a release"). It isn't in the repository (about 150 MB). In a source
checkout, fetch it once:

```
powershell -File tools\setup_toolchain.ps1
```

That puts it in `tools\m68k-amiga-elf\` (ignored by git), with the AmigaOS NDK headers (`proto/`, `hardware/`, ...).
MadUAE looks for the toolchain in `tools\m68k-amiga-elf\` next to its exe first, then in the checkout's `tools\`.
There is no C library: the templates' `support/support.asm` provides the 32 bit multiply / divide helpers GCC calls and
`memcpy` / `memmove` / `memset` / `memcmp`.

### Projects

**File > New Amiga Project** copies a template from `release\data\templates\` into an empty folder you pick:

* **Demo / game (trackloader disk)**: takes the hardware over (`support/system.c`: `TakeSystem`, `FreeSystem`,
  `WaitVbl`, `MouseLeft`) and shows copper bars. Disk: `support/bootblock.asm` loads the program straight from the
  disk.
* **AmigaOS program (DOS disk)**: prints through dos.library. Disk: an OFS disk whose `s/startup-sequence` runs it.

A project is a folder with a `maduae.project` file (`name`, `disk = trackloader | dos`, `cflags`, `asmflags`). **Build** /
**Build and Run** (Build menu, or Ctrl+F5 in a source window) work from any file in the project folder or below it:

1. every `.c`, `.cpp`, `.s`, `.asm` file below the folder (not `obj/`, `out/` or dot folders) compiles to
   `obj/*.o`. A file is recompiled when it's older than its source, any header or `maduae.project`.
   GCC: `-m68000 -g -gdwarf-4 -ffreestanding -nostdlib -ffunction-sections -fdata-sections` (C++ also without
   exceptions, RTTI and thread-safe statics). vasm: `-m68000 -Felf -dwarf=3 -x`.
2. `support/link.ld` links them at address 0 with the relocations kept (`out/<name>.elf`, `out/<name>.map`). Section
   `.maduae_entry` (crt0) comes first. Data marked `CHIP` (`__attribute__((section(".MEMF_CHIP")))`) gets its own chip
   RAM hunk.
3. `elf2hunk` makes the Amiga executable `out/<name>.exe`: every hunk is relocatable, so the program runs wherever
   AmigaOS or the bootblock finds memory.
4. The ADF writer (`source/AdfWriter.cpp`) makes `out/<name>.adf`:
   * trackloader: the assembled bootblock (`'MADL'` header at byte 16: program offset and size), then the
     executable from byte 1024. The bootblock reads it with trackdisk.device into chip RAM, allocates and relocates
     the hunks itself, like LoadSeg, and jumps to the first hunk. If loading fails, the screen turns red.
   * dos: an OFS disk with the standard bootblock, the executable in the root and `s/startup-sequence`.
5. Build and Run inserts the ADF in DF0 and hard resets.

### Debugging

`support/crt0.asm` starts every program. Before `main` it reports where the program's sections were loaded: it writes
`$4D41` ('MA') and then a 32 bit address to the custom chip's NO-OP register `$DFF1FE` (harmless on a real Amiga). The
address points at a block: `'MDBG'`, version.w 1, count.w, then the runtime address of one marker per section
(`__mdbg_text`, `__mdbg_data`, `__mdbg_chip`, `__mdbg_bss`). Patch `p03` passes those writes to MadUAE. The emulator
holds the program there while the UI:

* works out each section's load offset from the ELF symbols
* checks the code in memory matches the last build
* turns the DWARF line table (`source/AmigaElf.cpp`, versions 2 to 5) into the source windows' address map
* binds pending breakpoints

Then the program runs on. The Build Output window logs `<name> loaded: .text $...`.

In a source window:

* F9: toggle a breakpoint. A line with no address yet stays pending until the program loads.
* F5: continue.
* F10: step over: run to the next source line, calls included.
* F11: step into. Shift+F11 runs 64 instructions, Ctrl+F11 one instruction.

Steps run on the emulator thread against the line map: interrupts and ROM code run through. When the program stops,
its line is highlighted, and the file is opened and brought to the front if need be. With `-O2` lines are interleaved,
so a step can go back to an earlier line. Use `cflags = -Og` for straight-line stepping.

## Layout

```
MadUAE.sln, MadUAE.vcxproj    the app
source/                       the app shell from Mad64U plus UaeBridge
  UaeBridge.h/.cpp            emulator thread <-> UI bridge (replaces Mad64U's ViceBridge)
WinUAE/                       upstream WinUAE source, with a few patches (see below)
  UAE.vcxproj                 static library project, generated by tools/gen_uae_vcxproj.py
  od-mad/                     MadUAE's host layer for the core (replaces od-win32's GUI / D3D / DirectInput host)
include/, lib/x64/            SDL3
release/                      run directory: data/, SDL3 DLLs, built exe
  data/templates/             New Amiga Project templates (demo, os)
source/AmigaBuild.h/.cpp      project file, build pipeline (compile, link, elf2hunk, ADF)
source/AmigaElf.h/.cpp        ELF reader: sections, symbols, relocations, DWARF line table
source/AdfWriter.h/.cpp       trackloader and OFS disk images
tools/                        build script, project generator, patch scripts, setup_toolchain.ps1
  m68k-amiga-elf/             the cross toolchain (fetched, not in git)
```

### The WinUAE core

`WinUAE/` holds upstream WinUAE at commit `c14387c6017c587946c9b2aa50d36245a965a517` (5 Dec 2026), plus zlib (copied
from Mad64U's VICE tree).

The core is built as `UAE.lib` with a new host layer, `WinUAE/od-mad`, instead of upstream's `od-win32`. Upstream's
Windows host owns a Win32 window, renders through Direct3D, reads input through DirectInput/RawInput, runs its own
message loop and links about 15 prebuilt libraries. MadUAE needs none of that: it wants frames handed over, input pushed
in, and control from another thread. `od-mad` is modelled on WinUAE's newer `od-unix` (SDL3) host:

* `maduae.h`: the C API between the app and the core. The core calls `maduae_host_frame` (each finished frame, ARGB
  pixels), `maduae_host_vsync` (once per frame: the app runs queued commands here), `maduae_host_debug_hook` (before
  each instruction while armed) and `maduae_host_log`. The app calls `maduae_main`, `maduae_reset`,
  `maduae_insert_disk`, `maduae_set_option`, `maduae_read_memory`, `maduae_disassemble`, `maduae_key`, ...
  All of them except `maduae_main` must run on the emulator thread, which is what UaeBridge's command queue is for.
* `mad_host.cpp`: start-up, paths, logging, the `maduae_*` implementation.
* `mad_hardfile.cpp`: the host side of HDF images (od-unix's hardfile_host.cpp on Win32 file calls; no physical drives).
* `mad_graphics.cpp`: a 32 bit draw buffer, frames out through `maduae_host_frame`, no filters, no RTG.
* `mad_sound.cpp`: od-unix's SDL3 sound backend.
* `mad_keyboard.cpp`: keymap tables.
* `mad_stubs.cpp`: everything the core references for features MadUAE doesn't provide yet (see "Not done").
* `sysconfig.h`: feature set: OCS/ECS/AGA, 68000 to 68060 with FPU/MMU (interpreter, no JIT), CD32/CDTV, A2091, Action
  Replay, debugger, savestates, directory filesystems.
* `uae_sources.txt`: the core source list. After editing it, run `python tools/gen_uae_vcxproj.py`.

Patches to upstream files (re-apply after updating WinUAE; the scripts are in `tools/patches/`, written against the
commit above):

* `p01_build_fixes.py`: `a2091.cpp` DSP stubs when `WITH_DSP` is off; `inputdevice.cpp` `picasso96_state` use guarded
  with `PICASSO96`; `main.cpp` `win32_aspi` reference disabled.
* `specialmonitors.cpp`: the genlock test card image loader (libpng) is compiled out under `MADUAE` (applied by hand,
  marked `// MadUAE`).
* `p02_debug_hook.py`: `debug.cpp` `debug()` calls `maduae_debug_hook()` first, so MadUAE's debugger gets the per
  instruction debugger entry instead of WinUAE's console debugger.
* `p03_noop_notify.py`: `custom.cpp` passes CPU writes to `$DFF1FE` to `maduae_custom_noop_write` (the program load
  report, see "Debugging").
* `p04_copper_hook.py`: `debug.cpp` `record_copper()` calls `maduae_copper_hook()`, so the Copper window learns each
  copper instruction (WinUAE records them while `debug_copper` is set; MadUAE sets only bit 0, never the console
  debugger bits). The hook blocks the chipset mid cycle while stopped on a copper breakpoint or step.
* `p05_beam_pixel.py`: `drawing.cpp` gets `maduae_beam_to_pixel()`, the beam position to frame pixel mapping for the
  emulator screen's beam marker: WinUAE's light pen mapping turned round, moved right 75 hires pixels (measured: a
  COLOR00 write at hpos h changes the frame from that pixel on). Measured on an A1200 (AGA); other chipsets may sit a
  few pixels off.
* `p07_graphics_blitter.py`: for the Blitter, Display and Sprites windows. `custom.cpp` gets `maduae_get_gfx_state()` (the bitplane, sprite
  and colour registers, and WinUAE's record of the last value written to each custom register and by whom).
  `blitter.cpp` records each blit as it starts (`do_blitter()`) and finishes (`blitter_done_all()`), and calls
  `maduae_host_blit_hook()` there while F10 / Shift+F10 wait for one.
* `p06_drive_status.py`: for the Drives window. `disk.cpp` gets `maduae_get_floppy_state()` (a drive's state, the
  AmigaDOS sector under the head worked out from the MFM position) and records each disk DMA when it ends
  (`disk_dmafinished()`: the track, and the sectors the words read passed over). `drive_eject()` clears the drive's
  records. `filesys.cpp` records each packet a
  folder drive handles (`handle_packet()`) and gets `maduae_filesys_names()` (a mounted unit's DOS device and volume
  names). Hardfile reads and writes are recorded in `od-mad/mad_hardfile.cpp`; the records live in
  `od-mad/mad_host.cpp`.
* `p09_debug_peek.py`: `debug.cpp` `get_byte_debug()` / `get_word_debug()` / `get_long_debug()` / `get_iword_debug()` /
  `get_ilong_debug()` peek RAM and ROM (`maduae_peek_byte`) instead of reading through the memory banks, so the
  disassembler (instruction words and the operand values it shows) never touches custom registers, CIAs or the UAE boot
  ROM. Anything else reads as all ones.
* `p08_audio_state.py`: for the Sound window. `audio.cpp` gets `maduae_get_audio_state()` (each channel's registers,
  pointer, words left, state and DMA / interrupt bits) and `maduae_set_audio_mask()` (WinUAE's channel mask, for
  muting). Each output sample also goes into a scope ring (next to the `sample_handler` calls), taken before the mask so
  a muted channel's scope still moves. `audio_getloadpt()` notes LC and LEN whenever DMA reloads its pointer, which is
  the sample actually playing.

## Debugger design

Same split as Mad64U: the core runs on its own thread. UI actions become commands queued with
`UaeBridge::SendToEmu` and run from `maduae_host_vsync`. Breakpoints, pause and stepping arm WinUAE's per instruction
debug hook (only while needed: it costs speed). When the hook decides to stop, the emulator thread stays inside the hook
and keeps running queued commands until Continue or Step. CPU state, memory and disassembly are captured on the
emulator thread into snapshots (`UaeBridge::GetState`, `AddWatch`/`GetWatch`) that the windows read.

Capturing must not change the emulation. `maduae_host_vsync` is called from WinUAE's `handle_msgpump`, which in cycle
exact modes runs in the middle of a CPU instruction (the chipset's hsync / vsync run inside the CPU's memory cycles), so:

* Nothing writes to CPU state. `maduae_get_cpu_state` works SR out without storing it in `regs.sr` (an exception pushes
  `regs.sr` after setting S, so storing it there pushed a wrong SR: a Guru after the RTE).
* Memory is peeked, never read through the banks (`maduae_peek_byte`): only RAM and ROM, from the host copy. A bank read
  of a custom register is a real chipset access (on OCS / ECS reading a write only register writes to it), a CIA read
  acknowledges interrupts and the UAE boot ROM's read takes the filesystem's interrupt request. Custom registers, CIAs
  and other I/O read as 0 in the Memory View; the Display / Blitter / Sprites windows show the registers from
  `maduae_get_gfx_state` instead.

## Not done yet / TODO

Carried over from Mad64U but not ported:

* **Source debugging**: no variable / watch view yet (needs DWARF `.debug_info`, not just the line table), no call
  stack, no step out. The source window's address column (Style > show bytes) shows each line's first address only.
* **C64-specific windows dropped**: VIC-II raster view, SID view, sprite / bitmap / screen map views, drive IO, input
  screen, PRG/SID importer, Ultimate 64 network deploy. Amiga equivalents (copper list, custom registers, Paula, blitter,
  floppy activity) would fit the same pattern.
* Memory View: no memory write breakpoints (Mad64U toggles one on click). WinUAE's debugger has memwatch points that
  could be wired through UaeBridge.
* Emulator screen: no beam position marker while stopped.
* Source window: no 68k cycle counts next to the code bytes.

Core features stubbed in `od-mad/mad_stubs.cpp`:

* RTG / Picasso96 graphics cards, JIT, host CD drives, MP3 CD audio, clipboard sharing,
  serial / parallel / printer / sampler host side, networking (bsdsocket, ethernet), screenshots and video capture,
  graphics filters, drive sounds, archives inside zfile (zip/lha via plugins).

Verified with Kickstart 1.3 on the A500 model: both templates build, boot and run. On the demo, breakpoints, step
over and step into work, into `support/system.c` and back. Not verified yet: the templates on other models and
Kickstarts, C++ and assembler-only projects, and the Model menu's runtime switch between machines.

## What you need to supply

* Kickstart ROM images (not redistributable). Without one, the built-in AROS ROM is used.
* ADF disk images to test with.
* The toolchain: `tools\setup_toolchain.ps1` downloads it.

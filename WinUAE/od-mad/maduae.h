#pragma once
//==================================================================================================================================
// MadUAE <-> embedded WinUAE core.
//
// The WinUAE core (UAE.lib) runs on its own thread inside MadUAE.exe, started with maduae_main(). There is no WinUAE window:
// the core hands every finished frame to the host, plays sound itself through SDL3, and calls the host once per frame so it
// can run queued commands on the emulator thread (the same split as Mad64U's ViceBridge).
//
// Threading: every maduae_* call below except maduae_main() must be made on the emulator thread, i.e. from inside one of the
// maduae_host_* callbacks. The host queues work from its UI thread and runs it from maduae_host_vsync() or while stopped in
// maduae_host_debug_hook().
//==================================================================================================================================
#include <stdint.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

//----------------------------------------------------------------------------------------------------------------------------------
// Implemented by the host (MadUAE's UaeBridge.cpp), called on the emulator thread
//----------------------------------------------------------------------------------------------------------------------------------

// A finished frame: 32 bit pixels (0xAARRGGBB), width x height, rows pitchBytes apart. The buffer is only valid during the call.
void maduae_host_frame(const uint32_t* pixels, int width, int height, int pitchBytes);

// Called once per emulated frame (after the frame has been handed over) and regularly while the core is idle (paused,
// or waiting for a disk/ROM): run queued commands here.
void maduae_host_vsync(void);

// Called before an instruction is executed while the debug hook is armed (maduae_set_debug_hook). pc is the address of the
// instruction about to run. The host may block in here (the emulator is stopped) and keep calling maduae_* functions.
// Return nonzero to keep the hook armed for the next instruction, zero to disarm it (full speed).
int maduae_host_debug_hook(uint32_t pc);

// WinUAE's log output (UTF-8), one call per write_log.
void maduae_host_log(const char* text);

// A program reported its debug info block (MadUAE's program startup code does this once its sections are loaded and
// relocated). The CPU writes the word sequence MADUAE_NOTIFY_MAGIC, address high word, address low word to the custom NO-OP
// register $DFF1FE; addr is the Amiga address of the block (see MadUAE's templates, support/crt0_*.asm). Called from inside
// the CPU's write, so the host should only record it and act at the next instruction boundary (the debug hook).
void maduae_host_notify(uint32_t addr);
#define MADUAE_NOTIFY_MAGIC 0x4d41      // 'MA'

// A copper instruction (MOVE, WAIT or SKIP) while the copper hook is armed (maduae_set_copper_hook): addr is the address of
// its first word, w1/w2 its words, hpos/vpos the beam. Called after a MOVE has written its register, and when a WAIT or SKIP
// starts. The host may block in here (the emulator is stopped) as in maduae_host_debug_hook.
void maduae_host_copper_hook(uint32_t addr, uint16_t w1, uint16_t w2, int hpos, int vpos);

// The beam reached the position maduae_beam_break() asked for. Called from the chipset's event loop (mid instruction);
// the host may block in here (the emulator is stopped) as in maduae_host_debug_hook.
void maduae_host_beam_hook(void);

//----------------------------------------------------------------------------------------------------------------------------------
// Implemented by the core
//----------------------------------------------------------------------------------------------------------------------------------

// Runs the emulator on the calling thread until maduae_quit(). args are WinUAE command line arguments (UTF-8), for example
// "-s" "kickstart_rom_file=c:\roms\kick13.rom" "-s" "floppy0=c:\disks\game.adf". argv[0] is the program name.
int maduae_main(int argc, const char** argv);

void maduae_quit(void);

// hard = power cycle (clears memory), otherwise the reset line (Ctrl-Amiga-Amiga)
void maduae_reset(int hard);

// insert an ADF/ADZ/DMS/IPF... image in DF0..DF3; NULL or "" ejects
void maduae_insert_disk(int drive, const char* path);

// hard drives. MadUAE's list replaces the configuration's. Called before maduae_main (from the thread that starts it),
// the drives are there from the first boot; once the core runs, they take effect at the next maduae_reset(1).
// type: MADUAE_DRIVE_HDF (an image; RDB images are found by their RDSK block, others get WinUAE's default partition
// geometry) or MADUAE_DRIVE_FOLDER (a host folder as an Amiga volume). device is "DH0", "DH1"...; volume names a folder
// drive (ignored for images). Lower bootpri boots later (floppies are 5). Returns nonzero if it was added.
#define MADUAE_DRIVE_HDF 0
#define MADUAE_DRIVE_FOLDER 1
void maduae_clear_drives(void);
int maduae_add_drive(int type, const char* path, const char* device, const char* volume, int readonly, int bootpri);

// change a WinUAE configuration option at runtime ("chipset=ecs_agnus", "cpu_speed=max"...) as in a .uae file.
// Returns nonzero if the option was understood. Some options only take effect after a reset.
int maduae_set_option(const char* option);

void maduae_set_warp(int enable);
void maduae_set_volume(int percent);
void maduae_pause_sound(int pause);

// arm/disarm the per instruction debug hook (maduae_host_debug_hook). Arming costs speed: the core leaves its fast path.
void maduae_set_debug_hook(int enable);

typedef struct maduae_cpu_state
{
    uint32_t d[8];
    uint32_t a[8];      // a[7] is the active stack pointer
    uint32_t pc;
    uint32_t usp;
    uint32_t isp;
    uint16_t sr;
    uint16_t ir;        // opcode being executed (prefetch)
    int cpuModel;       // 68000, 68020...
} maduae_cpu_state;

void maduae_get_cpu_state(maduae_cpu_state* state);

// arm/disarm the copper hook (maduae_host_copper_hook). Costs a little speed (WinUAE's copper recording runs too).
void maduae_set_copper_hook(int enable);

// the copper's list pointers (COP1LC, COP2LC) and the address it is fetching from now
void maduae_get_copper_state(uint32_t* cop1lc, uint32_t* cop2lc, uint32_t* ip);

// the name of the custom register at $DFF000 + offset ("BPLCON0", "COLOR00"...), into out. Returns 0 if it has none.
int maduae_custom_reg_name(int offset, char* out, int outLen);

// beam position of the chipset
void maduae_get_beam(int* vpos, int* hpos, int* frameLines);

// where a beam position shows in the frames maduae_host_frame gets: the pixel box (x, y, w, h) one colour clock of that
// line covers. Off the frame (blanking) when outside 0..width / 0..height.
void maduae_beam_to_pixel(int hpos, int vpos, int* x, int* y, int* w, int* h);

// call maduae_host_beam_hook when the beam gets to: MADUAE_BEAM_NEXT_HPOS the next colour clock, MADUAE_BEAM_NEXT_LINE
// the same position on the next line, MADUAE_BEAM_NEXT_FRAME the same position in the next frame. MADUAE_BEAM_CANCEL
// cancels a pending one.
#define MADUAE_BEAM_CANCEL -1
#define MADUAE_BEAM_NEXT_HPOS 0
#define MADUAE_BEAM_NEXT_LINE 1
#define MADUAE_BEAM_NEXT_FRAME 2
void maduae_beam_break(int mode);

// hand the frame as drawn so far to maduae_host_frame (while stopped mid frame: the lines above the beam are this frame's)
void maduae_capture_screen(void);

// read Amiga memory without side effects: only RAM and ROM are read (straight from the host copy, not through the bank's
// read functions); custom chip registers, CIAs, other I/O and unmapped memory read as 0. Returns len.
uint32_t maduae_read_memory(uint32_t addr, uint8_t* out, uint32_t len);

// disassemble one instruction at addr into out (UTF-8). Returns the address of the next instruction.
uint32_t maduae_disassemble(uint32_t addr, char* out, int outLen);

// size of chip RAM in bytes (0 before the machine is configured)
uint32_t maduae_chip_ram_size(void);

// The RAM and ROM in the Amiga's address space as the core has mapped it now (chip, slow, fast, Zorro III, Kickstart...),
// lowest address first, mirrors left out. Custom chip, CIA and other I/O areas are never listed: reading them has side
// effects. Returns the number of regions written.
#define MADUAE_MEM_RAM 1
#define MADUAE_MEM_ROM 2
#define MADUAE_MEM_CHIP 4
typedef struct maduae_mem_region
{
    uint32_t start;
    uint32_t size;
    int flags;          // MADUAE_MEM_*
    char name[64];      // the core's bank name, "Chip memory", "Fast memory", "Kickstart ROM"...
} maduae_mem_region;
int maduae_memory_regions(maduae_mem_region* out, int max);

// input: raw Amiga keycode (0x00-0x67, e.g. 0x45 = ESC), joystick bits (0 up, 1 down, 2 left, 3 right, 4 fire, 5 fire 2)
// for game port 0 (mouse port) or 1 (joystick port), mouse deltas and buttons (bit 0 left, 1 right, 2 middle) on port 0
void maduae_key(int amigaKeycode, int pressed);
void maduae_joystick(int port, int bits);
void maduae_mouse(int dx, int dy, int buttons);

//----------------------------------------------------------------------------------------------------------------------------------
// drives (the Drives window). Units 0-3 are DF0:-DF3:, unit MADUAE_UNIT_HD + n is mounted drive n (HD0:, HD1:...).
// The core records every floppy DMA, hardfile read/write and folder drive packet as it happens (any thread, under a lock).
// maduae_get_drive_activity, maduae_clear_drive_activity may be called from any thread.
//----------------------------------------------------------------------------------------------------------------------------------
#define MADUAE_FLOPPY_UNITS 4
#define MADUAE_HD_UNITS 8
#define MADUAE_UNIT_HD MADUAE_FLOPPY_UNITS
#define MADUAE_DRIVE_UNITS (MADUAE_FLOPPY_UNITS + MADUAE_HD_UNITS)
#define MADUAE_DRIVE_HISTORY 24
#define MADUAE_FLOPPY_TRACKS 168        // 84 cylinders x 2 sides

typedef struct maduae_drive_op
{
    uint32_t seq;           // 1, 2, 3... per unit; 0 = empty slot
    uint32_t frame;         // the core's frame counter (maduae_frame_counter) when it happened
    int write;              // 1 write, 0 read (or a folder packet that neither reads nor writes)
    int cyl, side;          // floppy: the track
    uint32_t sectors;       // floppy: one bit per AmigaDOS sector the DMA went over (0: not an AmigaDOS track)
    uint32_t addr;          // Amiga address of the data (floppy DMA pointer, hardfile / packet buffer)
    uint32_t length;        // bytes
    uint64_t offset;        // hardfile: byte offset in the partition; folder: position in the file
    int action;             // folder: AmigaDOS packet type (ACTION_*), 0 otherwise
    char name[160];         // folder: the file or object named, relative to the folder (UTF-8)
} maduae_drive_op;

typedef struct maduae_drive_activity
{
    maduae_drive_op ops[MADUAE_DRIVE_HISTORY];  // the latest ops: op seq lives in ops[(seq - 1) % MADUAE_DRIVE_HISTORY]
    uint32_t count;                             // ops recorded so far (= the latest seq)
    uint32_t reads, writes;
    uint64_t readBytes, writeBytes;
    uint32_t trackRead[MADUAE_FLOPPY_TRACKS];   // floppy: frame each track (cyl * 2 + side) was last read, 0 = never
    uint32_t trackWrite[MADUAE_FLOPPY_TRACKS];  // floppy: ... last written
} maduae_drive_activity;

// core side: record an op on a unit (seq, frame and the totals are filled in here)
void maduae_drive_record(int unit, const maduae_drive_op* op);
// core side: forget a unit's activity (its disk came out)
void maduae_drive_forget(int unit);
// core side: the unit of a mounted drive from its file or folder, -1 if none
int maduae_hd_unit_of(const wchar_t* rootdir);
// core side: a core (UTF-16) string as UTF-8, cut to fit
void maduae_utf8(char* out, int outLen, const wchar_t* text);
// core side: the same file or folder (case, / or \ and a trailing separator don't matter)
int maduae_same_path(const wchar_t* a, const wchar_t* b);
// core side: one byte of RAM or ROM at addr without side effects (see maduae_read_memory); 0 if addr isn't RAM or ROM
int maduae_peek_byte(uint32_t addr, uint8_t* out);
// core side (filesys.cpp, p06): the DOS device and volume names of the unit mounted from rootdir; 0 if none is
int maduae_filesys_names(const wchar_t* rootdir, char* dev, int devLen, char* vol, int volLen);

void maduae_get_drive_activity(int unit, maduae_drive_activity* out);
void maduae_clear_drive_activity(void);
uint32_t maduae_frame_counter(void);

typedef struct maduae_floppy_state
{
    int enabled;            // the drive is connected
    int driveType;          // DRV_35_DD, DRV_35_HD, DRV_525_SD... (disk.h)
    int inserted;           // a disk is in
    char path[260];         // its image file (UTF-8)
    int fileType;           // ADF_NORMAL, ADF_EXT1, ADF_EXT2, ADF_FDI, ADF_IPF... (disk.cpp's drive_filetype)
    int writeProtected;
    int density;            // 1 DD, 2 HD
    int motor, selected, ready;
    int cyl, side;          // where the head is, the side selected (CIA-B PRB)
    int numTracks, numSectors;
    int trackType;          // the track under the head: 0 AmigaDOS (generated from the image), 1+ raw / other
    int trackBits, mfmPos;  // track length and the head's position in it, in MFM bits
    int headSector;         // AmigaDOS sector under the head, -1 in the gap or not AmigaDOS
    int writtenTo;          // the disk has been written since it went in
    int dma;                // disk DMA on this drive: 0 none, 2 read, 3 write
    uint32_t dmaStart, dmaPtr;
    int dmaWordsLeft;
    int dsklen;             // DSKLEN length field (words)
    int dsksync;            // DSKSYNC
    int wordSync;           // ADKCON WORDSYNC on
} maduae_floppy_state;
void maduae_get_floppy_state(int drive, maduae_floppy_state* out);

typedef struct maduae_hd_config
{
    int folder;             // 1 folder (directory filesystem), 0 hardfile
    char path[260];
    char device[64];        // the DOS device it mounted as (DH0), empty for a partitioned (RDB) hardfile
    char volume[64];        // folder: the volume name
    int readonly, bootpri;
    int blocksize, surfaces, sectors, reserved;
} maduae_hd_config;
// mounted drive n as the running machine has it; returns 0 if there is none
int maduae_get_hd_config(int n, maduae_hd_config* out);

//----------------------------------------------------------------------------------------------------------------------------------
// display and blitter (the Graphics window, p07 patch)
//----------------------------------------------------------------------------------------------------------------------------------
typedef struct maduae_sprite_state
{
    uint32_t pt;            // the sprite DMA pointer now
    uint16_t pos, ctl;      // SPRxPOS / SPRxCTL as the chip has them
    int vstart, vstop;      // the lines the sprite shows on
    int dmaState;           // sprite DMA: 0 off / waiting, else fetching data
} maduae_sprite_state;

typedef struct maduae_gfx_state
{
    int aga;                // AGA chipset (the colour table is 24 bit, 256 entries)
    uint16_t dmacon;
    uint16_t bplcon0, bplcon1, bplcon2, bplcon3, bplcon4;
    int16_t bpl1mod, bpl2mod;
    uint32_t bplpt[8];      // the bitplane DMA pointers now
    int diwstrt, diwstop, diwhigh;
    uint16_t ddfstrt, ddfstop;
    uint16_t fmode;
    maduae_sprite_state sprites[8];
    uint32_t colors[256];   // 0xRRGGBB (OCS/ECS: the 32 registers, scaled up)
    uint16_t regs[256];     // the last value written to each custom register, by offset / 2 ($DFF000 + 2n)
    uint32_t writer[256];   // and who wrote it: the CPU's PC, or the copper instruction's address | 1
} maduae_gfx_state;
void maduae_get_gfx_state(maduae_gfx_state* out);

#define MADUAE_BLIT_HISTORY 64
typedef struct maduae_blit
{
    uint32_t seq;           // 1, 2, 3... blits started; 0 = empty slot
    uint32_t frame;         // maduae_frame_counter() when it started
    int vpos, hpos;
    int copper;             // started by the copper (pc is its instruction) rather than the CPU
    uint32_t pc;
    uint16_t bltcon0, bltcon1;
    uint16_t afwm, alwm;
    uint32_t apt, bpt, cpt, dpt;    // the pointers it started with
    int16_t amod, bmod, cmod, dmod;
    uint16_t adat, bdat, cdat;      // the data registers it started with (the constant for a channel that's off)
    int width, height;              // words, lines
    int done;                       // finished, and when
    uint32_t endFrame;
    int endVpos, endHpos;
} maduae_blit;

typedef struct maduae_blitter_state
{
    int busy;               // a blit is running (or waiting for blitter DMA)
    int cycleExact;         // the blitter runs cycle by cycle (else each blit is done in one go when its time is up)
    int hcounter, vcounter; // how far the running blit is (cycle exact only): word in the line, line
    uint32_t apt, bpt, cpt, dpt;    // the pointers now
    uint32_t count;         // blits started so far; blit seq lives in blits[(seq - 1) % MADUAE_BLIT_HISTORY]
    maduae_blit blits[MADUAE_BLIT_HISTORY];
} maduae_blitter_state;
void maduae_get_blitter_state(maduae_blitter_state* out);

// Called on the emulator thread when a blit starts (end 0) or finishes (end 1), while the hook is armed. The host may
// block in here (the emulator is stopped mid cycle).
void maduae_host_blit_hook(int end);
void maduae_set_blit_hook(int on);

// ---- audio (Paula's four channels) ----
#define MADUAE_AUDIO_SCOPE 2048     // output samples kept per channel
typedef struct maduae_audio_channel
{
    uint32_t lc;            // the sample's start (AUDxLC as Paula has taken it)
    uint32_t pt;            // where DMA fetches the next word
    int len;                // AUDxLEN: the sample's length in words
    int wlen;               // words left before it loops back to lc
    uint32_t playStart;     // the sample playing: LC and LEN as DMA last started it or looped (players set LC / LEN
    int playLen;            // for the next loop as soon as a sample starts, so these can differ from lc / len)
    int per;                // AUDxPER: colour clocks per sample
    int vol;                // AUDxVOL: 0-64
    uint16_t dat;           // AUDxDAT: the word playing
    int state;              // Paula's state machine: 0 idle, 1 / 5 DMA starting, 2 / 3 the high / low byte playing
    int dma;                // the channel's DMA is on (DMACON AUDxEN and DMAEN)
    int irq;                // its interrupt is pending (INTREQ AUDx)
    int attachVol, attachPer;   // ADKCON: it modulates the next channel's volume / period
    int muted;              // left out of the mix (maduae_set_audio_mask)
} maduae_audio_channel;

typedef struct maduae_audio_state
{
    int pal;                // the PAL clock (3546895 Hz) rather than NTSC (3579545 Hz)
    int sampleRate;         // the output rate (the scope's sample rate)
    uint16_t adkcon;
    int ledFilter;          // the low pass ("LED") filter is on
    maduae_audio_channel ch[4];
    uint32_t scopeCount;    // output samples so far; the latest is scope[n][(scopeCount - 1) % MADUAE_AUDIO_SCOPE]
    int16_t scope[4][MADUAE_AUDIO_SCOPE];   // each channel's part of the mix: sample * volume, -8192..8128
} maduae_audio_state;
void maduae_get_audio_state(maduae_audio_state* out);
void maduae_set_audio_mask(int mask);       // bit n set: channel n is heard

#ifdef __cplusplus
}
#endif

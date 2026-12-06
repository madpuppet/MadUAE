// MadUAE demo / game template.
//
// Builds to a trackloader disk (out/<name>.adf): MadUAE's bootblock loads and relocates this program and runs it with AmigaOS
// still alive, then TakeSystem() takes the hardware over. This one shows scrolling copper colour bars until you press the left
// mouse button, then gives the system back.
//
// Ctrl+F5 builds and boots it. F9 sets a breakpoint, F5 continues, F10 steps over a line, F11 steps into it.

#include "support/system.h"

#define FIRST_LINE 0x2c         // first visible line of a standard PAL / NTSC display
#define BAR_LINES 200

// the copper reads its list with DMA, so it has to be in chip RAM
static UWORD copper[4 + BAR_LINES * 4 + 2] CHIP;
static UWORD rainbow[64];

static UWORD Rgb(int r, int g, int b)
{
    return (UWORD)((r << 8) | (g << 4) | b);
}

static void MakeRainbow(void)
{
    for (int i = 0; i < 16; i++)
    {
        rainbow[i] = Rgb(15, i, 0);             // red -> yellow
        rainbow[16 + i] = Rgb(15 - i, 15, 0);   // yellow -> green
        rainbow[32 + i] = Rgb(0, 15 - i, i);    // green -> blue
        rainbow[48 + i] = Rgb(i, 0, 15);        // blue -> magenta
    }
}

static void BuildCopper(int scroll)
{
    UWORD* c = copper;
    *c++ = 0x0100; *c++ = 0x0200;               // BPLCON0: no bitplanes, colour burst on
    *c++ = 0x0180; *c++ = 0x0000;               // COLOR00 black
    for (int y = 0; y < BAR_LINES; y++)
    {
        int line = FIRST_LINE + y;
        *c++ = (UWORD)(((line & 0xff) << 8) | 0x07); *c++ = 0xfffe;     // WAIT for the line
        *c++ = 0x0180; *c++ = rainbow[(y + scroll) & 63];               // COLOR00
    }
    *c++ = 0xffff; *c++ = 0xfffe;               // end of the list
}

int main(void)
{
    MakeRainbow();
    BuildCopper(0);

    TakeSystem();
    custom->cop1lc = (ULONG)copper;
    custom->copjmp1 = 0;
    custom->dmacon = DMAF_SETCLR | DMAF_MASTER | DMAF_COPPER;

    int frame = 0;
    while (!MouseLeft())
    {
        WaitVbl();
        frame++;
        BuildCopper(frame * 3 / 4);
    }

    FreeSystem();
    return 0;
}

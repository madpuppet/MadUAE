#include "system.h"
#include <proto/exec.h>
#include <proto/graphics.h>
#include <graphics/gfxbase.h>

volatile struct Custom* const custom = (volatile struct Custom*)0xdff000;
struct GfxBase* GfxBase;

static struct View* s_oldView;
static UWORD s_oldDma;
static UWORD s_oldInt;
static UWORD s_oldAdk;

void TakeSystem(void)
{
    GfxBase = (struct GfxBase*)OpenLibrary((CONST_STRPTR)"graphics.library", 0);

    // blank the OS display and let it finish the frame
    s_oldView = GfxBase->ActiView;
    LoadView(NULL);
    WaitTOF();
    WaitTOF();

    OwnBlitter();
    WaitBlit();
    Forbid();

    s_oldDma = custom->dmaconr;
    s_oldInt = custom->intenar;
    s_oldAdk = custom->adkconr;

    custom->intena = 0x7fff;        // all interrupts off
    custom->intreq = 0x7fff;
    custom->intreq = 0x7fff;
    custom->dmacon = 0x7fff;        // all DMA off
}

void FreeSystem(void)
{
    custom->dmacon = 0x7fff;
    custom->intena = 0x7fff;
    custom->intreq = 0x7fff;

    // the OS copper list, then the DMA, interrupts and audio settings as they were
    custom->cop1lc = (ULONG)GfxBase->copinit;
    custom->copjmp1 = 0;
    custom->dmacon = DMAF_SETCLR | s_oldDma;
    custom->intena = INTF_SETCLR | s_oldInt;
    custom->adkcon = ADKF_SETCLR | s_oldAdk;

    Permit();
    DisownBlitter();

    LoadView(s_oldView);
    WaitTOF();
    WaitTOF();
    CloseLibrary((struct Library*)GfxBase);
}

void WaitVbl(void)
{
    // the long at $dff004 holds the beam's line in bits 8-16. Line 250 exists on PAL (312 lines) and NTSC (262).
    volatile ULONG* vpos = (volatile ULONG*)&custom->vposr;
    while ((*vpos & 0x1ff00) != (250 << 8)) {}
    while ((*vpos & 0x1ff00) == (250 << 8)) {}
}

int MouseLeft(void)
{
    return !(*(volatile UBYTE*)0xbfe001 & 0x40);    // CIA-A port A bit 6, active low
}

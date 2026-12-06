#pragma once
// MadUAE demo / game support: take the hardware over from AmigaOS and give it back.

#include <exec/types.h>
#include <hardware/custom.h>
#include <hardware/dmabits.h>
#include <hardware/intbits.h>
#include <hardware/adkbits.h>

// the custom chip registers ($dff000)
extern volatile struct Custom* const custom;

// put data the custom chips read with DMA (copper lists, bitplanes, sprites, samples) in chip RAM
#define CHIP __attribute__((section(".MEMF_CHIP")))

void TakeSystem(void);      // OS display, interrupts and DMA off: the hardware is yours
void FreeSystem(void);      // give it back to AmigaOS (DMA, interrupts, the OS copper list and display)
void WaitVbl(void);         // wait for the vertical blank (busy wait on the beam, no interrupts needed)
int MouseLeft(void);        // left mouse button (port 0) down?

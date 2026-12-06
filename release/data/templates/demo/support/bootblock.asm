; MadUAE trackloader bootblock (vasm, Motorola syntax; assembled with -Fbin into the disk's first two sectors)
;
; The disk holds this bootblock, then the program (an Amiga executable, as elf2hunk wrote it) from sector 2. MadUAE's ADF
; writer fills in prg_offset and prg_size and the checksum. Kickstart runs the bootblock with AmigaOS still alive, so this:
;   1. reads the whole executable into a buffer with trackdisk.device, and turns the drive motor off
;   2. does what LoadSeg does: allocates every hunk (chip RAM for chip hunks), copies code and data, clears bss and applies
;      the relocations. So the program runs wherever there is memory, on any Amiga.
;   3. frees the buffer and jumps to the first hunk (support/crt0.asm), with a6 = ExecBase
; If the program returns, the bootblock waits forever. If loading fails, the screen turns red.
;
; Layout MadUAE's ADF writer checks (AdfWriter.h): 'DOS' at 0, 'MADL' at 16, offset at 20, size at 24. Max 1024 bytes.

_LVOAllocMem	equ	-198
_LVOFreeMem	equ	-210
_LVODoIO	equ	-456
_LVOCacheClearU	equ	-636

IO_COMMAND	equ	28
IO_LENGTH	equ	36
IO_DATA		equ	40
IO_OFFSET	equ	44
CMD_READ	equ	2
TD_MOTOR	equ	9
LIB_VERSION	equ	20

MEMF_PUBLIC	equ	1
MEMF_CHIP	equ	2
MEMF_FAST	equ	4
MEMF_CLEAR	equ	$10000

HUNK_CODE	equ	$3e9
HUNK_DATA	equ	$3ea
HUNK_BSS	equ	$3eb
HUNK_RELOC32	equ	$3ec
HUNK_SYMBOL	equ	$3f0
HUNK_DEBUG	equ	$3f1
HUNK_END	equ	$3f2
HUNK_HEADER	equ	$3f3

	dc.b	'DOS',0
	dc.l	0			; checksum (MadUAE writes it)
	dc.l	880
	bra.w	start			; offset 12
	dc.b	'MADL'			; offset 16
prg_offset:
	dc.l	0			; offset 20: byte offset of the program on the disk
prg_size:
	dc.l	0			; offset 24: its size in bytes

start:	; a1 = trackdisk IORequest, a6 = ExecBase
	move.l	a1,a5

	; a buffer for the whole file (whole sectors). Chip RAM: trackdisk.device before Kickstart 2.0 DMAs straight into the
	; buffer, so a read into fast or slow RAM fails
	move.l	prg_size(pc),d7
	add.l	#511,d7
	and.l	#-512,d7
	move.l	d7,d0
	moveq	#MEMF_CHIP,d1
	jsr	_LVOAllocMem(a6)
	tst.l	d0
	beq	fail
	move.l	d0,a4

	move.l	a5,a1
	move.w	#CMD_READ,IO_COMMAND(a1)
	move.l	d7,IO_LENGTH(a1)
	move.l	a4,IO_DATA(a1)
	move.l	prg_offset(pc),IO_OFFSET(a1)
	jsr	_LVODoIO(a6)
	tst.b	d0
	bne	fail

	move.l	a5,a1
	move.w	#TD_MOTOR,IO_COMMAND(a1)
	clr.l	IO_LENGTH(a1)
	jsr	_LVODoIO(a6)

	; HUNK_HEADER: no resident libraries, hunk count, first, last, sizes
	move.l	a4,a0
	cmp.l	#HUNK_HEADER,(a0)+
	bne	fail
	tst.l	(a0)+
	bne	fail
	move.l	(a0)+,d5		; d5 = hunks
	addq.l	#8,a0

	; allocate the hunks: their addresses go in a table on the stack (a3)
	move.l	d5,d0
	lsl.l	#2,d0
	sub.l	d0,sp
	move.l	sp,a3
	move.l	a3,a2
	move.l	d5,d6
.alloc:	move.l	(a0)+,d0		; size in longs, bit 30 chip, bit 31 fast
	move.l	#MEMF_PUBLIC|MEMF_CLEAR,d1
	btst	#30,d0
	beq.s	.notchip
	btst	#31,d0
	bne.s	.ext			; both bits: the memory type follows in the next long
	move.l	#MEMF_CHIP|MEMF_CLEAR,d1
	bra.s	.size
.notchip:
	btst	#31,d0
	beq.s	.size
	move.l	#MEMF_FAST|MEMF_CLEAR,d1
	bra.s	.size
.ext:	move.l	(a0)+,d1
	or.l	#MEMF_CLEAR,d1
.size:	and.l	#$3fffffff,d0
	lsl.l	#2,d0
	bne.s	.nonzero
	moveq	#4,d0			; AllocMem won't take 0
.nonzero:
	move.l	a0,-(sp)
	jsr	_LVOAllocMem(a6)
	move.l	(sp)+,a0
	tst.l	d0
	beq	fail
	move.l	d0,(a2)+
	subq.l	#1,d6
	bne.s	.alloc

	; the hunks: copy code / data, apply relocations, skip symbols and debug info
	moveq	#-1,d4			; current hunk
.next:	move.l	(a0)+,d0
	and.l	#$3fffffff,d0
	cmp.w	#HUNK_CODE,d0
	beq.s	.data
	cmp.w	#HUNK_DATA,d0
	beq.s	.data
	cmp.w	#HUNK_BSS,d0
	beq.s	.bss
	cmp.w	#HUNK_RELOC32,d0
	beq.s	.reloc
	cmp.w	#HUNK_SYMBOL,d0
	beq.s	.symbol
	cmp.w	#HUNK_DEBUG,d0
	beq.s	.debug
	cmp.w	#HUNK_END,d0
	beq.s	.end
	bra	fail

.data:	addq.l	#1,d4
	move.l	(a0)+,d0
	and.l	#$3fffffff,d0
	move.l	d4,d1
	lsl.l	#2,d1
	move.l	(a3,d1.l),a1
.copy:	subq.l	#1,d0
	bmi	.next
	move.l	(a0)+,(a1)+
	bra.s	.copy

.bss:	addq.l	#1,d4
	addq.l	#4,a0			; the size: the memory is already cleared
	bra	.next

.reloc:	move.l	d4,d1
	lsl.l	#2,d1
	move.l	(a3,d1.l),a1		; the hunk being relocated
.group:	move.l	(a0)+,d0		; offsets in this group (0 ends)
	beq	.next
	move.l	(a0)+,d1		; the hunk they point into
	lsl.l	#2,d1
	move.l	(a3,d1.l),d2
.offset:
	move.l	(a0)+,d1
	add.l	d2,(a1,d1.l)
	subq.l	#1,d0
	bne.s	.offset
	bra.s	.group

.symbol:
	move.l	(a0)+,d0		; name length in longs (0 ends)
	and.l	#$ffffff,d0
	beq	.next
	lsl.l	#2,d0
	add.l	d0,a0
	addq.l	#4,a0			; value
	bra.s	.symbol

.debug:	move.l	(a0)+,d0
	lsl.l	#2,d0
	add.l	d0,a0
	bra	.next

.end:	move.l	d4,d0
	addq.l	#1,d0
	cmp.l	d5,d0
	bne	.next

	; loaded: free the file buffer, flush the caches (68020+, Kickstart 2.0+) and run it
	move.l	a4,a1
	move.l	d7,d0
	jsr	_LVOFreeMem(a6)
	cmp.w	#37,LIB_VERSION(a6)
	blo.s	.run
	jsr	_LVOCacheClearU(a6)
.run:	move.l	(a3),a0
	jsr	(a0)
.halt:	bra.s	.halt

fail:	move.w	#$f00,$dff180
	bra.s	fail

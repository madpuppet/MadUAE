; MadUAE runtime support for GCC on the 68000 (vasm, Motorola syntax)
;
; Programs are built without a C library or libgcc (-nostdlib), so the helpers GCC calls have to come from somewhere:
;  - 32 bit multiply / divide / modulo: the 68000 only has 16 bit mulu/muls/divu/divs
;  - memcpy, memmove, memset, memcmp: GCC emits calls to these for struct copies, array initialisers and some loops
; Arguments are on the stack (4 bytes each), the result in d0. d0/d1/a0/a1 may be changed, everything else is kept.

	section	.text,code

	xdef	__mulsi3
	xdef	__udivsi3
	xdef	__umodsi3
	xdef	__divsi3
	xdef	__modsi3
	xdef	memcpy
	xdef	memmove
	xdef	memset
	xdef	memcmp

; d0 = a * b (the low 32 bits, so the same for signed and unsigned)
__mulsi3:
	move.w	4(sp),d0		; a high
	mulu.w	10(sp),d0		; * b low
	move.w	8(sp),d1		; b high
	mulu.w	6(sp),d1		; * a low
	add.w	d1,d0			; the cross terms (only their low word survives the << 16)
	swap	d0
	clr.w	d0
	move.w	6(sp),d1		; a low
	mulu.w	10(sp),d1		; * b low
	add.l	d1,d0
	rts

; d0 / d1 unsigned -> d0 quotient, d1 remainder. Division by zero gives 0, 0.
udivmod:
	movem.l	d2-d3,-(sp)
	tst.l	d1
	beq.s	.zero
	cmp.l	#$ffff,d1
	bhi.s	.long
	; 16 bit divisor: two divu.w (the first can't overflow, the second takes the first remainder)
	moveq	#0,d2
	swap	d0			; d0 = low:high
	move.w	d0,d2			; d2 = high word of the dividend
	divu.w	d1,d2			; d2 = remainder:quotient high
	move.w	d2,d0			; d0 = low:quotient high
	swap	d0			; d0 = quotient high:low
	move.w	d0,d2			; d2 = remainder:low
	divu.w	d1,d2			; d2 = remainder:quotient low
	move.w	d2,d0			; d0 = quotient
	clr.w	d2
	swap	d2
	move.l	d2,d1			; remainder
	movem.l	(sp)+,d2-d3
	rts
.long:	; 32 bit divisor: shift and subtract, one quotient bit at a time
	moveq	#0,d2			; remainder
	moveq	#31,d3
.loop:	add.l	d0,d0			; next dividend bit into X
	addx.l	d2,d2			; remainder = remainder * 2 + bit
	bcs.s	.sub			; went past 32 bits: certainly >= divisor
	cmp.l	d1,d2
	bcs.s	.next
.sub:	sub.l	d1,d2
	addq.l	#1,d0			; quotient bit
.next:	dbra	d3,.loop
	move.l	d2,d1
	movem.l	(sp)+,d2-d3
	rts
.zero:	moveq	#0,d0
	moveq	#0,d1
	movem.l	(sp)+,d2-d3
	rts

__udivsi3:
	move.l	4(sp),d0
	move.l	8(sp),d1
	bra.s	udivmod

__umodsi3:
	move.l	4(sp),d0
	move.l	8(sp),d1
	bsr.s	udivmod
	move.l	d1,d0
	rts

; signed: divide the magnitudes; the quotient is negative if the signs differ, the remainder takes the dividend's sign
__divsi3:
	move.l	d2,-(sp)
	move.l	8(sp),d0
	move.l	12(sp),d1
	move.l	d0,d2
	eor.l	d1,d2			; bit 31: result sign
	tst.l	d0
	bpl.s	.a
	neg.l	d0
.a:	tst.l	d1
	bpl.s	.b
	neg.l	d1
.b:	bsr	udivmod
	tst.l	d2
	bpl.s	.c
	neg.l	d0
.c:	move.l	(sp)+,d2
	rts

__modsi3:
	move.l	d2,-(sp)
	move.l	8(sp),d0
	move.l	12(sp),d1
	move.l	d0,d2			; bit 31: result sign
	bpl.s	.a
	neg.l	d0
.a:	tst.l	d1
	bpl.s	.b
	neg.l	d1
.b:	bsr	udivmod
	move.l	d1,d0
	tst.l	d2
	bpl.s	.c
	neg.l	d0
.c:	move.l	(sp)+,d2
	rts

; void *memcpy(void *dst, const void *src, size_t n) / memmove: copies backwards when the areas overlap that way
memcpy:
memmove:
	move.l	4(sp),d0		; dst, also the result
	move.l	d0,a0
	move.l	8(sp),a1
	move.l	12(sp),d1
	beq.s	.done
	cmp.l	a1,a0
	bhi.s	.back
.fwd:	move.b	(a1)+,(a0)+
	subq.l	#1,d1
	bne.s	.fwd
.done:	rts
.back:	add.l	d1,a0
	add.l	d1,a1
.bwd:	move.b	-(a1),-(a0)
	subq.l	#1,d1
	bne.s	.bwd
	rts

; void *memset(void *dst, int c, size_t n)
memset:
	move.l	4(sp),d0
	move.l	d0,a0
	move.l	8(sp),d1
	move.l	12(sp),a1
.loop:	cmpa.w	#0,a1
	beq.s	.done
	move.b	d1,(a0)+
	subq.l	#1,a1
	bra.s	.loop
.done:	rts

; int memcmp(const void *a, const void *b, size_t n)
memcmp:
	move.l	4(sp),a0
	move.l	8(sp),a1
	move.l	12(sp),d1
	moveq	#0,d0
.loop:	tst.l	d1
	beq.s	.done
	subq.l	#1,d1
	cmpm.b	(a1)+,(a0)+
	beq.s	.loop
	move.b	-1(a0),d0
	moveq	#0,d1
	move.b	-1(a1),d1
	sub.l	d1,d0
.done:	rts

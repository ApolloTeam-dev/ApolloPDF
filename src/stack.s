; ApolloPDF - run a function on a stack of its own.
; Copyright (C) 2026 ApolloTeam. Licensed under the GNU AGPL v3 or later.
;
; libnix ignores __stack (AKB toolchain/pitfalls/libnix-stack-variable-ignored.md)
; and MuPDF needs far more than a default 4 KB shell or icon stack. Doing the
; StackSwap() in C is unsafe: with -fomit-frame-pointer GCC addresses locals
; through SP, which StackSwap() changes under it. So the swap is done here,
; with no locals in between.
;
; Checked against AKB core/cpu-68080/coding-guidelines.md: no loops, short
; encodings, no table lookups. vasm -Fhunk -m68080 -m68881.
;
; int apdf_call_with_stack(int (*func)(void), APTR lower, ULONG size)
;   lower must be long aligned (AllocVec), size a multiple of 4.

_LVOStackSwap	equ	-732

		section	code,code
		xdef	_apdf_call_with_stack

_apdf_call_with_stack:
		movem.l	d2/a2/a6,-(sp)
		move.l	16(sp),a2		; func
		move.l	20(sp),d0		; lower
		move.l	24(sp),d1		; size
		lea	sss,a0
		move.l	d0,(a0)			; stk_Lower
		add.l	d0,d1
		move.l	d1,4(a0)		; stk_Upper
		move.l	d1,8(a0)		; stk_Pointer: start at the top
		move.l	4.w,a6
		jsr	_LVOStackSwap(a6)	; now on the new stack
		jsr	(a2)
		move.l	d0,d2			; keep the result
		lea	sss,a0
		move.l	4.w,a6
		jsr	_LVOStackSwap(a6)	; back on the caller's stack
		move.l	d2,d0
		movem.l	(sp)+,d2/a2/a6
		rts

		section	bss,bss
sss:		ds.l	3			; struct StackSwapStruct

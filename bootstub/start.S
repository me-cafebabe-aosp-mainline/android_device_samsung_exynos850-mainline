/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define SCTLR_M (1 << 0)
#define SCTLR_C (1 << 2)
#define SCTLR_I (1 << 12)
#define SCTLR_WXN (1 << 19)

/* Attribute 0: Device-nGnRnE, attribute 1: Normal, write-back */
#define MAIR_VAL 0xff00

/*
 * 32-bit VAs (all the stub touches is below 4 GiB, and walks start at
 * level 1 with 4 entries), 4 KiB granule, inner shareable write-back
 * walks, 36-bit PAs. TTBR1 walks are disabled, but TG1 still has to be a
 * valid granule size.
 */
#define TCR_T0SZ 32
#define TCR_WALK ((1 << 8) | (1 << 10) | (3 << 12))
#define TCR_EL1_VAL (TCR_T0SZ | TCR_WALK | (1 << 23) /* EPD1 */ | (2 << 30) /* TG1 4K */ | \
		     (1 << 32) /* IPS */)
#define TCR_EL2_VAL (TCR_T0SZ | TCR_WALK | (1 << 16) /* PS */ | (1 << 23) | (1 << 31) /* RES1 */)

#define CURRENT_EL2 (2 << 2)

/*
 * Header, see struct stub_header. S-BOOT jumps to the first instruction.
 */
	.section .text.head, "ax"
	.globl	_start
_start:
	b	entry
	.word	0
	.ascii	"A21SBST\0"
	.quad	stub_size		/* From the linker script */

	.text
entry:
	msr	daifset, #0xf
	mov	x19, x0			/* S-BOOT's device tree */
	adr	x20, _start		/* Where S-BOOT loaded us */

	mrs	x0, CurrentEL
	cmp	x0, #CURRENT_EL2
	b.eq	1f
	mrs	x21, sctlr_el1
	b	2f
1:	mrs	x21, sctlr_el2
2:
	adrp	x0, stack_top
	add	x0, x0, :lo12:stack_top
	mov	sp, x0

	mov	x0, x19
	mov	x1, x20
	bl	stub_relocate
	mov	x22, x0			/* Where we were moved to */

	/* Continue at stage2 in the new copy */
	adrp	x1, stage2
	add	x1, x1, :lo12:stage2
	sub	x1, x1, x20
	add	x1, x1, x22
	ic	iallu
	dsb	sy
	isb
	br	x1

stage2:
	adrp	x0, stack_top
	add	x0, x0, :lo12:stack_top
	mov	sp, x0

	mov	x0, x22			/* The header, in the new copy */
	mov	x1, x20			/* Where the kernel goes */
	mov	x2, x19
	mov	x3, x21
	bl	stub_main
	b	.

/* void mmu_enable(u64 *pgtable) */
	.globl	mmu_enable
mmu_enable:
	ldr	x1, =MAIR_VAL
	mrs	x9, CurrentEL
	cmp	x9, #CURRENT_EL2
	b.eq	1f

	msr	mair_el1, x1
	ldr	x2, =TCR_EL1_VAL
	msr	tcr_el1, x2
	msr	ttbr0_el1, x0
	isb
	tlbi	vmalle1
	dsb	sy
	isb
	mrs	x2, sctlr_el1
	orr	x2, x2, #SCTLR_M
	orr	x2, x2, #SCTLR_C
	orr	x2, x2, #SCTLR_I
	bic	x2, x2, #SCTLR_WXN
	msr	sctlr_el1, x2
	isb
	ret

1:	msr	mair_el2, x1
	ldr	x2, =TCR_EL2_VAL
	msr	tcr_el2, x2
	msr	ttbr0_el2, x0
	isb
	tlbi	alle2
	dsb	sy
	isb
	mrs	x2, sctlr_el2
	orr	x2, x2, #SCTLR_M
	orr	x2, x2, #SCTLR_C
	orr	x2, x2, #SCTLR_I
	bic	x2, x2, #SCTLR_WXN
	msr	sctlr_el2, x2
	isb
	ret

/* x10 = D-cache line size, x11 = x10 - 1 */
.macro dcache_line_size
	mrs	x9, ctr_el0
	ubfx	x9, x9, #16, #4
	mov	x10, #4
	lsl	x10, x10, x9
	sub	x11, x10, #1
.endm

/* void dcache_inval_range(ulong start, ulong end) */
	.globl	dcache_inval_range
dcache_inval_range:
	dcache_line_size
	bic	x0, x0, x11
1:	dc	ivac, x0
	add	x0, x0, x10
	cmp	x0, x1
	b.lo	1b
	dsb	sy
	ret

/* void dcache_clean_range(ulong start, ulong end), cleans and invalidates */
	.globl	dcache_clean_range
dcache_clean_range:
	dcache_line_size
	bic	x0, x0, x11
1:	dc	civac, x0
	add	x0, x0, x10
	cmp	x0, x1
	b.lo	1b
	dsb	sy
	ret

/*
 * void final_jump(ulong entry, ulong fdt, ulong start, ulong end, ulong sctlr)
 *
 * Clean and invalidate start to end, which holds the kernel and the stub
 * (which runs on with the MMU off), to the point of coherency, restore the
 * MMU and caches to how S-BOOT left them, and enter the kernel. Nothing
 * here touches memory.
 */
	.globl	final_jump
final_jump:
	dcache_line_size
	bic	x2, x2, x11
1:	dc	civac, x2
	add	x2, x2, x10
	cmp	x2, x3
	b.lo	1b
	dsb	sy

	mrs	x9, CurrentEL
	cmp	x9, #CURRENT_EL2
	b.eq	3f
	msr	sctlr_el1, x4
	b	4f
3:	msr	sctlr_el2, x4
4:	isb
	ic	iallu
	dsb	sy
	isb

	mov	x9, x0
	mov	x0, x1
	mov	x1, xzr
	mov	x2, xzr
	mov	x3, xzr
	br	x9

	.ltorg

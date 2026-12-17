/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

OUTPUT_ARCH(aarch64)
ENTRY(_start)

SECTIONS
{
	/* Where S-BOOT loads the kernel. The code is position independent
	 * (within 4 KiB granularity), as the stub moves itself. */
	. = 0x80080000;

	.text : {
		*(.text.head)
		*(.text .text.*)
	}

	.rodata : {
		*(.rodata .rodata.*)
	}

	.data : {
		*(.data .data.*)
	}

	.bss : ALIGN(4096) {
		*(.bss .bss.*)
		*(COMMON)
		. = ALIGN(16);
		. += 0x4000;
		stack_top = .;
	}

	/* Some data at the very end, so that the binary includes the .bss as
	 * zeroes, and the compressed kernel can follow it directly */
	.end : ALIGN(16) {
		QUAD(0)
		QUAD(0)
	}
	_stub_end = .;

	/DISCARD/ : {
		*(.comment)
		*(.note*)
		*(.eh_frame*)
	}
}

stub_size = _stub_end - ADDR(.text);

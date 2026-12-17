/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef unsigned long ulong;

/*
 * Header at the start of the stub. The compressed kernel follows the stub
 * directly, at stub_size, and is terminated by 4 zero bytes.
 */
struct stub_header {
    u32 code0;      /* Branch to the entry point */
    u32 code1;
    u8 magic[8];    /* STUB_MAGIC */
    u64 stub_size;  /* Size of the stub, padded */
};

#define STUB_MAGIC "A21SBST"

/* Failures, shown by filling the boot splash framebuffer with a color */
#define FAIL_BAD_PAYLOAD 0xffff0000 /* Red: no LZ4 compressed kernel after the stub */
#define FAIL_NO_ROOM 0xffffff00     /* Yellow: no room below the ramdisk/DTB */
#define FAIL_DECOMPRESS 0xffff00ff  /* Magenta: corrupt, or doesn't fit below the stub */
#define FAIL_BAD_KERNEL 0xff00ffff  /* Cyan: decompressed data isn't an Image */

/* lz4.c */
long lz4_legacy_size(const u8* src, ulong max_len);
long lz4_legacy_decompress(const u8* src, ulong src_len, u8* dst, ulong dst_len);

/* fdt.c */
int fdt_get_initrd(const void* fdt, ulong* start, ulong* end);

/* start.S */
void mmu_enable(u64* pgtable);
void dcache_inval_range(ulong start, ulong end);
void dcache_clean_range(ulong start, ulong end);

/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Boot stub that lets S-BOOT boot an LZ4 compressed kernel.
 *
 * S-BOOT loads the "kernel" of the boot image to 0x80080000, the ramdisk
 * and device tree further up, and enters it like Linux, with the device
 * tree address in x0. Here the kernel is this stub with Image.lz4 behind
 * it, which keeps the boot image small enough for the boot partition.
 *
 * The stub first moves itself and the compressed kernel up, to just below
 * the ramdisk (or the device tree, if there's no ramdisk), then decompresses
 * the kernel to where S-BOOT loaded the stub, which is where S-BOOT would
 * have put the kernel itself. The ramdisk and device tree aren't touched,
 * and nothing outside the range S-BOOT gives the kernel is written, so data
 * S-BOOT left for the kernel elsewhere, like the ECT, stays intact.
 *
 * Decompression runs with an identity mapped MMU and caches on, for
 * speed. The MMU is turned off again and the kernel cleaned to the point
 * of coherency before jumping to it, as the arm64 boot protocol requires.
 */

#include "stub.h"

/* arm64 Image header */
#define IMAGE_SIZE_OFFSET 0x10
#define IMAGE_MAGIC_OFFSET 0x38
#define IMAGE_MAGIC 0x644d5241 /* "ARMd" */

/* Boot splash framebuffer, and the DECON trigger S-BOOT leaves masked */
#define FB_BASE 0xfa000000UL
#define FB_SIZE (720 * 1600 * 4)
#define DECON_HW_SW_TRIG_CONTROL 0x13060070UL
#define DECON_HW_TRIG_UNMASKED 0x1281

#define DRAM_START 0x80000000UL
#define DRAM_END 0x100000000UL

#define RELOC_ALIGN 0x10000UL

/* Level 1 block descriptors, for a 4 KiB granule and 32-bit VAs */
#define PTE_BLOCK (1UL << 0)
#define PTE_ATTR_DEVICE (0UL << 2) /* MAIR attribute 0 */
#define PTE_ATTR_NORMAL (1UL << 2) /* MAIR attribute 1 */
#define PTE_SH_INNER (3UL << 8)
#define PTE_AF (1UL << 10)
#define PTE_PXN (1UL << 53)
#define PTE_XN (1UL << 54)
#define L1_BLOCK_SIZE 0x40000000UL

static u64 pgtable[4] __attribute__((aligned(4096)));

void final_jump(ulong entry, ulong fdt, ulong start, ulong end, ulong sctlr)
        __attribute__((noreturn));

static u64 get_le64(const u8* p) {
    u64 v = 0;
    int i;

    for (i = 7; i >= 0; i--) v = v << 8 | p[i];
    return v;
}

static void __attribute__((noreturn)) fail(u32 color) {
    volatile u32* fb = (volatile u32*)FB_BASE;
    ulong i;

    *(volatile u32*)DECON_HW_SW_TRIG_CONTROL = DECON_HW_TRIG_UNMASKED;
    for (i = 0; i < FB_SIZE / 4; i++) fb[i] = color;
    dcache_clean_range(FB_BASE, FB_BASE + FB_SIZE);

    for (;;) __asm__ volatile("wfe");
}


/*
 * The end of the memory the kernel and the stub may use: the start of the
 * ramdisk, or of the device tree if there's no ramdisk above the kernel.
 */
static ulong usable_end(ulong base, ulong fdt) {
    ulong initrd_start, initrd_end;
    ulong end = fdt;

    if (fdt <= base || fdt >= DRAM_END) fail(FAIL_NO_ROOM);
    if (!fdt_get_initrd((const void*)fdt, &initrd_start, &initrd_end) && initrd_start > base &&
        initrd_start < end)
        end = initrd_start;

    return end;
}

/* Copy len bytes from src up to dst, which may overlap it */
static void move_up(ulong dst, ulong src, ulong len) {
    ulong i = len;

    while (i % 8) {
        i--;
        *(volatile u8*)(dst + i) = *(volatile u8*)(src + i);
    }
    while (i) {
        i -= 8;
        *(volatile u64*)(dst + i) = *(volatile u64*)(src + i);
    }
}

/*
 * Stage 1, with the MMU off: move the stub and compressed kernel up to
 * just below the ramdisk. Returns the new address of the stub, and the size
 * of the compressed kernel in its header's code1 field, which is otherwise
 * unused.
 */
ulong stub_relocate(ulong fdt, struct stub_header* hdr) {
    ulong base = (ulong)hdr;
    ulong end = usable_end(base, fdt);
    ulong total, dst;
    long payload_size;

    /* The compressed kernel ends at its end marker */
    payload_size = lz4_legacy_size((const u8*)base + hdr->stub_size, end - base - hdr->stub_size);
    if (payload_size < 0) fail(FAIL_BAD_PAYLOAD);
    total = hdr->stub_size + payload_size;
    dst = (end - total) & ~(RELOC_ALIGN - 1);
    if (dst < base) fail(FAIL_NO_ROOM);

    move_up(dst, base, total);
    ((struct stub_header*)dst)->code1 = payload_size;

    return dst;
}

/*
 * Stage 2, running from the new location: decompress the kernel to where
 * S-BOOT loaded the stub, and jump to it.
 */
void __attribute__((noreturn)) stub_main(struct stub_header* hdr, ulong kernel, ulong fdt,
                                         ulong sctlr) {
    ulong stub = (ulong)hdr;
    const u8* payload = (const u8*)(stub + hdr->stub_size);
    ulong payload_size = hdr->code1;
    ulong stub_end = stub + hdr->stub_size + payload_size;
    ulong end = usable_end(kernel, fdt);
    ulong image_size;
    long len;

    /*
     * Everything accessed with the caches on lies between the kernel and
     * the end of the stub's copy. Drop stale lines for it now, and clean
     * and invalidate it all before entering the kernel.
     */
    dcache_inval_range(kernel, stub_end);

    pgtable[0] = 0 | PTE_BLOCK | PTE_ATTR_DEVICE | PTE_AF | PTE_PXN | PTE_XN;
    pgtable[1] = 0;
    pgtable[2] = DRAM_START | PTE_BLOCK | PTE_ATTR_NORMAL | PTE_SH_INNER | PTE_AF;
    pgtable[3] = DRAM_START + L1_BLOCK_SIZE | PTE_BLOCK | PTE_ATTR_NORMAL | PTE_SH_INNER | PTE_AF;
    mmu_enable(pgtable);

    /* The kernel may grow up to the stub, but not into it */
    len = lz4_legacy_decompress(payload, payload_size, (u8*)kernel, stub - kernel);
    if (len < IMAGE_MAGIC_OFFSET + 4) fail(FAIL_DECOMPRESS);

    if (*(volatile u32*)(kernel + IMAGE_MAGIC_OFFSET) != IMAGE_MAGIC) fail(FAIL_BAD_KERNEL);

    /* Its .bss mustn't run into the ramdisk or device tree either */
    image_size = get_le64((const u8*)kernel + IMAGE_SIZE_OFFSET);
    if (image_size > end - kernel) fail(FAIL_NO_ROOM);

    final_jump(kernel, fdt, kernel, stub_end, sctlr);
}

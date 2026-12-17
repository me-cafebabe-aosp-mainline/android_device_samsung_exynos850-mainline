/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Just enough of a flattened device tree walker to find where S-BOOT put
 * the ramdisk. Reads are done a byte at a time, as this runs with the MMU
 * off, where unaligned accesses fault.
 */

#include "stub.h"

#define FDT_MAGIC 0xd00dfeed
#define FDT_BEGIN_NODE 1
#define FDT_END_NODE 2
#define FDT_PROP 3
#define FDT_NOP 4
#define FDT_END 9

static u32 get_be32(const u8* p) {
    return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

static int str_eq(const u8* a, const char* b) {
    while (*a && *a == (u8)*b) {
        a++;
        b++;
    }
    return *a == (u8)*b;
}

static ulong str_len(const u8* s, const u8* end) {
    const u8* p = s;

    while (p < end && *p) p++;
    return p - s;
}

static ulong get_cells(const u8* p, u32 len) {
    if (len == 4) return get_be32(p);
    if (len == 8) return (ulong)get_be32(p) << 32 | get_be32(p + 4);
    return 0;
}

/* Get the ramdisk range from /chosen. Returns 0 if found, -1 otherwise. */
int fdt_get_initrd(const void* fdt, ulong* start, ulong* end) {
    const u8* base = fdt;
    const u8 *p, *pend, *strings;
    int depth = 0, in_chosen = 0;
    ulong initrd_start = 0, initrd_end = 0;

    if (get_be32(base) != FDT_MAGIC) return -1;

    p = base + get_be32(base + 8);
    pend = base + get_be32(base + 4);
    strings = base + get_be32(base + 12);

    while (p + 4 <= pend) {
        u32 tok = get_be32(p);

        p += 4;
        switch (tok) {
            case FDT_BEGIN_NODE: {
                ulong len = str_len(p, pend);

                depth++;
                in_chosen = depth == 2 && str_eq(p, "chosen");
                p += (len + 1 + 3) & ~3UL;
                break;
            }
            case FDT_END_NODE:
                if (depth == 2 && in_chosen) {
                    if (!initrd_start || initrd_end <= initrd_start) return -1;
                    *start = initrd_start;
                    *end = initrd_end;
                    return 0;
                }
                depth--;
                break;
            case FDT_PROP: {
                u32 len, nameoff;

                if (p + 8 > pend) return -1;
                len = get_be32(p);
                nameoff = get_be32(p + 4);
                p += 8;
                if (in_chosen && depth == 2) {
                    const u8* name = strings + nameoff;

                    if (str_eq(name, "linux,initrd-start"))
                        initrd_start = get_cells(p, len);
                    else if (str_eq(name, "linux,initrd-end"))
                        initrd_end = get_cells(p, len);
                }
                p += (len + 3) & ~3UL;
                break;
            }
            case FDT_NOP:
                break;
            default:
                return -1;
        }
    }

    return -1;
}

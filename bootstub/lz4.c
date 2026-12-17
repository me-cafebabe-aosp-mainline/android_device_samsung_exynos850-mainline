/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Decoder for the legacy LZ4 format, as written by "lz4 -l" for the
 * kernel's Image.lz4: a magic number, followed by blocks that are each a
 * little endian 32-bit compressed size and an LZ4 block of up to 8 MiB.
 * Some kernels append the uncompressed size, which is told apart from a
 * block by being larger than any compressed block can be (kernels are
 * larger than one 8 MiB block). The build adds
 * 4 zero bytes after it all, to mark the end.
 *
 * Copies are done a byte at a time, so that this works with the MMU off
 * too, and the compiler doesn't turn them into memcpy() calls.
 */

#include "stub.h"

#define LZ4_LEGACY_MAGIC 0x184c2102
#define LZ4_MIN_MATCH 4
/* LZ4_compressBound() of the 8 MiB legacy block size */
#define LZ4_LEGACY_MAX_BLOCK (0x800000 + 0x800000 / 255 + 16)

static u32 get_le32(const u8* p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24;
}

/* Decode one block, returning the number of bytes written, or -1 */
static long lz4_block(const u8* ip, const u8* iend, u8* out_start, u8* op, u8* oend) {
    u8* const block_start = op;

    while (ip < iend) {
        u32 token = *ip++;
        ulong len = token >> 4;
        ulong offset;

        /* Literals */
        if (len == 15) {
            u8 b;

            do {
                if (ip >= iend) return -1;
                b = *ip++;
                len += b;
            } while (b == 255);
        }
        if (len > (ulong)(iend - ip) || len > (ulong)(oend - op)) return -1;
        while (len--) *(volatile u8*)op++ = *ip++;

        /* The last sequence has literals only */
        if (ip == iend) break;

        /* Match */
        if (iend - ip < 2) return -1;
        offset = ip[0] | ip[1] << 8;
        ip += 2;
        if (!offset || offset > (ulong)(op - out_start)) return -1;

        len = token & 15;
        if (len == 15) {
            u8 b;

            do {
                if (ip >= iend) return -1;
                b = *ip++;
                len += b;
            } while (b == 255);
        }
        len += LZ4_MIN_MATCH;
        if (len > (ulong)(oend - op)) return -1;

        /* The match may overlap the output, so copy it forwards */
        {
            const u8* match = op - offset;

            while (len--) *(volatile u8*)op++ = *match++;
        }
    }

    return op - block_start;
}

/*
 * Find the size of the stream at src, up to and including the end marker,
 * looking no further than max_len. Returns -1 if it isn't a valid stream.
 */
long lz4_legacy_size(const u8* src, ulong max_len) {
    ulong pos = 4;
    int blocks = 0;

    if (max_len < 4 || get_le32(src) != LZ4_LEGACY_MAGIC) return -1;

    while (pos + 4 <= max_len) {
        u32 size = get_le32(src + pos);

        pos += 4;
        if (size == 0) return blocks ? (long)pos : -1;
        /* Concatenated streams, and the appended uncompressed size */
        if (size == LZ4_LEGACY_MAGIC || size > LZ4_LEGACY_MAX_BLOCK) continue;
        pos += size;
        blocks++;
    }

    return -1;
}

/* Decompress src to dst, returning the decompressed size, or -1 */
long lz4_legacy_decompress(const u8* src, ulong src_len, u8* dst, ulong dst_len) {
    const u8* ip = src + 4;
    const u8* const iend = src + src_len;
    u8* op = dst;
    u8* const oend = dst + dst_len;

    while (iend - ip >= 4) {
        u32 size = get_le32(ip);
        long n;

        ip += 4;
        if (size == 0) return op - dst;
        if (size == LZ4_LEGACY_MAGIC || size > LZ4_LEGACY_MAX_BLOCK) continue;
        if (size > (ulong)(iend - ip)) return -1;

        n = lz4_block(ip, ip + size, dst, op, oend);
        if (n < 0) return -1;
        ip += size;
        op += n;
    }

    return -1;
}

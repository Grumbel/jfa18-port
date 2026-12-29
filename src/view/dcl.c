/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */

/* Minimal PKWARE DCL implode decompressor (blast algorithm) used by
   Jane's F/A-18 CChunkFile (.CMF/.MCF/.FPF) and SKUNKCMP (.CMP) archives. */

#include "dcl.h"

#include <string.h>

#define MAXBITS 13

typedef struct {
    int count[MAXBITS + 1];
    short symbol[256];
} Huff;

typedef struct {
    const uint8_t *src;
    size_t len;
    size_t pos;
    int bitbuf;
    int bitcnt;
} Bits;

static int huff_init(Huff *h, const uint8_t *rep, int nrep) {
    short length[256];
    int offs[MAXBITS + 1];
    int i, sym = 0, len;
    for (i = 0; i < nrep; i++) {
        int count = (rep[i] >> 4) + 1;
        int bits = rep[i] & 0x0f;
        int k;
        if (bits > MAXBITS || sym + count > 256) {
            return -1;
        }
        for (k = 0; k < count; k++) {
            length[sym++] = (short)bits;
        }
    }
    memset(h->count, 0, sizeof h->count);
    for (i = 0; i < sym; i++) {
        h->count[length[i]]++;
    }
    offs[1] = 0;
    for (len = 1; len < MAXBITS; len++) {
        offs[len + 1] = offs[len] + h->count[len];
    }
    for (i = 0; i < sym; i++) {
        if (length[i] != 0) {
            h->symbol[offs[length[i]]++] = (short)i;
        }
    }
    return 0;
}

static int get_bits(Bits *b, int need, int *out) {
    int val = b->bitbuf;
    while (b->bitcnt < need) {
        if (b->pos >= b->len) {
            return -1;
        }
        val |= (int)b->src[b->pos++] << b->bitcnt;
        b->bitcnt += 8;
    }
    b->bitbuf = val >> need;
    b->bitcnt -= need;
    *out = val & ((1 << need) - 1);
    return 0;
}

static int decode_huff(Bits *b, const Huff *h, int *out) {
    int code = 0, first = 0, index = 0, len = 1;
    int left = b->bitcnt, buf = b->bitbuf;
    while (len <= MAXBITS) {
        int count;
        if (left == 0) {
            if (b->pos >= b->len) {
                return -1;
            }
            buf = b->src[b->pos++];
            left = 8;
        }
        code |= (buf & 1) ^ 1;
        buf >>= 1;
        left--;
        count = h->count[len];
        if (code < first + count) {
            b->bitbuf = buf;
            b->bitcnt = left;
            *out = h->symbol[index + (code - first)];
            return 0;
        }
        index += count;
        first = (first + count) << 1;
        code <<= 1;
        len++;
    }
    return -1;
}

int dcl_explode(const uint8_t *src, size_t src_len,
                uint8_t *dst, size_t dst_cap, size_t *out_len) {
    static const uint8_t litlen[] = {
        11, 124, 8, 7, 28, 7, 188, 13, 76, 4, 10, 8, 12, 10, 12, 10, 8, 23, 8,
        9, 7, 6, 7, 8, 7, 6, 55, 8, 23, 24, 12, 11, 7, 9, 11, 12, 6, 7, 22, 5,
        7, 24, 6, 11, 9, 6, 7, 22, 7, 11, 38, 7, 9, 8, 25, 11, 8, 11, 9, 12,
        8, 12, 5, 38, 5, 38, 5, 11, 7, 5, 6, 21, 6, 10, 53, 8, 7, 24, 10, 27,
        44, 253, 253, 253, 252, 252, 252, 13, 12, 45, 12, 45, 12, 61, 12, 45,
        44, 173
    };
    static const uint8_t lenlen[] = {2, 35, 36, 53, 38, 23};
    static const uint8_t distlen[] = {2, 20, 53, 230, 247, 151, 248};
    static const int base[16] = {3, 2, 4, 5, 6, 7, 8, 9, 10, 12, 16, 24, 40, 72, 136, 264};
    static const int extra[16] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8};
    static int inited = 0;
    static Huff h_lit, h_len, h_dist;
    Bits bs;
    int lit, dict;
    size_t out = 0;

    if (!inited) {
        if (huff_init(&h_lit, litlen, (int)sizeof litlen) ||
            huff_init(&h_len, lenlen, (int)sizeof lenlen) ||
            huff_init(&h_dist, distlen, (int)sizeof distlen)) {
            return -1;
        }
        inited = 1;
    }
    if (!src || src_len < 2 || !dst) {
        return -1;
    }
    lit = src[0];
    dict = src[1];
    if (lit > 1 || dict < 4 || dict > 6) {
        return -1;
    }
    bs.src = src;
    bs.len = src_len;
    bs.pos = 2;
    bs.bitbuf = 0;
    bs.bitcnt = 0;

    for (;;) {
        int flag;
        if (get_bits(&bs, 1, &flag)) {
            return -1;
        }
        if (flag) {
            int sym, ex, length, dsym, dbits, dlow, i;
            size_t dist, start;
            if (decode_huff(&bs, &h_len, &sym) || sym < 0 || sym >= 16) {
                return -1;
            }
            if (get_bits(&bs, extra[sym], &ex)) {
                return -1;
            }
            length = base[sym] + ex;
            if (length == 519) {
                break;
            }
            if (decode_huff(&bs, &h_dist, &dsym)) {
                return -1;
            }
            dbits = (length == 2) ? 2 : dict;
            if (get_bits(&bs, dbits, &dlow)) {
                return -1;
            }
            dist = (size_t)((dsym << dbits) + dlow + 1);
            if (dist > out || out + (size_t)length > dst_cap) {
                return -1;
            }
            start = out - dist;
            for (i = 0; i < length; i++) {
                dst[out++] = dst[start + (size_t)i];
            }
        } else {
            int byte;
            if (lit) {
                if (decode_huff(&bs, &h_lit, &byte)) {
                    return -1;
                }
            } else {
                if (get_bits(&bs, 8, &byte)) {
                    return -1;
                }
            }
            if (out >= dst_cap) {
                return -1;
            }
            dst[out++] = (uint8_t)byte;
        }
    }
    if (out_len) {
        *out_len = out;
    }
    return 0;
}

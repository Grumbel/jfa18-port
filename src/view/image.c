/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "image.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t ru16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t ru32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int32_t ri32(const uint8_t *p) {
    return (int32_t)ru32(p);
}

static void set_err(char *err, size_t n, const char *msg) {
    if (err && n) {
        snprintf(err, n, "%s", msg);
    }
}

void image_free(Image *image) {
    free(image->rgba);
    image->rgba = NULL;
    image->w = image->h = 0;
}

/* Transparent texels keep a neighbor's color so GL_LINEAR does not blend
   in the key color. One pass covers every texel a linear sample can mix
   with an opaque pixel. */
static void bleed_transparent(uint8_t *rgba, int w, int h) {
    uint8_t *src;
    size_t n = (size_t)w * (size_t)h;
    size_t i;
    int y, x, any = 0;
    for (i = 0; i < n; i++) {
        if (rgba[i * 4 + 3] == 0) {
            any = 1;
            break;
        }
    }
    if (!any) {
        return;
    }
    src = malloc(n * 4);
    if (!src) {
        return;
    }
    memcpy(src, rgba, n * 4);
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            uint8_t *px = rgba + ((size_t)y * (size_t)w + (size_t)x) * 4;
            int r = 0, g = 0, b = 0, count = 0;
            int dy, dx;
            if (px[3] != 0) {
                continue;
            }
            for (dy = -1; dy <= 1; dy++) {
                for (dx = -1; dx <= 1; dx++) {
                    int xx = x + dx, yy = y + dy;
                    const uint8_t *np;
                    if (dx == 0 && dy == 0) {
                        continue;
                    }
                    if (xx < 0 || yy < 0 || xx >= w || yy >= h) {
                        continue;
                    }
                    np = src + ((size_t)yy * (size_t)w + (size_t)xx) * 4;
                    if (np[3] == 0) {
                        continue;
                    }
                    r += np[0];
                    g += np[1];
                    b += np[2];
                    count++;
                }
            }
            if (count) {
                px[0] = (uint8_t)(r / count);
                px[1] = (uint8_t)(g / count);
                px[2] = (uint8_t)(b / count);
            }
        }
    }
    free(src);
}

/* Reads one RLE byte-run. *at advances. Returns 0 on success. */
static int pcx_rle(const uint8_t *b, size_t n, size_t *at, uint8_t *dst, size_t want) {
    size_t filled = 0;
    while (filled < want) {
        uint8_t c;
        unsigned run, i;
        if (*at >= n) {
            return -1;
        }
        c = b[(*at)++];
        if (c >= 0xc0) {
            run = c & 0x3f;
            if (*at >= n) {
                return -1;
            }
            c = b[(*at)++];
        } else {
            run = 1;
        }
        for (i = 0; i < run && filled < want; i++) {
            dst[filled++] = c;
        }
    }
    return 0;
}

static int load_pcx(const uint8_t *b, size_t n, Image *image, char *err, size_t err_size) {
    int w, h, bpp, planes, y, x;
    unsigned bpl;
    uint8_t *idx = NULL;
    uint8_t *row = NULL;
    const uint8_t *pal;
    size_t at;
    if (n < 128 || b[0] != 10 || b[2] != 1) {
        set_err(err, err_size, "not a PCX file");
        return -1;
    }
    w = (int)ru16(b + 8) - (int)ru16(b + 4) + 1;
    h = (int)ru16(b + 10) - (int)ru16(b + 6) + 1;
    bpp = b[3];
    planes = b[65];
    bpl = ru16(b + 66);
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192 || bpl == 0 || bpl > 16384) {
        set_err(err, err_size, "PCX dimensions are unusable");
        return -1;
    }
    image->rgba = malloc((size_t)w * (size_t)h * 4);
    if (!image->rgba) {
        set_err(err, err_size, "out of memory");
        return -1;
    }
    image->w = w;
    image->h = h;
    at = 128;
    if (bpp == 8 && planes == 1) {
        idx = malloc((size_t)w * (size_t)h);
        row = malloc(bpl);
        if (!idx || !row) {
            free(idx);
            free(row);
            image_free(image);
            set_err(err, err_size, "out of memory");
            return -1;
        }
        for (y = 0; y < h; y++) {
            if (pcx_rle(b, n, &at, row, bpl)) {
                free(idx);
                free(row);
                image_free(image);
                set_err(err, err_size, "PCX run ended early");
                return -1;
            }
            memcpy(idx + (size_t)y * (size_t)w, row, (size_t)w);
        }
        free(row);
        if (n < 769 || b[n - 769] != 12) {
            free(idx);
            image_free(image);
            set_err(err, err_size, "PCX has no 256-color palette");
            return -1;
        }
        pal = b + n - 768;
        for (y = 0; y < h; y++) {
            for (x = 0; x < w; x++) {
                uint8_t i = idx[(size_t)y * (size_t)w + (size_t)x];
                uint8_t *px = image->rgba + ((size_t)y * (size_t)w + (size_t)x) * 4;
                px[0] = pal[i * 3];
                px[1] = pal[i * 3 + 1];
                px[2] = pal[i * 3 + 2];
                /* Index 0 is the color key: the background of wheels,
                   craters, and insignia. The RGB is not always black. */
                px[3] = i ? 255 : 0;
            }
        }
        free(idx);
        bleed_transparent(image->rgba, w, h);
        return 0;
    }
    if (bpp == 8 && planes == 3) {
        row = malloc((size_t)bpl * 3);
        if (!row) {
            image_free(image);
            set_err(err, err_size, "out of memory");
            return -1;
        }
        for (y = 0; y < h; y++) {
            if (pcx_rle(b, n, &at, row, (size_t)bpl * 3)) {
                free(row);
                image_free(image);
                set_err(err, err_size, "PCX run ended early");
                return -1;
            }
            for (x = 0; x < w; x++) {
                uint8_t *px = image->rgba + ((size_t)y * (size_t)w + (size_t)x) * 4;
                px[0] = row[x];
                px[1] = row[bpl + x];
                px[2] = row[bpl * 2 + x];
                px[3] = 255;
            }
        }
        free(row);
        return 0;
    }
    image_free(image);
    set_err(err, err_size, "PCX bit depth is not 8-bit or 24-bit");
    return -1;
}

static int load_bmp(const uint8_t *b, size_t n, Image *image, char *err, size_t err_size) {
    uint32_t off, dib, comp;
    int32_t w, hsigned;
    int h, topdown, bpp, y, x;
    if (n < 54 || b[0] != 'B' || b[1] != 'M') {
        set_err(err, err_size, "not a BMP file");
        return -1;
    }
    off = ru32(b + 10);
    dib = ru32(b + 14);
    if (dib < 40 || off > n) {
        set_err(err, err_size, "BMP header is truncated");
        return -1;
    }
    w = ri32(b + 18);
    hsigned = ri32(b + 22);
    topdown = hsigned < 0;
    h = topdown ? -hsigned : hsigned;
    bpp = ru16(b + 28);
    comp = ru32(b + 30);
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192 || comp != 0) {
        set_err(err, err_size, "BMP is compressed or an unusual size");
        return -1;
    }
    image->rgba = malloc((size_t)w * (size_t)h * 4);
    if (!image->rgba) {
        set_err(err, err_size, "out of memory");
        return -1;
    }
    image->w = w;
    image->h = h;
    if (bpp == 24) {
        unsigned stride = ((unsigned)w * 3u + 3u) & ~3u;
        for (y = 0; y < h; y++) {
            int src_y = topdown ? y : h - 1 - y;
            const uint8_t *row = b + off + (size_t)src_y * stride;
            if ((size_t)(row - b) + stride > n) {
                image_free(image);
                set_err(err, err_size, "BMP pixel data is truncated");
                return -1;
            }
            for (x = 0; x < w; x++) {
                uint8_t *px = image->rgba + ((size_t)y * (size_t)w + (size_t)x) * 4;
                px[0] = row[x * 3 + 2];
                px[1] = row[x * 3 + 1];
                px[2] = row[x * 3];
                px[3] = 255;
            }
        }
        return 0;
    }
    if (bpp == 8) {
        unsigned stride = ((unsigned)w + 3u) & ~3u;
        const uint8_t *pal = b + 14 + dib;
        if ((size_t)(pal - b) + 256 * 4 > n) {
            image_free(image);
            set_err(err, err_size, "BMP palette is truncated");
            return -1;
        }
        for (y = 0; y < h; y++) {
            int src_y = topdown ? y : h - 1 - y;
            const uint8_t *row = b + off + (size_t)src_y * stride;
            if ((size_t)(row - b) + stride > n) {
                image_free(image);
                set_err(err, err_size, "BMP pixel data is truncated");
                return -1;
            }
            for (x = 0; x < w; x++) {
                const uint8_t *c = pal + row[x] * 4;
                uint8_t *px = image->rgba + ((size_t)y * (size_t)w + (size_t)x) * 4;
                px[0] = c[2];
                px[1] = c[1];
                px[2] = c[0];
                px[3] = 255;
            }
        }
        return 0;
    }
    image_free(image);
    set_err(err, err_size, "BMP bit depth is not 8-bit or 24-bit");
    return -1;
}

static int load_tga(const uint8_t *b, size_t n, Image *image, char *err, size_t err_size) {
    int w, h, bpp, top, y, x;
    unsigned idlen;
    size_t at;
    if (n < 18) {
        set_err(err, err_size, "not a TGA file");
        return -1;
    }
    idlen = b[0];
    if (b[2] != 2) {
        set_err(err, err_size, "TGA is not uncompressed true color");
        return -1;
    }
    w = ru16(b + 12);
    h = ru16(b + 14);
    bpp = b[16];
    top = (b[17] & 0x20) != 0;
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192 || (bpp != 24 && bpp != 32)) {
        set_err(err, err_size, "TGA dimensions or depth are unusable");
        return -1;
    }
    at = 18u + idlen;
    image->rgba = malloc((size_t)w * (size_t)h * 4);
    if (!image->rgba) {
        set_err(err, err_size, "out of memory");
        return -1;
    }
    image->w = w;
    image->h = h;
    for (y = 0; y < h; y++) {
        int dy = top ? y : h - 1 - y;
        for (x = 0; x < w; x++) {
            uint8_t *px;
            if (at + (bpp / 8) > n) {
                image_free(image);
                set_err(err, err_size, "TGA pixel data is truncated");
                return -1;
            }
            px = image->rgba + ((size_t)dy * (size_t)w + (size_t)x) * 4;
            px[2] = b[at];
            px[1] = b[at + 1];
            px[0] = b[at + 2];
            px[3] = bpp == 32 ? b[at + 3] : 255;
            at += bpp / 8;
        }
    }
    return 0;
}

int image_load_mem(const uint8_t *bytes, size_t size, Image *image, char *err, size_t err_size) {
    memset(image, 0, sizeof *image);
    if (size >= 2 && bytes[0] == 10 && bytes[2] == 1) {
        return load_pcx(bytes, size, image, err, err_size);
    }
    if (size >= 2 && bytes[0] == 'B' && bytes[1] == 'M') {
        return load_bmp(bytes, size, image, err, err_size);
    }
    return load_tga(bytes, size, image, err, err_size);
}

int image_load_file(const char *path, Image *image, char *err, size_t err_size) {
    FILE *f = fopen(path, "rb");
    uint8_t *buf;
    long len;
    int rc;
    memset(image, 0, sizeof *image);
    if (!f) {
        set_err(err, err_size, "could not open the image");
        return -1;
    }
    if (fseek(f, 0, SEEK_END) || (len = ftell(f)) < 0 || fseek(f, 0, SEEK_SET)) {
        fclose(f);
        set_err(err, err_size, "could not read the image size");
        return -1;
    }
    buf = malloc((size_t)len);
    if (!buf) {
        fclose(f);
        set_err(err, err_size, "out of memory");
        return -1;
    }
    if (fread(buf, 1, (size_t)len, f) != (size_t)len) {
        free(buf);
        fclose(f);
        set_err(err, err_size, "short read");
        return -1;
    }
    fclose(f);
    rc = image_load_mem(buf, (size_t)len, image, err, err_size);
    free(buf);
    return rc;
}

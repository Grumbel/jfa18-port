/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef FA18_IMAGE_H
#define FA18_IMAGE_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t *rgba; /* tightly packed, row 0 is the top */
    int w, h;
} Image;

void image_free(Image *image);

/* Decodes PCX (8-bit or 24-bit), uncompressed BMP (8-bit or 24-bit),
   and uncompressed TGA (24-bit or 32-bit). On an 8-bit PCX, palette
   index 0 is transparent. Returns 0 on success. */
int image_load_file(const char *path, Image *image, char *err, size_t err_size);
int image_load_mem(const uint8_t *bytes, size_t size, Image *image, char *err, size_t err_size);

#endif

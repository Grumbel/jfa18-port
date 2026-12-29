/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef FA18_DCL_H
#define FA18_DCL_H

#include <stddef.h>
#include <stdint.h>

/* Decompresses a PKWARE Data Compression Library (implode) stream into dst
   (capacity dst_cap). Writes the exact output size to *out_len if non-NULL.
   Returns 0 on success, -1 on malformed or truncated input. */
int dcl_explode(const uint8_t *src, size_t src_len,
                uint8_t *dst, size_t dst_cap, size_t *out_len);

#endif

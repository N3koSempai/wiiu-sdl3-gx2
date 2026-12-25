/* Copyright (c) 2026 n3kosempai
 * SPDX-License-Identifier: Zlib
 *
 * Loader of the compute blocks (14 = header, 15 = program) of a .gsh: WUT's GFD library only loads graphics shaders.
 * It works on the big-endian bytes of the file, so it can also be tested on a PC. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define CGSH_HEADER_STRUCT_SIZE 0x84u /* sizeof(GX2ComputeShader) on the console */

typedef struct {
    const uint8_t *header;  uint32_t header_size;
    const uint8_t *program; uint32_t program_size;
} CgshBlocks;

/* Finds the first compute shader. Returns 0, or a negative value if the file is not a valid .gsh with one. */
int cgsh_find(const void *file, size_t size, CgshBlocks *out);

/* Copies the header block to 'header' (header_size bytes) and turns its file offsets into addresses, as they will be seen by
 * the reader: 'header_address' is the 32-bit address of 'header'. Returns 0 or a negative value. */
int cgsh_relocate(const CgshBlocks *b, void *header, uint32_t header_address);

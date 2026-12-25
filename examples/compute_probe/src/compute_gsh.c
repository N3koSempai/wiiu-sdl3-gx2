/* Copyright (c) 2026 n3kosempai
 * SPDX-License-Identifier: Zlib */
#include "compute_gsh.h"
#include <string.h>

static uint32_t rd32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

int cgsh_find(const void *file, size_t size, CgshBlocks *out)
{
    const uint8_t *f = file;
    memset(out, 0, sizeof(*out));
    if (size < 32 || rd32(f) != 0x47667832u /* Gfx2 */ || rd32(f + 8) != 7) {
        return -1;
    }
    for (size_t off = rd32(f + 4); off <= size && size - off >= 32;) {
        const uint8_t *h = f + off;
        if (rd32(h) != 0x424c4b7bu /* BLK{ */) {
            return -2;
        }
        uint32_t header_size = rd32(h + 4), type = rd32(h + 16), data_size = rd32(h + 20);
        if (header_size < 32 || header_size > size - off || data_size > size - off - header_size) {
            return -3;
        }
        if (type == 14 && !out->header) {
            out->header = h + header_size; out->header_size = data_size;
        } else if (type == 15 && !out->program) {
            out->program = h + header_size; out->program_size = data_size;
        } else if (type == 1 /* end of file */) {
            break;
        }
        off += (size_t)header_size + data_size;
    }
    return out->header && out->program && out->header_size >= CGSH_HEADER_STRUCT_SIZE + 40 && out->program_size ? 0 : -4;
}

int cgsh_relocate(const CgshBlocks *b, void *header, uint32_t header_address)
{
    uint8_t *h = header;
    const uint32_t size = b->header_size;
    memcpy(h, b->header, size);
    /* The last 40 bytes describe the relocation table: a list of the offsets of the words to patch. */
    const uint8_t *r = h + size - 40;
    uint32_t count = rd32(r + 32), table = rd32(r + 36) & 0xFFFFFu;
    if (rd32(r) != 0x7d424c4bu /* }BLK */ || table > size || count > (size - table) / 4) {
        return -1;
    }
    for (uint32_t i = 0; i < count; i++) {
        uint32_t at = rd32(h + table + 4 * i) & 0xFFFFFu;
        if (at > size - 4) {
            return -2;
        }
        uint32_t value = rd32(h + at), tag = value & 0xFFF00000u, target = value & 0xFFFFFu;
        if ((tag != 0xd0600000u && tag != 0xca700000u) || target >= size) {
            return -3;
        }
        wr32(h + at, header_address + target);
    }
    return 0;
}

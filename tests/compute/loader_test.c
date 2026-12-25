/* Host test of examples/compute_probe/src/compute_gsh.c: loads a .gsh made by computec and checks what the console will see.
 *   loader_test <file.gsh> <groupX> <groupY> <uniformBlocks> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compute_gsh.h"

static uint32_t rd32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s: %s\n", argv[1], #c); return 1; } } while (0)

int main(int argc, char **argv)
{
    static uint8_t file[1 << 16], header[1 << 14];
    const uint32_t base = 0x10000000u;
    CHECK(argc == 5);
    FILE *f = fopen(argv[1], "rb");
    CHECK(f);
    size_t size = fread(file, 1, sizeof(file), f);
    fclose(f);
    CgshBlocks b;
    CHECK(cgsh_find(file, size, &b) == 0);
    CHECK(b.header_size <= sizeof(header));
    CHECK(cgsh_relocate(&b, header, base) == 0);
    CHECK(rd32(header + 0x30) == b.program_size);
    CHECK(rd32(header + 0x60) == (uint32_t)atoi(argv[2]));
    CHECK(rd32(header + 0x64) == (uint32_t)atoi(argv[3]));
    uint32_t blocks = rd32(header + 0x38);
    CHECK(blocks == (uint32_t)atoi(argv[4]));
    for (uint32_t i = 0; i < blocks; i++) { /* each block: name pointer, offset, size */
        uint32_t array = rd32(header + 0x3C) - base;
        CHECK(array + 12 * (i + 1) <= b.header_size);
        uint32_t name = rd32(header + array + 12 * i) - base;
        CHECK(name < b.header_size && memchr(header + name, 0, b.header_size - name));
    }
    CHECK(cgsh_find(file, 40, &b) != 0); /* a truncated file is rejected */
    printf("ok   %s\n", argv[1]);
    return 0;
}

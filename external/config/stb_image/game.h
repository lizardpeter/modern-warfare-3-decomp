/* What the game changed in stb_image 1.29, as far as the functions in records/library.tsv need it (included ahead of
   stb_image.c, whose own file stays upstream's): every allocation comes from the caller's memory (stbi_set_memglob) unless
   there are functions for it, which the multiplayer exe never sets. Names from the Xbox 360 reference's PDB. */
#pragma once
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct { unsigned char *data; unsigned int index, size; } stbi_mem;
void *(*alt_stb_malloc)(size_t size);
void (*alt_stb_free)(void *p);

static void *stb_malloc(size_t size)
{
    unsigned int index = stbi_mem.index;
    if (alt_stb_malloc)
        return alt_stb_malloc(size);
    if (index + size >= stbi_mem.size)
        return NULL;
    stbi_mem.index = (unsigned int)(index + size);
    return stbi_mem.data + index;
}

static void stb_free(void *p)
{
    if (alt_stb_free)
        alt_stb_free(p);
}

#define malloc stb_malloc
#define free stb_free

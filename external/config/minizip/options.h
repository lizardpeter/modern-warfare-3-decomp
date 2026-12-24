/* minizip (from zlib 1.4) for the enhanced build (included ahead of both its files). This repo's own. */
#pragma once
#define Z_PREFIX       /* as external/zlib-1.4 is built */
#define Z_SOLO
#define NO_GZIP
#define NOUNCRYPT      /* the game has no encrypted archives, and its reader never read them */
#define NO_ERRNO_H
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

/* With Z_SOLO zlib has no allocator of its own, and unzip.c asks for zlib's */
static void *minizip_alloc(void *opaque, unsigned items, unsigned size)
{
	(void)opaque;
	return calloc(items, size);
}

static void minizip_free(void *opaque, void *address)
{
	(void)opaque;
	free(address);
}

static inline int minizip_inflate_init(z_streamp stream, int bits)
{
	stream->zalloc = minizip_alloc;
	stream->zfree = minizip_free;
	return inflateInit2_(stream, bits, ZLIB_VERSION, (int)sizeof(z_stream));
}

#undef inflateInit2
#define inflateInit2(stream, bits) minizip_inflate_init(stream, bits)

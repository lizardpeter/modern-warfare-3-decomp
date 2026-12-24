// The game's zlib, enhanced (P0041, B0041): zlib 1.4 instead of 1.1.4.
//
// Fast files, zips, stored files, raw files and network messages all go through these seven functions; nothing else in the exe
// looks inside a stream's state, so they are replaced together: a state one of them makes is only ever seen by the others.
// The exe has two copies of inflate (the fast files' and the zips'), which are the same code.
//
// The game's z_stream ends before zlib's last field, `reserved`, which no version of zlib reads or writes.
//
// Compression stays at the fastest level, which the game's build always used whatever it asked for.
extern "C" {
#define Z_PREFIX
#define Z_SOLO
#define NO_GZIP
#include "../../external/zlib-1.4/zlib.h"
void *malloc(size_t size);
void free(void *p);
}
#include <stddef.h>
#include <string.h>

namespace {

const int kGameStreamSize = 80;
static_assert(offsetof(z_stream, next_out) == 0x10 && offsetof(z_stream, msg) == 0x20 && offsetof(z_stream, state) == 0x28 &&
              offsetof(z_stream, zalloc) == 0x30 && offsetof(z_stream, zfree) == 0x38 && offsetof(z_stream, opaque) == 0x40 &&
              offsetof(z_stream, adler) == 0x4C && offsetof(z_stream, reserved) == kGameStreamSize, "z_stream");

// What opaque points at when the caller gives a buffer of its own (Zip_InitThreadMemory, 140113B50)
struct ZipThreadMemory
{
	int used;             // blocks handed out
	int ends[128];        // ends[0] is 0; ends[n]: where block n ends
	int size;             // the bytes behind it
	unsigned char *data;
};
static_assert(offsetof(ZipThreadMemory, size) == 0x204 && offsetof(ZipThreadMemory, data) == 0x208 &&
              sizeof(ZipThreadMemory) == 0x210, "ZipThreadMemory");

// zcalloc and zcfree (140113BA0, 140113BE0), except that a block has to fit (B0041) and starts at a multiple of 16
voidpf GameAlloc(voidpf opaque, uInt items, uInt size)
{
	const unsigned long long bytes = static_cast<unsigned long long>(items) * size;
	if (!opaque)
	{
		void *const p = malloc(bytes);
		if (p)
			memset(p, 0, bytes);
		return p;
	}
	ZipThreadMemory *const memory = static_cast<ZipThreadMemory *>(opaque);
	if (memory->used < 0 || memory->used >= 127)
		return nullptr;
	const unsigned long long from = (static_cast<unsigned int>(memory->ends[memory->used]) + 15ull) & ~15ull;
	if (memory->size < 0 || from + bytes > static_cast<unsigned int>(memory->size))
		return nullptr;
	memory->ends[++memory->used] = static_cast<int>(from + bytes);
	return memory->data + from;
}

void GameFree(voidpf opaque, voidpf address)
{
	if (opaque)
		--static_cast<ZipThreadMemory *>(opaque)->used;  // the last one first, as zlib frees them
	else
		free(address);
}

// The original's checks and defaults. A stream set up by Zip_InitThreadMemory has the exe's zcalloc as its zalloc, and
// that is the only one the game has: every stream uses the ones above.
int Prepare(z_streamp strm, const char *version, int stream_size)
{
	if (!version || version[0] != '1' || stream_size != kGameStreamSize)
		return Z_VERSION_ERROR;
	if (!strm)
		return Z_STREAM_ERROR;
	if (!strm->zalloc)
		strm->opaque = nullptr;
	strm->zalloc = GameAlloc;
	strm->zfree = GameFree;
	return Z_OK;
}

}  // namespace

extern "C" {

// Store 1401130D0. inflateInit_ (140113290) is a jump here with 15 bits, and stays the exe's.
int lib_zlib_inflateInit2_(z_streamp strm, int bits, const char *version, int stream_size)
{
	const int error = Prepare(strm, version, stream_size);
	return error != Z_OK ? error : z_inflateInit2_(strm, bits, ZLIB_VERSION, sizeof(z_stream));
}

// Store 140112C20, the fast files' and raw files'
int lib_zlib_inflate(z_streamp strm, int flush)
{
	return z_inflate(strm, flush);
}

// Store 14035C3F0, the zips' and the network's
int lib_zlib_inflate_2(z_streamp strm, int flush)
{
	return z_inflate(strm, flush);
}

// Store 140113070
int lib_zlib_inflateEnd(z_streamp strm)
{
	return z_inflateEnd(strm);
}

// Store 14035ACE0
int lib_zlib_deflateInit_(z_streamp strm, int, const char *version, int stream_size)
{
	const int error = Prepare(strm, version, stream_size);
	return error != Z_OK ? error : z_deflateInit_(strm, Z_BEST_SPEED, ZLIB_VERSION, sizeof(z_stream));
}

// Store 14035A570
int lib_zlib_deflate(z_streamp strm, int flush)
{
	return z_deflate(strm, flush);
}

// Store 14035A8C0
int lib_zlib_deflateEnd(z_streamp strm)
{
	return z_deflateEnd(strm);
}

}

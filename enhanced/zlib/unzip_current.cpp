// The game's zip reader, enhanced (P0045, B0050 to B0052): minizip's unzip.c from zlib 1.4 instead of 0.15 (1998).
//
// The file system reads its .iwd archives through these thirteen functions, replaced together: a handle one of them makes is
// only ever used by the others. Outside them the file system looks into a handle in three ways, and GameZip is laid out for
// them (docs/external-libraries.md lists every place):
// - FS_FOpenFileRead (1403031B0) saves the pointers at 0x00 and 0x80, moves to an entry, copies the handle's first 0x88 bytes
//   onto themselves, and puts the two pointers back;
// - it, FS_Seek (1403059B0) and FS_FileLength (1403067A0) read the opened entry's size at 0x48.
//
// Every handle has its own FILE, as in the original, and nothing here is shared between handles: the threads that open files
// at the same time (the main thread, the streaming threads) never meet.
extern "C" {
#define Z_PREFIX
#define Z_SOLO
#define NO_GZIP
#include "../../external/zlib-1.4/zlib.h"
#include "../../external/minizip-1.4/contrib/minizip/unzip.h"
}
#include <stddef.h>
#include <string.h>

namespace {

struct GameZip
{
	FILE *file;                 // 00: the archive
	unsigned char unused[0x40];
	unsigned int size;          // 48: the opened entry's size, uncompressed
	unsigned char unused2[0x34];
	void *reading;              // 80: the original's reading state
	// what the game doesn't know about
	unzFile zip;
	unsigned long long fileSize, at;        // and where minizip reads next
	unsigned long long windowStart;         // the part of the archive in window
	unsigned int windowSize;
	bool open;                  // an entry is being read
	bool check;                 // and its CRC is wanted
	unsigned char window[4096];
};
static_assert(offsetof(GameZip, file) == 0 && offsetof(GameZip, size) == 0x48 && offsetof(GameZip, reading) == 0x80 &&
              offsetof(GameZip, zip) == 0x88, "GameZip");
static_assert(sizeof(unz_global_info) == 8 && sizeof(unz_file_info) == 0x50 && offsetof(unz_file_info, crc) == 0x14 &&
              offsetof(unz_file_info, uncompressed_size) == 0x1C, "what the game passes");

const unsigned long long kLargestArchive = 0xFFFFFFFF;  // the game keeps an entry's place in 32 bits
const unsigned long long kLargestEntry = 0x7FFFFFFF;    // and byte counts in an int
const unsigned long long kDirectoryEntry = 46;          // the least a directory entry takes

// minizip's file functions. It reads the directory in two- and four-byte pieces and seeks before and after each entry: at
// startup, for tens of thousands of entries, twice. Those come from the window; an entry's data goes past it. A seek can't
// leave the archive (B0051).
voidpf OpenArchive(voidpf opaque, const void *path, int)
{
	GameZip *const z = static_cast<GameZip *>(opaque);
	z->file = fopen(static_cast<const char *>(path), "rb");
	if (!z->file)
		return nullptr;
	const long long size = _fseeki64(z->file, 0, SEEK_END) == 0 ? _ftelli64(z->file) : -1;
	z->fileSize = size < 0 ? 0 : size;
	return z;
}

unsigned int ReadFile(GameZip *z, unsigned long long from, void *to, unsigned int size)
{
	return _fseeki64(z->file, from, SEEK_SET) == 0 ? static_cast<unsigned int>(fread(to, 1, size, z->file)) : 0;
}

uLong ReadArchive(voidpf, voidpf stream, void *to, uLong size)
{
	GameZip *const z = static_cast<GameZip *>(stream);
	uLong done = 0;
	if (size >= sizeof(z->window))
		done = ReadFile(z, z->at, to, size);
	else
	{
		if (z->at < z->windowStart || z->at + size > z->windowStart + z->windowSize)
		{
			z->windowSize = ReadFile(z, z->at, z->window, sizeof(z->window));
			z->windowStart = z->at;
		}
		const unsigned long long left = z->windowStart + z->windowSize - z->at;
		done = size < left ? size : static_cast<uLong>(left);
		memcpy(to, z->window + (z->at - z->windowStart), done);
	}
	z->at += done;
	return done;
}

ZPOS64_T TellArchive(voidpf, voidpf stream)
{
	return static_cast<GameZip *>(stream)->at;
}

long SeekArchive(voidpf, voidpf stream, ZPOS64_T offset, int origin)
{
	GameZip *const z = static_cast<GameZip *>(stream);
	const unsigned long long base = origin == ZLIB_FILEFUNC_SEEK_CUR ? z->at : origin == ZLIB_FILEFUNC_SEEK_END ? z->fileSize : 0;
	const unsigned long long to = base + offset;  // offset may stand for a negative one: too far back comes out huge
	if (to > z->fileSize)
		return -1;
	z->at = to;
	return 0;
}

int CloseArchive(voidpf, voidpf stream)
{
	return fclose(static_cast<GameZip *>(stream)->file);
}

int ArchiveError(voidpf, voidpf)
{
	return 0;  // minizip asks only after a read came up short, and fails either way
}

// Whether an entry can be what it says (B0051): stored or deflated, all of it inside the archive, and no larger than its bytes
// can become. The game takes memory for an entry by the size it says.
bool Plausible(const GameZip *z, const unz_file_info64 &info)
{
	if (info.compressed_size > z->fileSize || info.uncompressed_size > kLargestEntry)
		return false;
	if (info.compression_method == 0)
		return info.uncompressed_size <= info.compressed_size;
	return info.compression_method == Z_DEFLATED && info.uncompressed_size <= info.compressed_size * 1032;
}

// A string the archive may have made too long for its buffer (B0050): cut off, but always ended
void End(char *text, unsigned long length, unsigned long size)
{
	if (text && size && length >= size)
		text[size - 1] = 0;
}

int Read(GameZip *z, void *buffer, unsigned int length)
{
	if (buffer)
		return unzReadCurrentFile(z->zip, buffer, length);
	// FS_Seek reads ahead into nothing. zlib 1.4 wants somewhere to put it
	unsigned char skipped[4096];
	unsigned int done = 0;
	while (done < length)
	{
		const unsigned int left = length - done;
		const int n = unzReadCurrentFile(z->zip, skipped, left < sizeof(skipped) ? left : sizeof(skipped));
		if (n < 0)
			return n;
		if (n == 0)
			break;
		done += n;
	}
	return static_cast<int>(done);
}

}  // namespace

extern "C" {

int lib_zlib_unzClose(unzFile file);
int lib_zlib_unzCloseCurrentFile(unzFile file);

// Store 14035EEC0
unzFile lib_zlib_unzOpen(const char *path)
{
	GameZip *const z = static_cast<GameZip *>(calloc(1, sizeof(GameZip)));
	if (!z)
		return nullptr;
	zlib_filefunc64_def files = {OpenArchive, ReadArchive, nullptr, TellArchive, SeekArchive, CloseArchive, ArchiveError, z};
	z->zip = unzOpen2_64(path, &files);
	if (!z->zip)
	{
		free(z);
		return nullptr;
	}
	// More entries than the archive has room for would only make the game take memory for them (B0051)
	unz_global_info64 global;
	unz64_file_pos first;
	unzGetGlobalInfo64(z->zip, &global);
	if (z->fileSize > kLargestArchive || global.number_entry > z->fileSize / kDirectoryEntry ||
	    (unzGetFilePos64(z->zip, &first) == UNZ_OK && first.pos_in_zip_directory > z->fileSize))
	{
		lib_zlib_unzClose(z);
		return nullptr;
	}
	return z;
}

// Store 14035F3B0. A second handle for an archive one of whose files is open. The original copied the first handle, which
// another thread may be moving at that moment; the caller moves the new one to its entry itself, so it is opened afresh.
unzFile lib_zlib_unzReOpen(const char *path, unzFile)
{
	return lib_zlib_unzOpen(path);
}

// Store 14035EC60
int lib_zlib_unzClose(unzFile file)
{
	GameZip *const z = static_cast<GameZip *>(file);
	if (!z)
		return UNZ_PARAMERROR;
	unzClose(z->zip);
	free(z);
	return UNZ_OK;
}

// Store 14035EDB0
int lib_zlib_unzGetGlobalInfo(unzFile file, unz_global_info *info)
{
	return file ? unzGetGlobalInfo(static_cast<GameZip *>(file)->zip, info) : UNZ_PARAMERROR;
}

// Store 14035ED40
int lib_zlib_unzGetCurrentFileInfo(unzFile file, unz_file_info *info, char *name, unsigned long nameSize, void *extra,
                                   unsigned long extraSize, char *comment, unsigned long commentSize)
{
	unz_file_info current;
	if (!file)
		return UNZ_PARAMERROR;
	const int error = unzGetCurrentFileInfo(static_cast<GameZip *>(file)->zip, &current, name, nameSize, extra, extraSize, comment,
	                                        commentSize);
	if (error != UNZ_OK)
		return error;
	End(name, current.size_filename, nameSize);
	End(comment, current.size_file_comment, commentSize);
	if (info)
		*info = current;
	return UNZ_OK;
}

// Store 14035EDD0
int lib_zlib_unzGoToFirstFile(unzFile file)
{
	return file ? unzGoToFirstFile(static_cast<GameZip *>(file)->zip) : UNZ_PARAMERROR;
}

// Store 14035EE30
int lib_zlib_unzGoToNextFile(unzFile file)
{
	return file ? unzGoToNextFile(static_cast<GameZip *>(file)->zip) : UNZ_PARAMERROR;
}

// Store 14035ED90: where the current entry is in the archive's directory, which the game keeps for each file it lists
int lib_zlib_unzGetCurrentFileInfoPosition(unzFile file, unsigned long *position)
{
	if (!file)
		return UNZ_PARAMERROR;
	unz64_file_pos at;
	const bool known = unzGetFilePos64(static_cast<GameZip *>(file)->zip, &at) == UNZ_OK;
	*position = known ? static_cast<unsigned long>(at.pos_in_zip_directory) : 0;
	return UNZ_OK;
}

// Store 14035F650. As the original, it reports nothing: opening the entry does.
int lib_zlib_unzSetCurrentFileInfoPosition(unzFile file, unsigned long position)
{
	if (!file)
		return UNZ_PARAMERROR;
	unzSetOffset64(static_cast<GameZip *>(file)->zip, position);
	return UNZ_OK;
}

// Store 14035F230. check: whether unzCloseCurrentFile looks at the CRC (for textures of some kinds)
int lib_zlib_unzOpenCurrentFile(unzFile file, int check)
{
	GameZip *const z = static_cast<GameZip *>(file);
	if (!z)
		return UNZ_PARAMERROR;
	if (z->open)
		lib_zlib_unzCloseCurrentFile(z);
	unz_file_info64 info;
	int error = unzGetCurrentFileInfo64(z->zip, &info, nullptr, 0, nullptr, 0, nullptr, 0);
	if (error == UNZ_OK)
		error = Plausible(z, info) ? unzOpenCurrentFile(z->zip) : UNZ_BADZIPFILE;
	z->open = error == UNZ_OK;
	z->check = check != 0;
	// The caller doesn't look at the result, only at the size: an entry that can't be read is empty (B0051)
	z->size = z->open ? static_cast<unsigned int>(info.uncompressed_size) : 0;
	return error;
}

// Store 14035F420
int lib_zlib_unzReadCurrentFile(unzFile file, void *buffer, unsigned int length)
{
	GameZip *const z = static_cast<GameZip *>(file);
	if (!z || !z->open)
		return UNZ_PARAMERROR;
	const unsigned int from = static_cast<unsigned int>(unztell64(z->zip));
	const int result = Read(z, buffer, length);
	// Not every caller looks at the result: what a damaged entry doesn't have is zeros, not what the memory held (B0052)
	const unsigned int left = z->size > from ? z->size - from : 0, wanted = length < left ? length : left;
	const unsigned int done = static_cast<unsigned int>(unztell64(z->zip)) - from;
	if (buffer && done < wanted)
		memset(static_cast<unsigned char *>(buffer) + done, 0, wanted - done);
	return result;
}

// Store 14035FC90
int lib_zlib_unztell(unzFile file)
{
	const GameZip *const z = static_cast<GameZip *>(file);
	return z && z->open ? static_cast<int>(unztell64(z->zip)) : UNZ_PARAMERROR;
}

// Store 14035ECA0
int lib_zlib_unzCloseCurrentFile(unzFile file)
{
	GameZip *const z = static_cast<GameZip *>(file);
	if (!z || !z->open)
		return UNZ_PARAMERROR;
	z->open = false;
	const int error = unzCloseCurrentFile(z->zip);
	return z->check ? error : UNZ_OK;
}

}  // extern "C"

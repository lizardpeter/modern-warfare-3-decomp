// The game's hashes and the signature check of its fast files, enhanced (P0046; B0042, B0053): libtomcrypt 1.18.2 and libtommath
// 1.3.0 instead of the exe's 1.17 and 0.41. The key exchange between players (P0042) is in enhanced/DW/ecc.cpp.
//
// What uses them, all through the functions below:
// - fast files (DBX_AuthLoad_ProcessChunk 1400F47A0 and what it calls): SHA-256 over every piece, and an RSA-2048 signature (PSS,
//   SHA-256, 8 bytes of salt) over the header. The game's code still says which key, padding, salt length and hash, and decides
//   on the answer; the key stays in the exe.
// - DemonWare: bdHashTiger192 and bdHashMD5.
// - the online memory hash: SHA-1, a piece per frame, through the pointers in the table of hashes.
//
// Two tables. The game reads its own table of hashes (hash_descriptor, 14A709150) directly in MemoryHashInfo's three functions,
// so it stays, and stays the answer to "is this hash registered"; but what register_hash puts in it is the current library's
// entry, so a hash used through it starts, goes on and ends in the current code. The exe's SHA-1, Tiger and MD5 are reached in no
// other way; SHA-256 is also called directly, and its three functions are replaced. The library's own tables
// (external/config/libtom/tables.c) are filled in when it is compiled and never written.
//
// Threads: zones are loaded on one thread while DemonWare registers its hashes on others. The original's register_hash looked for a
// free place and filled it with no lock, so two hashes could get the same place, or be found half written (B0053). Here each hash has a
// place of its own, its ID's, which is also its place in the library's table; its name, which says that it is there, is written
// last. Registering one twice writes the same or nothing, so no lock is needed.
#include <stddef.h>
#include <string.h>

extern "C" {

// libtomcrypt 1.18.2 (external/libtomcrypt-1.18.2). A state is at most the 0x70 bytes the game keeps for one (tables.c checks)
int sha256_init(void *state);
int sha256_process(void *state, const unsigned char *in, unsigned long size);
int sha256_done(void *state, unsigned char *out);
int hash_memory(int hash, const unsigned char *in, unsigned long size, unsigned char *out, unsigned long *outSize);
const char *error_to_string(int error);
int rsa_import(const unsigned char *in, unsigned long size, void *key);
int rsa_verify_hash_ex(const unsigned char *signature, unsigned long signatureSize, const unsigned char *hash, unsigned long hashSize,
                       int padding, int hashIndex, unsigned long saltSize, int *valid, void *key);
void rsa_free(void *key);

struct HashDescriptor
{
	const char *name;
	unsigned char id;  // in both versions: sha256 0, tiger 1, sha1 2, md5 3
	unsigned long hashSize, blockSize, oid[16], oidSize;
	int (*init)(void *state);
	int (*process)(void *state, const unsigned char *in, unsigned long size);
	int (*done)(void *state, unsigned char *out);
	int (*test)();
	int (*hmacBlock)();
};
static_assert(sizeof(HashDescriptor) == 0x80 && offsetof(HashDescriptor, hashSize) == 0xC && offsetof(HashDescriptor, init) == 0x58,
              "hash_descriptor");

extern HashDescriptor lib_libtomcrypt_hash_descriptor[32];  // Store 14A709150, the game's
extern HashDescriptor hash_descriptor[32];                  // the library's (tables.c)
}

namespace {

const int kHashes = 4;
const int kInvalidHash = 11;     // CRYPT_INVALID_HASH
const int kInvalidPadding = 24;  // CRYPT_PK_INVALID_PADDING
const int kPss = 3;              // LTC_PKCS_1_PSS

const char *RegisteredName(int hash)
{
	return __atomic_load_n(&lib_libtomcrypt_hash_descriptor[hash].name, __ATOMIC_ACQUIRE);
}

bool IsRegistered(int hash)
{
	return hash >= 0 && hash < kHashes && RegisteredName(hash);
}

}

extern "C" {

// Store 14042B6D0. The place, or -1. The game registers these four hashes and no other.
int lib_libtomcrypt_register_hash(const HashDescriptor *hash)
{
	const int place = hash->id;
	if (place >= kHashes || strcmp(hash->name, hash_descriptor[place].name) != 0)
		return -1;
	if (!RegisteredName(place))
	{
		HashDescriptor *const to = &lib_libtomcrypt_hash_descriptor[place];
		const size_t rest = offsetof(HashDescriptor, id);
		memcpy(reinterpret_cast<char *>(to) + rest, reinterpret_cast<const char *>(&hash_descriptor[place]) + rest, sizeof(*to) - rest);
		__atomic_store_n(&to->name, hash_descriptor[place].name, __ATOMIC_RELEASE);
	}
	return place;
}

// Store 14042B680
int lib_libtomcrypt_find_hash(const char *name)
{
	for (int i = 0; i < kHashes; ++i)
	{
		const char *const registered = RegisteredName(i);
		if (registered && strcmp(registered, name) == 0)
			return i;
	}
	return -1;
}

// Store 14042C9A0
int lib_libtomcrypt_hash_memory(int hash, const unsigned char *in, unsigned long size, unsigned char *out, unsigned long *outSize)
{
	return IsRegistered(hash) ? hash_memory(hash, in, size, out, outSize) : kInvalidHash;
}

// Store 14042CBA0
const char *lib_libtomcrypt_error_to_string(int error)
{
	return error_to_string(error);
}

// Store 14042BB00
int lib_libtomcrypt_rsa_import(const unsigned char *in, unsigned long size, void *key)
{
	return rsa_import(in, size, key);
}

// Store 14042B800. PSS is the one padding the game asks for. 1.18.2 has a looser one that 1.17 doesn't (a bare hash, 4), so nothing
// but PSS is let through.
int lib_libtomcrypt_rsa_verify_hash_ex(const unsigned char *signature, unsigned long signatureSize, const unsigned char *hash,
                                       unsigned long hashSize, int padding, int hashIndex, unsigned long saltSize, int *valid, void *key)
{
	*valid = 0;
	if (padding != kPss)
		return kInvalidPadding;
	if (!IsRegistered(hashIndex))
		return kInvalidHash;
	return rsa_verify_hash_ex(signature, signatureSize, hash, hashSize, padding, hashIndex, saltSize, valid, key);
}

// Store 14042B7B0
void lib_libtomcrypt_rsa_free(void *key)
{
	rsa_free(key);
}

// Store 140429670
int lib_libtomcrypt_sha256_init(void *state)
{
	return sha256_init(state);
}

// Store 1404296B0
int lib_libtomcrypt_sha256_process(void *state, const unsigned char *in, unsigned long size)
{
	return sha256_process(state, in, size);
}

// Store 140429790
int lib_libtomcrypt_sha256_done(void *state, unsigned char *out)
{
	return sha256_done(state, out);
}

}

// The key exchange between players, enhanced (P0042): libtomcrypt 1.18.2 and libtommath 1.3.0 instead of the exe's 1.17 and
// 0.41.
//
// Two players' games open a session by sending each other a public key (DemonWare's bdECCKey, on the P-224 curve) and agree on
// a secret nobody else can work out. So the game reads a key any player can have made up. bdECCKey reaches libtomcrypt only
// through these five functions and never looks inside a key, so the five are replaced together: a key one of them makes is only
// ever seen by the others.
//
// bdECCKey::init is replaced as well (P0046). The original set up a generator of random numbers (Yarrow, on AES and SHA-256) for
// each key, which ecc_make_key no longer reads: the last use of the old library's ciphers and generators.
//
// The keys and secrets are the same as the original's in form and value: a player with this meets one without. As in
// black-ops-2-decomp (its P0140).
#include <stddef.h>

struct GameEccKey  // the exe's ecc_key; the current one has a pointer more, so ecc_current.c puts one in the other's form
{
	int type;
	int index;
	void *x, *y, *z;
	void *k;
};
static_assert(sizeof(GameEccKey) == 0x28 && offsetof(GameEccKey, x) == 0x8 && offsetof(GameEccKey, k) == 0x20, "ecc_key");

extern "C" {

// external/config/libtom/ecc_current.c, on the current libraries
int current_ecc_make_key(int size, GameEccKey *key);
int current_ecc_export(unsigned char *out, unsigned long *size, int type, const GameEccKey *key);
int current_ecc_import(const unsigned char *in, unsigned long size, GameEccKey *key);
void current_ecc_free(const GameEccKey *key);
int current_ecc_shared_secret(const GameEccKey *own, const GameEccKey *theirs, unsigned char *out, unsigned long *size);

const char *lib_libtomcrypt_error_to_string(int error);  // enhanced/libtomcrypt/tomcrypt_current.cpp

// Store 14044AF40. The original drew the key from a generator of its own (Yarrow); here the system's is used directly.
int lib_libtomcrypt_ecc_make_key(void *, int, int size, GameEccKey *key)
{
	return current_ecc_make_key(size, key);
}

// Store 14044B260
int lib_libtomcrypt_ecc_export(unsigned char *out, unsigned long *size, int type, GameEccKey *key)
{
	return current_ecc_export(out, size, type, key);
}

// Store 14044B410. ecc_import (14044B400), which bdECCKey calls, is a jump here without a curve, and stays the exe's.
int lib_libtomcrypt_ecc_import_ex(const unsigned char *in, unsigned long size, GameEccKey *key, const void *)
{
	return current_ecc_import(in, size, key);
}

// Store 14044B230
void lib_libtomcrypt_ecc_free(GameEccKey *key)
{
	current_ecc_free(key);
}

// Store 14044B8E0
int lib_libtomcrypt_ecc_shared_secret(GameEccKey *own, GameEccKey *theirs, unsigned char *out, unsigned long *size)
{
	return current_ecc_shared_secret(own, theirs, out, size);
}

}

enum bdLogMessageType
{
	BD_LOG_WARNING = 1,
	BD_LOG_ERROR = 2,
};
void bdLogMessage(bdLogMessageType type, const char *const level, const char *const channel, const char *const file,
                  const char *const function, unsigned int line, const char *const format, ...);

struct bdECCKey
{
	int m_status;  // 0 none yet, 1 made
	GameEccKey m_key;

	bool init();
};
static_assert(offsetof(bdECCKey, m_key) == 8, "bdECCKey");

// Store 140448C80. The messages are the original's.
bool bdECCKey::init()
{
	const char *const file = "C:\\trees\\iw5\\code_source\\DemonWare\\bdCore\\bdCrypto\\bdECCKey.cpp";
	if (m_status != 0)
	{
		bdLogMessage(BD_LOG_WARNING, "warn/", "bdECCKey", file, "bdECCKey::init", 0x52, "Cannot reinitialize key");
		return false;
	}
	const int error = lib_libtomcrypt_ecc_make_key(nullptr, 0, 28, &m_key);
	if (error)
	{
		bdLogMessage(BD_LOG_ERROR, "err/", "bdECCKey", file, "bdECCKey::init", 0x48, "Unable to create private key: [%s]",
		             lib_libtomcrypt_error_to_string(error));
		return false;
	}
	m_status = 1;
	return true;
}

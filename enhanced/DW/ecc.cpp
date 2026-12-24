// The key exchange between players, enhanced (P0042): libtomcrypt 1.18.2 and libtommath 1.3.0 instead of the exe's 1.17 and
// 0.41.
//
// Two players' games open a session by sending each other a public key (DemonWare's bdECCKey, on the P-224 curve) and agree on
// a secret nobody else can work out. So the game reads a key any player can have made up. bdECCKey reaches libtomcrypt only
// through these five functions and never looks inside a key, so the five are replaced together: a key one of them makes is only
// ever seen by the others.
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

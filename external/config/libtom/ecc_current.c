/* What enhanced/DW/ecc.cpp calls: libtomcrypt's key functions, set up to run on libtommath and the system's
   random numbers. */
#include <tomcrypt.h>

int s_mp_rand_platform(void *out, size_t size);  /* random.c: 0 when it worked */

/* The game's key, as its older library has it: no pointer to the curve's numbers, which `index` tells. bdECCKey has room
   for this and no more. Every call works on the library's own ecc_key, made from it. */
typedef struct GameEccKey
{
	int type, index;
	void *x, *y, *z, *k;
} GameEccKey;
_Static_assert(sizeof(GameEccKey) == 0x28, "bdECCKey holds one");

static void Take(const GameEccKey *from, ecc_key *key)
{
	int curves = 0;
	while (ltc_ecc_sets[curves].size)
		++curves;
	key->type = from->type;
	key->idx = from->index;
	key->dp = from->index >= 0 && from->index < curves ? &ltc_ecc_sets[from->index] : &ltc_ecc_sets[curves];
	key->pubkey.x = from->x;
	key->pubkey.y = from->y;
	key->pubkey.z = from->z;
	key->k = from->k;
}

static void Give(const ecc_key *key, GameEccKey *to)
{
	to->type = key->type;
	to->index = (int)(key->dp - ltc_ecc_sets);  /* a key it makes has -1 here */
	to->x = key->pubkey.x;
	to->y = key->pubkey.y;
	to->z = key->pubkey.z;
	to->k = key->k;
}

static unsigned long SystemRandom(unsigned char *out, unsigned long size, prng_state *state)
{
	return s_mp_rand_platform(out, size) == 0 ? size : 0;
}

/* Each call sets up what it needs, always to the same values: the sessions are opened from more than one thread. */
static void SetUp(void)
{
	ltc_mp = ltm_desc;
	prng_descriptor[0].name = "system";
	prng_descriptor[0].read = SystemRandom;
}

int current_ecc_make_key(int size, GameEccKey *to)
{
	ecc_key key;
	int error;
	SetUp();
	if ((error = ecc_make_key(0, 0, size, &key)) == CRYPT_OK)
		Give(&key, to);
	return error;
}

int current_ecc_export(unsigned char *out, unsigned long *size, int type, const GameEccKey *from)
{
	ecc_key key;
	SetUp();
	Take(from, &key);
	return ecc_export(out, size, type, &key);
}

/* A peer's key. libtomcrypt checks that it is a point of the curve, its numbers taken modulo the prime; here they must
   also be in range, as the standard asks (SP 800-56A 5.6.2.3.3), and it must be written the one way ecc_export writes a
   public key, with nothing but the zeros the game sends after it. The original took private keys too, and both versions
   read a byte they never set when the key's kind is left empty. */
static int IsStrictPublicKey(const unsigned char *in, unsigned long size, ecc_key *key)
{
	unsigned char again[128];
	unsigned long length = sizeof(again), i;
	void *prime;
	int right = 0;
	if (key->type != PK_PUBLIC || ecc_export(again, &length, PK_PUBLIC, key) != CRYPT_OK || length > size)
		return 0;
	for (i = 0; i < size; ++i)
		if (in[i] != (i < length ? again[i] : 0))
			return 0;
	if (mp_init(&prime) != CRYPT_OK)
		return 0;
	if (mp_read_radix(prime, key->dp->prime, 16) == CRYPT_OK)
		right = mp_cmp_d(key->pubkey.x, 0) != LTC_MP_LT && mp_cmp_d(key->pubkey.y, 0) != LTC_MP_LT &&
		        mp_cmp(key->pubkey.x, prime) == LTC_MP_LT && mp_cmp(key->pubkey.y, prime) == LTC_MP_LT;
	mp_clear(prime);
	return right;
}

int current_ecc_import(const unsigned char *in, unsigned long size, GameEccKey *to)
{
	ecc_key key;
	int error;
	SetUp();
	if ((error = ecc_import(in, size, &key)) != CRYPT_OK)
		return error;
	if (!IsStrictPublicKey(in, size, &key)) {
		ecc_free(&key);
		return CRYPT_INVALID_PACKET;
	}
	Give(&key, to);
	return CRYPT_OK;
}

void current_ecc_free(const GameEccKey *from)
{
	ecc_key key;
	SetUp();
	Take(from, &key);
	ecc_free(&key);
}

int current_ecc_shared_secret(const GameEccKey *own, const GameEccKey *theirs, unsigned char *out, unsigned long *size)
{
	ecc_key ours, peers;
	SetUp();
	Take(own, &ours);
	Take(theirs, &peers);
	return ecc_shared_secret(&ours, &peers, out, size);
}

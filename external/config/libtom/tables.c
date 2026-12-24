/* libtomcrypt's tables, filled in when it is compiled, in place of its crypt_*_descriptor.c, whose tables are empty until a program
   registers something. Nothing writes to these: the game loads zones, opens sessions and checks files on different threads, and
   none of them can see a table half set up. */
#define DESC_DEF_ONLY  /* as ltm_desc.c: without the mp_ names, which are libtommath's own */
#include <tomcrypt.h>

/* Making RSA keys is a slot in the numbers' table, and would bring in all it needs; the game only checks signatures. */
#define rsa_make_key (*(int (*)(prng_state *, int, int, long, rsa_key *))0)
#include "../../libtomcrypt-1.18.2/src/math/ltm_desc.c"
#undef rsa_make_key

/* The numbers are libtommath's: ltc_mp is ltm_desc itself, not a copy. */
extern ltc_math_descriptor ltc_mp __attribute__((alias("ltm_desc")));

int s_mp_rand_platform(void *out, size_t size);  /* random.c: 0 when it worked */

static unsigned long SystemRandom(unsigned char *out, unsigned long size, prng_state *state)
{
	return s_mp_rand_platform(out, size) == 0 ? size : 0;
}

struct ltc_prng_descriptor prng_descriptor[TAB_SIZE] = {{.name = "system", .read = &SystemRandom}};

/* The four hashes the game has, each at its ID, which is also its place in the game's own table
   (enhanced/libtomcrypt/tomcrypt_current.cpp). The names, sizes and object identifiers are those of upstream's *_desc. */
struct ltc_hash_descriptor hash_descriptor[TAB_SIZE] = {
	{"sha256", 0, 32, 64, {2, 16, 840, 1, 101, 3, 4, 2, 1}, 9, &sha256_init, &sha256_process, &sha256_done, &sha256_test, NULL},
	{"tiger", 1, 24, 64, {1, 3, 6, 1, 4, 1, 11591, 12, 2}, 9, &tiger_init, &tiger_process, &tiger_done, &tiger_test, NULL},
	{"sha1", 2, 20, 64, {1, 3, 14, 3, 2, 26}, 6, &sha1_init, &sha1_process, &sha1_done, &sha1_test, NULL},
	{"md5", 3, 16, 64, {1, 2, 840, 113549, 2, 5}, 6, &md5_init, &md5_process, &md5_done, &md5_test, NULL},
};

/* What the game's own code holds in its memory: a state it hashes with, and a key on DBX_AuthLoad_ValidateSignature's stack */
_Static_assert(sizeof(hash_state) <= 0x70, "the game keeps 0x70 bytes for one");
_Static_assert(sizeof(rsa_key) == 0x48, "rsa_key as in 1.17");
_Static_assert(sizeof(struct ltc_hash_descriptor) == 0x80, "hash descriptors as in 1.17");

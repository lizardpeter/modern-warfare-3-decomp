/* Upstream's SHA-256 without LTC_CLEAN_STACK, which wipes the stack after each 64 bytes and costs a quarter of the speed. The
   exe's copy doesn't wipe it either, and what it hashes are the game's files. */
#undef LTC_CLEAN_STACK
#include "../../libtomcrypt-1.18.2/src/hashes/sha2/sha256.c"

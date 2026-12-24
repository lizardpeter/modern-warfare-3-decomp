/* libtomcrypt 1.18.2 and libtommath 1.3.0 for the enhanced build (included ahead of every file of theirs): what the game
   uses, and no more. This repo's own. */
#pragma once
#include <malloc.h>

#define LTC_NOTHING    /* only what is named here */
/* key exchange on the P-224 curve, for DemonWare's sessions between players */
#define LTC_MECC
#define LTC_NO_CURVES
#define LTC_ECC224
#define LTC_DER
/* the signature check of fast files: public keys only, so none of what protects a private key's use */
#define LTC_MRSA
#define LTC_PKCS_1
#define LTC_NO_RSA_BLINDING
#define LTC_NO_RSA_CRT_HARDENING
/* fast files (SHA-256), DemonWare (Tiger, MD5), the online memory hash (SHA-1) */
#define LTC_SHA256
#define LTC_TIGER
#define LTC_SHA1
#define LTC_MD5
#define LTC_HASH_HELPERS
#define LTM_DESC
#define LTC_NO_FILE
#define LTC_NO_TEST
#define LTC_CLEAN_STACK
#define ARGTYPE 4      /* a null argument is an error returned, not an abort */
#define LTC_NO_ASM

/* the exe's names belong to enhanced/DW/ecc.cpp */
#define ecc_make_key ltc1182_make_key
#define ecc_export ltc1182_export
#define ecc_import ltc1182_import
#define ecc_free ltc1182_free
#define ecc_shared_secret ltc1182_shared_secret

/* libtomcrypt 1.18.2 and libtommath 1.3.0 for the enhanced build (included ahead of every file of theirs): key exchange
   on the P-224 curve, which is all DemonWare's sessions between players use. This repo's own. */
#pragma once
#include <malloc.h>

#define LTC_NOTHING    /* only what is named here */
#define LTC_MECC
#define LTC_NO_CURVES
#define LTC_ECC224
#define LTC_DER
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

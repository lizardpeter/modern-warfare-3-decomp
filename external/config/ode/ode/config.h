/* ODE's per-machine configuration, which its configurator.c would generate: the Store exes' build is x64 Windows, single
 * precision. This repo's own file, not upstream's. */
#ifndef _ODE_CONFIG_H_
#define _ODE_CONFIG_H_

#include <float.h>
#include <malloc.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* what tools/recon/include's CRT headers don't declare; only the error, printing and hash space functions use it */
extern FILE *ode_no_stream;
#define stdout ode_no_stream
#define stderr ode_no_stream
int printf (const char *format, ...);
int fprintf (FILE *stream, const char *format, ...);
int vfprintf (FILE *stream, const char *format, va_list ap);
int fflush (FILE *stream);
void exit (int code);
void abort (void);
double frexp (double x, int *exponent);
double ldexp (double x, int exponent);
float copysignf (float magnitude, float sign);

#define dSINGLE 1
#define dInfinity ((float)FLT_MAX)

typedef int int32;
typedef unsigned int uint32;
typedef short int16;
typedef unsigned short uint16;
typedef char int8;
typedef unsigned char uint8;
typedef unsigned long long intP; /* an integer as wide as a pointer */

#ifdef __cplusplus
}
#endif
#endif

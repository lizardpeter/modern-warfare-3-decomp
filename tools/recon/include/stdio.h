// VC100 (VS2010) <stdio.h>, as far as the reconstruction needs it.
//
// Build environment, not game source. The functions resolve to the original binary's CRT through the hybrid link.
// On x64 the UCRT defines _vsnprintf inline (over __stdio_common_vsprintf); the Store build's copy is identified
// like any other function.
#pragma once

#include <stdarg.h>

typedef __SIZE_TYPE__ size_t;

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _iobuf FILE;

#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

int sscanf(const char *string, const char *format, ...);
int _vsnprintf(char *buffer, size_t count, const char *format, va_list argptr);
FILE *fopen(const char *filename, const char *mode);
size_t fwrite(const void *buffer, size_t size, size_t count, FILE *stream);
size_t fread(void *buffer, size_t size, size_t count, FILE *stream);
int fclose(FILE *stream);
int fseek(FILE *stream, long offset, int origin);
long ftell(FILE *stream);
int _fseeki64(FILE *stream, long long offset, int origin);
long long _ftelli64(FILE *stream);
int ferror(FILE *stream);
// The Store exe's own copy (14006B640: __stdio_common_vsprintf with no size limit), identified in records/names.tsv.
int sprintf(char *buffer, const char *format, ...);

#ifdef __cplusplus
}
#endif

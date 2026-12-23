// VC100 (VS2010) <stdlib.h>, as far as the reconstruction needs it.
//
// Build environment, not game source. The functions resolve to the original binary's CRT through the hybrid link.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

int atoi(const char *str);
double atof(const char *str);
__int64 _atoi64(const char *str);
void qsort(void *base, __SIZE_TYPE__ count, __SIZE_TYPE__ size, int (*compare)(const void *, const void *));
int rand(void);
void *malloc(unsigned long long size);
void *calloc(unsigned long long count, unsigned long long size);
void *realloc(void *block, unsigned long long size);
void free(void *block);

#ifdef __cplusplus
}
#endif

/* Clang 19's intrin.h includes intrin0.h itself. Use the resource header where
 * available to avoid including this shim recursively and losing _BitScanReverse. */
#if defined(__clang__) && __has_include_next(<intrin0.h>)
#include_next <intrin0.h>
#else
#include <intrin.h>
#endif

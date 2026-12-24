/* Opus 1.6.1 for the enhanced build: float, x86-64 with the SSE2 every such CPU has, no run-time CPU checks, no neural
   (dnn/) parts. This repo's own, in place of what upstream's build systems generate. */
#define OPUS_BUILD 1
#define PACKAGE_VERSION "1.6.1"
#define USE_ALLOCA 1
#define HAVE_LRINTF 1
#define HAVE_LRINT 1
#define OPUS_X86_PRESUME_SSE 1
#define OPUS_X86_PRESUME_SSE2 1

/* what the reconstruction's own <stdlib.h> and <math.h> (tools/recon/include) leave out */
#include <stdlib.h>
#include <math.h>
#define abs __builtin_abs
#define fabs __builtin_fabs  /* the exe doesn't import it */
#undef M_PI
#define M_PI 3.14159265358979323846  /* the reconstruction's is the game's, a float */
#define log10(x) (log(x) * 0.43429448190325182765)  /* nor this */

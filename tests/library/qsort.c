/* qsort for the emulator: it has to call the comparison back, so it is code, not a Python model. An insertion sort:
   equal elements keep their order, on both sides alike. */
typedef unsigned long long size;

void sort(char *base, size count, size width, int (*compare)(const void *, const void *))
{
    for (size i = 1; i < count; i++)
        for (size j = i; j > 0 && compare(base + (j - 1) * width, base + j * width) > 0; j--)
            for (size k = 0; k < width; k++) {
                char t = base[(j - 1) * width + k];
                base[(j - 1) * width + k] = base[j * width + k];
                base[j * width + k] = t;
            }
}

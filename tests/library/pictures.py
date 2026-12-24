"""JPEG files for the tests, written by libjpeg 6b (external/libjpeg-6b) compiled for this machine."""
import functools
import subprocess
import tempfile
from pathlib import Path

import numpy as np

EXTERNAL = Path(__file__).resolve().parents[2] / "external"
ENCODER = r"""
#include <stdio.h>
#include <stdlib.h>
#include "jpeglib.h"
/* encoder <w> <h> <planes> <across> <down> <quality> <progressive> <restart> <optimize>: the planes' samples from stdin */
int main(int argc, char **argv) {
    int a[10]; for (int i = 1; i < 10; i++) a[i] = atoi(argv[i]);
    struct jpeg_compress_struct c; struct jpeg_error_mgr e; c.err = jpeg_std_error(&e);
    jpeg_create_compress(&c); jpeg_stdio_dest(&c, stdout);
    c.image_width = a[1]; c.image_height = a[2]; c.input_components = a[3];
    c.in_color_space = a[3] == 1 ? JCS_GRAYSCALE : a[3] == 3 ? JCS_YCbCr : JCS_CMYK;
    jpeg_set_defaults(&c); jpeg_set_quality(&c, a[6], 1);
    c.comp_info[0].h_samp_factor = a[4]; c.comp_info[0].v_samp_factor = a[5];
    c.restart_interval = a[8]; c.optimize_coding = a[9];
    if (a[7]) jpeg_simple_progression(&c);
    jpeg_start_compress(&c, 1);
    unsigned char *row = malloc(a[1] * a[3]);
    while (c.next_scanline < c.image_height) { fread(row, a[3], a[1], stdin); jpeg_write_scanlines(&c, &row, 1); }
    jpeg_finish_compress(&c); return 0;
}
"""
SIZES = [(64, 48), (35, 51), (50, 33), (31, 40), (45, 30), (16, 16), (1, 1), (17, 3), (9, 64), (130, 7)]
# every way of storing color that has a use, with and without restart markers, tables of the picture's own, gray and progressive
KINDS = [dict(across=a, down=d, restart=r, optimize=o) for a, d in ((2, 2), (2, 1), (1, 1), (1, 2), (4, 1), (4, 2))
         for r, o in ((0, 0), (3, 1))]
KINDS += [dict(planes=1, across=1, down=1), dict(progressive=1), dict(across=1, down=1, quality=100), dict(quality=5),
          dict(planes=4, across=1, down=1)]


@functools.lru_cache(None)
def encoder():
    out, source = Path(tempfile.mkdtemp()), EXTERNAL / "libjpeg-6b"
    (out / "main.c").write_text(ENCODER)
    units = [p for p in sorted(source.glob("j*.c")) if p.name != "jmemansi.c"]
    subprocess.run(["cc", "-std=gnu99", "-O2", "-w", f"-I{EXTERNAL / 'config' / 'libjpeg'}", f"-I{source}",
                    str(out / "main.c"), *map(str, units), "-o", str(out / "encoder")], check=True)
    return out / "encoder"


def samples(w, h, planes=3, kind="smooth", seed=1):
    """The planes' samples, h x w x planes (brightness and color for three)."""
    y, x = np.mgrid[0:h, 0:w]
    if kind == "noise":
        return np.random.default_rng(seed).integers(0, 256, (h, w, planes))
    return np.stack([128 + 90 * np.sin((x * (c + 1) + y * 2 + seed) / 23) for c in range(planes)], 2).astype(int)


def jpeg(samples, across=2, down=2, quality=90, progressive=0, restart=0, optimize=0, planes=3):
    h, w, n = samples.shape
    assert n == planes
    return subprocess.run([str(encoder()), *map(str, (w, h, n, across, down, quality, progressive, restart, optimize))],
                          input=samples.astype(np.uint8).tobytes(), stdout=subprocess.PIPE, check=True).stdout


def damaged(data, rnd):
    """Cut short, a few bytes changed anywhere, or a few in the headers."""
    data, how = bytearray(data), rnd.randrange(3)
    if how == 0:
        del data[rnd.randrange(2, len(data)):]
    else:
        for _ in range(rnd.randrange(1, 6)):
            data[rnd.randrange(2, len(data) if how == 1 else min(len(data), 620))] = rnd.randrange(256)
    return bytes(data)

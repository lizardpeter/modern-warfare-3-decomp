"""Hierarchies spanning multiple models, root attachments and duplicate bone remaps."""
import random
import struct

from harness import SCRATCH

STRING_POOL = SCRATCH + 0x8000
DUPLICATES = 5
MODELS = SCRATCH
CASES = []


def add(name, inputs, ret="void"):
    CASES.append(dict(name=name, ret=ret, inputs=list(inputs), builds=["iw5mp_ship"]))


def bits(indices):
    words = [0] * 6
    for i in indices:
        words[i >> 5] |= 0x80000000 >> (i & 31)
    return struct.pack("<6I", *words)


def strings(value):
    def setup(w):
        w.ptr(0x144BABA08, STRING_POOL)
        if 0 < value <= 65535:
            w.write(STRING_POOL + 4 + 12 * value, b"entry\0")
    return {"setup": setup, "args": [value]}


add("SL_ConvertToString", (strings(i) for i in (0, 1, 2, 17, 255, 256, 65535, 0x40000000, 0xffffffff)), "uint64")
add("SL_ConvertToStringSafe", (strings(i) for i in (0, 1, 2, 17, 255, 256, 65535)), "cstr")


def fixture(counts, parents, remap):
    obj = bytearray(0xB0)
    struct.pack_into("<H", obj, 8, DUPLICATES)
    struct.pack_into("<BB", obj, 0xD, len(counts), sum(counts))
    struct.pack_into("<Q", obj, 0xA8, MODELS)
    duplicate_map = bits(remap) + b"".join(bytes([bone + 1, parent + 1]) for bone, parent in remap.items()) + b"\0"

    def setup(w):
        w.ptr(0x144BABA08, STRING_POOL)
        w.write(STRING_POOL + 4 + DUPLICATES * 12, duplicate_map)
        w.write(MODELS + 8 * len(counts), bytes(parents))
        for i, count in enumerate(counts):
            model = MODELS + (i + 1) * 0x800
            roots = min(2, count)
            w.ptr(MODELS + 8 * i, model)
            w.u8(model + 8, count)
            w.u8(model + 9, roots)
            w.ptr(model + 0x28, model + 0x200)
            w.ptr(model + 0x30, model + 0x400)
            w.write(model + 0x200, struct.pack(f"<{count}H", *(1000 * i + 20 + j for j in range(count))))
            if count > roots:
                w.write(model + 0x400, bytes(2 if j % 3 else 1 for j in range(roots, count)))

    def sample(*args):
        return {"args": [obj, *args], "setup": setup}
    return sample


rng = random.Random(0x82616770)
single, complete, model_names = [], [], []
for counts, parents, remap in [
    ([1], [255], {}),
    ([4, 13], [255, 2], {}),
    ([8, 4, 7], [255, 7, 11], {9: 3, 14: 10, 15: 8}),
    ([31, 33, 37, 1], [255, 30, 63, 100], {32: 1, 64: 32, 67: 0, 97: 51}),
    ([64, 64, 64], [255, 255, 127], {75: 35, 191: 68}),
    ([192], [255], {}),
]:
    sample = fixture(counts, parents, remap)
    total = sum(counts)
    single.extend(sample(i, b"\xcc" * 24) for i in range(total + 1))
    model_names.extend(sample(i) for i in range(len(counts)))
    complete.extend(sample(bits(indices)) for indices in [[], range(192), (total - 1,), (0,), remap])
    complete.extend(sample(bits(rng.sample(range(total), rng.randrange(total + 1)))) for _ in range(15))

add("DObjGetHierarchyBits", single)
add("DObjCompleteHierarchyBits", complete)
add("DObjGetModelParentBoneName", model_names, "uint64")

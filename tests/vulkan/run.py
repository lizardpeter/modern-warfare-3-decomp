#!/usr/bin/env python3
"""Build and run the tests of the enhanced build's Vulkan layer (enhanced/gfx_vk) on this machine's Vulkan: the device
layer (test_device.cpp), the engine's side of it (engine/test_*.cpp), Direct3D 9's states, formats, samplers and vertices as Vulkan's (test_state.cpp) and the
Direct3D 9 shader converter (test_shaders.cpp, docs/shaders.md).

    python3 tests/vulkan/run.py [--no-validation] [--shaders FILE] [--only device|state|engine|unit|malformed|zone]

Needs clang++, glslangValidator (for the tests' own GLSL shaders: the game's are converted from its bytecode, never
compiled from GLSL), spirv-val and a Vulkan 1.3 driver; CI uses Mesa's software driver (lavapipe). The renderer sources
are the ones the game DLL is built from; only the operating-system file differs (tests/vulkan/platform_host.cpp).
Fails on a failed check, on any message from the Khronos validation layer, which must be installed unless
--no-validation is given, and on any converted shader spirv-val refuses.

The game's own shaders are tested when they have been extracted (tools/renderer/extract_shaders.py writes
build/shaders/shaders.bin, or --shaders names another file); without them that part is skipped, and says so.
"""
import argparse
import concurrent.futures
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
OUT = ROOT / "build" / "vulkan-tests"
SOURCES = ["vk_api.cpp", "vk_device.cpp", "vk_resources.cpp", "vk_pipeline.cpp", "gfx_device.cpp", "vk_query.cpp", "vk_present.cpp", "gfx_copy.cpp", "gfx_wide.cpp", "vk_latency.cpp",
           "sm3_spirv.cpp", "d3d9_state.cpp"]
TESTS = {"test_device": ["test_device.cpp"], "test_state": ["test_state.cpp", "sm3_asm.cpp"],
         "test_shaders": ["test_shaders.cpp", "sm3_asm.cpp", "sm3_interp.cpp"]}
ENGINE_TESTS = sorted((HERE / "engine").glob("test_*.cpp"))
VARIANTS = {"capture_size.geom": ("capture.geom", ["-DPOINT_SIZE"])}  # a shader compiled a second way


def compile_shader(name, source, *flags):
    subprocess.run(["glslangValidator", "-V", "--quiet", *flags, "--vn", name.replace(".", "_"), "-o", OUT / f"{name}.h",
                    HERE / "shaders" / source], check=True)


def build():
    # the late latch's compute shaders are committed compiled: from these sources
    subprocess.run([sys.executable, ROOT / "tools" / "renderer" / "compile_latch.py", "--check"], check=True)
    for shader in sorted((HERE / "shaders").iterdir()):
        compile_shader(shader.name, shader.name)
    for name, (source, flags) in VARIANTS.items():
        compile_shader(name, source, *flags)
    flags = ["-std=c++17", "-O1", "-g", "-Wall", "-Werror", "-fno-exceptions", f"-I{ROOT / 'include'}",
             f"-I{ROOT / 'enhanced' / 'gfx_vk'}", f"-I{OUT}"]
    common = []
    for source in [*(ROOT / "enhanced" / "gfx_vk" / s for s in SOURCES), HERE / "platform_host.cpp"]:
        common.append(OUT / f"{source.stem}.o")
        subprocess.run(["clang++", *flags, "-c", source, "-o", common[-1]], check=True)
    for exe, sources in TESTS.items():
        subprocess.run(["clang++", *flags, *common, *(HERE / s for s in sources), "-ldl", "-o", OUT / exe], check=True)
    # the engine's side (enhanced/gfx_vk/engine), each test with the files its first line names; the test defines the
    # exe's globals and functions they use
    engine_flags = ["-DIW5_REPLAY", "-fms-extensions", "-Wno-ignored-attributes", f"-I{HERE / 'engine'}",
                    f"-I{ROOT / 'enhanced' / 'gfx_vk' / 'engine'}", f"-I{ROOT / 'enhanced' / 'include'}"]
    for test in ENGINE_TESTS:
        first = test.read_text().split("\n", 1)[0]
        if not first.startswith("// sources:"):
            sys.exit(f"{test}: the first line must be `// sources: <files of enhanced/gfx_vk/engine>`")
        sources = [ROOT / "enhanced" / "gfx_vk" / "engine" / s for s in first.split(":")[1].split()]
        subprocess.run(["clang++", *flags, *engine_flags, *common, test, *sources, "-ldl", "-o", OUT / f"engine_{test.stem}"],
                       check=True)


def validate(folder):
    """spirv-val on every module in the folder; the refused ones' messages."""
    def check(path):
        r = subprocess.run(["spirv-val", "--target-env", "vulkan1.3", path], capture_output=True, text=True)
        return f"{path.name}: {(r.stdout + r.stderr).strip()}" if r.returncode else None

    files = sorted(folder.glob("*.spv"))
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        bad = [message for message in pool.map(check, files) if message]
    print(f"spirv-val (vulkan1.3): {len(files)} converted shaders, {len(bad)} refused")
    if not files:
        bad.append("no converted shader was written")
    return bad


def validation_messages(out):
    """The validation layer's messages in a test's output. Not one: a colour written with no colour target bound at all
    (newer layers warn). The game draws its shadow maps so, for the pixel shader's alpha test, and nobody gets the colour in
    Direct3D or in Vulkan. A colour lost beside a target that is there (location 1 up) stays a failure."""
    lines = out.splitlines()
    return [line for line, after in zip(lines, lines[1:] + [""]) if ("VUID" in line or "Validation Error" in line or "Validation Warning" in line)
            and not ("ShaderOutputNotConsumed" in line and "writes to output Location 0 but there is no" in after)]


def run(exe, *args, spirv=None):
    """Runs one test; returns whether it passed."""
    command = [OUT / exe, *args]
    if spirv:
        shutil.rmtree(spirv, ignore_errors=True)
        spirv.mkdir(parents=True)
        command.append(spirv)
    start = time.time()
    # every message, or ten that are allowed would hide the next one of the same name
    r = subprocess.run(command, capture_output=True, text=True, errors="replace",
                       env={**os.environ, "VK_LAYER_ENABLE_MESSAGE_LIMIT": "false"})
    out = r.stdout + r.stderr
    messages = validation_messages(out)
    print(out.rstrip() if len(messages) < 20 else "\n".join(messages[:20] + [out[-2000:]]))
    if r.returncode or messages:
        print(f"FAILED {exe} {args[0]}: exit {r.returncode}, {len(messages)} validation message(s)")
        return False
    if spirv:
        bad = validate(spirv)
        if bad:
            print("\n".join(bad[:20]))
            return False
        shutil.rmtree(spirv)  # made from game data, for the game's shaders
    print(f"({args[0]}: {time.time() - start:.0f} s)", flush=True)
    return True


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--no-validation", action="store_true")
    ap.add_argument("--shaders", type=Path, default=ROOT / "build" / "shaders" / "shaders.bin")
    ap.add_argument("--only", choices=["device", "state", "engine", "unit", "malformed", "zone"])
    args = ap.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    build()
    if not args.no_validation:
        layers = subprocess.run(["vulkaninfo", "--summary"], capture_output=True, text=True).stdout
        if "VK_LAYER_KHRONOS_validation" not in layers:
            sys.exit("the Khronos validation layer is not installed (vulkan-validationlayers), or pass --no-validation")
    if not shutil.which("spirv-val"):
        sys.exit("spirv-val is not installed (spirv-tools)")
    ok = True
    if args.only in (None, "device"):
        ok &= run("test_device", "offscreen")
        ok &= run("test_device", "swapchain")
    if args.only in (None, "state"):
        ok &= run("test_state", "all")
    if args.only in (None, "engine"):
        for test in ENGINE_TESTS:
            ok &= run(f"engine_{test.stem}", "all")
    if args.only in (None, "malformed"):
        ok &= run("test_shaders", "malformed", spirv=OUT / "spirv")
    if args.only in (None, "unit"):
        ok &= run("test_shaders", "unit", spirv=OUT / "spirv")
    if args.only in (None, "zone"):
        if args.shaders.exists():
            ok &= run("test_shaders", "zone", args.shaders, spirv=OUT / "spirv")
        else:
            print(f"SKIPPED the game's shaders: no {args.shaders} (python3 tools/renderer/extract_shaders.py)")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()

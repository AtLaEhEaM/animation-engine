"""Compiles engine/src/render/gpu_shaders.hlsl for Direct3D 12 (DXIL) and Vulkan (SPIR-V).

Usage: python tools/build_shaders.py <dxc>      write engine/src/render/gpu_shaders.h
       python tools/build_shaders.py --check    fail if the header was not rebuilt after the last change

The result is committed, so building the engine needs no shader compiler. <dxc> is the DirectX Shader Compiler:
https://github.com/microsoft/DirectXShaderCompiler/releases (used: v1.8.2505.1, which also runs on Linux).
"""
import hashlib, subprocess, sys, tempfile
from pathlib import Path

FOLDER = Path(__file__).resolve().parent.parent / "engine/src/render"
SOURCE = FOLDER / "gpu_shaders.hlsl"
HEADER = FOLDER / "gpu_shaders.h"
ENTRIES = {"mask_vertex": "vs_6_0", "mask_fragment": "ps_6_0", "paint_vertex": "vs_6_0", "paint_fragment": "ps_6_0",
           "filter_vertex": "vs_6_0", "dots_first_fragment": "ps_6_0", "dots_fragment": "ps_6_0", "drawn_first_fragment": "ps_6_0", "drawn_fragment": "ps_6_0"}


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    digest = hashlib.sha256(SOURCE.read_bytes().replace(b"\r\n", b"\n")).hexdigest()
    if sys.argv[1] == "--check":
        if f"SHA-256 {digest}" not in HEADER.read_text("utf-8"):
            sys.exit("gpu_shaders.h is older than gpu_shaders.hlsl. Run tools/build_shaders.py <dxc>.")
        return
    out = ["// Made by tools/build_shaders.py from gpu_shaders.hlsl. Do not edit.", f"// SHA-256 {digest}", "#pragma once", "", "namespace ae::shaders {", ""]
    with tempfile.TemporaryDirectory() as folder:
        for entry, profile in ENTRIES.items():
            for kind, options in {"dxil": ["-Wno-ignored-attributes"], "spirv": ["-spirv", "-fspv-target-env=vulkan1.0"]}.items():
                file = Path(folder) / f"{entry}.{kind}"
                subprocess.run([sys.argv[1], "-T", profile, "-E", entry, "-O3", "-Gis", "-WX", *options, "-Fo", str(file), str(SOURCE)], check=True)
                data = file.read_bytes()
                out.append(f"inline constexpr unsigned char {entry}_{kind}[] = {{")
                out += ["    " + "".join(f"{byte}," for byte in data[i : i + 40]) for i in range(0, len(data), 40)]
                out += ["};", ""]
    out += ["}  // namespace ae::shaders", ""]
    HEADER.write_text("\n".join(out), encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()

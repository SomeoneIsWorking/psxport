#!/usr/bin/env python3
"""Compile the fixed SDL_GPU shader set to an embedded SPIR-V header.

The C array names are an ABI with runtime/psx/render.  Shared ``.glsl`` includes are
dependencies, not entry points; ``record_op.glsl`` is written beside the header from the
op layout in record_raster_setup.h.
"""

from __future__ import annotations

import argparse
import ast
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import NamedTuple

SHADER_DIR_REL = Path("runtime/psx/shaders_gpu")
OP_LAYOUT_RELS = (Path("runtime/psx/gpu/record_raster_setup.h"), Path("runtime/psx/present/vram_rect.h"))
OP_LAYOUT_NAME = "record_op.glsl"


class Shader(NamedTuple):
    source: str
    array: str
    defines: tuple[str, ...] = ()  # a variant of `source` compiled with these macros defined


SHADERS = (
    Shader("fullscreen.vert", "spv_g_fullscreen_vert"),
    Shader("present.frag", "spv_g_present_frag"),
    Shader("present.frag", "spv_g_present_box_frag", ("PRESENT_BOX",)),
    Shader("image.frag", "spv_g_image_frag"),
    Shader("rml.vert", "spv_g_rml_vert"),
    Shader("rml.frag", "spv_g_rml_frag"),
    Shader("pane.vert", "spv_g_pane_vert"),
    Shader("pane.frag", "spv_g_pane_frag"),
    Shader("record.vert", "spv_g_record_vert"),
    Shader("record.vert", "spv_g_record_true_depth_vert", ("RECORD_TRUE_DEPTH",)),
    Shader("record.frag", "spv_g_record_frag"),
    Shader("record.frag", "spv_g_record_depth_mark_frag", ("RECORD_DEPTH_MARK",)),
    Shader("record.frag", "spv_g_record_lean_frag", ("RECORD_LEAN",)),
    Shader("record.frag", "spv_g_record_opaque_frag", ("RECORD_OPAQUE",)),
    Shader("record.frag", "spv_g_record_triangle_frag", ("RECORD_LEAN", "RECORD_TRIANGLE")),
    Shader("record.frag", "spv_g_record_sprite_frag", ("RECORD_LEAN", "RECORD_SPRITE")),
    Shader("record.frag", "spv_g_record_sky_frag", ("RECORD_SKY",)),
    Shader("record.frag", "spv_g_record_flame_frag", ("RECORD_FLAME",)),
    Shader("record.frag", "spv_g_record_lava_frag", ("RECORD_LAVA",)),
    Shader("record.frag", "spv_g_record_fetch_frag", ("RECORD_FETCH",)),
    Shader("record.frag", "spv_g_record_fetch_lean_frag", ("RECORD_FETCH", "RECORD_LEAN")),
    Shader("record.frag", "spv_g_record_fetch_opaque_frag", ("RECORD_FETCH", "RECORD_OPAQUE")),
    Shader("record.frag", "spv_g_record_fetch_triangle_frag", ("RECORD_FETCH", "RECORD_LEAN", "RECORD_TRIANGLE")),
    Shader("record.frag", "spv_g_record_fetch_sprite_frag", ("RECORD_FETCH", "RECORD_LEAN", "RECORD_SPRITE")),
    Shader("record.frag", "spv_g_record_fetch_sky_frag", ("RECORD_FETCH", "RECORD_SKY")),
    Shader("record.frag", "spv_g_record_fetch_flame_frag", ("RECORD_FETCH", "RECORD_FLAME")),
    Shader("record.frag", "spv_g_record_fetch_lava_frag", ("RECORD_FETCH", "RECORD_LAVA")),
    Shader("shadow.vert", "spv_g_shadow_vert"),
    Shader("cover.vert", "spv_g_cover_vert"),
    Shader("shadow.frag", "spv_g_shadow_frag"),
)

# The Metal Shading Language version the translated shaders target: framebuffer fetch on macOS needs 2.3.
MSL_VERSION = "20300"

# SPIR-V words the binding rewrite reads.
_OP_DECORATE = 71
_DECORATION_BINDING = 33
_DECORATION_DESCRIPTOR_SET = 34


class GeneratorError(RuntimeError):
    """A user-facing generator failure without a Python traceback."""


def find_glslc(search_path: str | None = None) -> str:
    glslc = shutil.which("glslc", path=search_path)
    if glslc is None:
        raise GeneratorError("glslc not found (install the Vulkan SDK)")
    return glslc


def dependency_paths(root: Path, tool_path: Path) -> list[Path]:
    shader_dir = root / SHADER_DIR_REL
    dependencies = [tool_path, *(root / rel for rel in OP_LAYOUT_RELS)]
    for suffix in ("*.vert", "*.frag", "*.glsl"):
        dependencies.extend(shader_dir.glob(suffix))
    return dependencies


def path_is_current(path: Path, dependencies: list[Path]) -> bool:
    if not path.is_file() or not dependencies:
        return False
    path_mtime = path.stat().st_mtime_ns
    return all(path_mtime > dependency.stat().st_mtime_ns for dependency in dependencies)


def integer_value(expression: str, known: dict[str, int]) -> int:
    """An integer expression such as ``1u << 8``, ``-64`` or ``1 + kRecordMaxCanvases``."""
    tree = ast.parse(re.sub(r"(?<=[0-9a-fA-F])u\b", "", expression), mode="eval")
    allowed = (ast.Expression, ast.BinOp, ast.Constant, ast.Name, ast.Load, ast.LShift, ast.BitOr, ast.Add, ast.Sub, ast.Mult,
               ast.UnaryOp, ast.USub)
    if not all(isinstance(node, allowed) for node in ast.walk(tree)):
        raise GeneratorError(f"op layout value is not an integer expression: {expression}")
    try:
        return int(eval(compile(tree, "<op layout>", "eval"), {"__builtins__": {}}, known))
    except NameError as error:
        raise GeneratorError(f"op layout value names an unknown constant: {expression}") from error


def op_layout_glsl(root: Path) -> str:
    """The op layout's constants as GLSL: ints stay int, enumerators become uint."""
    lines = ["// GENERATED by tools/gen_gpu_shaders.py from record_raster_setup.h and vram_rect.h.\n"]
    known: dict[str, int] = {}
    for rel in reversed(OP_LAYOUT_RELS):
        text = re.sub(r"//[^\n]*", "", (root / rel).read_text(encoding="utf-8"))
        for name, value in re.findall(r"inline constexpr int (\w+) = ([^;]+);", text):
            known[name] = integer_value(value, known)
            lines.append(f"const int {name} = {known[name]};\n")
        for scoped, enum_name, body in re.findall(r"enum (class )?(\w+)\s*:\s*[\w:]+\s*\{([^}]*)\}", text):
            for entry in body.split(","):
                if "=" not in entry:
                    continue
                name, value = (part.strip() for part in entry.split("=", 1))
                glsl_name = f"k{enum_name}{name}" if scoped else name
                known[name] = integer_value(value, known)
                lines.append(f"const uint {glsl_name} = {known[name]}u;\n")
    return "".join(lines)


def compile_shader(
    glslc: str, include_dirs: list[Path], shader_dir: Path, source_name: str, output: Path, defines: tuple[str, ...]
) -> None:
    command = [glslc]
    for include_dir in include_dirs:
        command += ["-I", str(include_dir)]
    command += [f"-D{define}" for define in defines]
    command += [str(shader_dir / source_name), "-o", str(output)]
    result = subprocess.run(command, capture_output=True, text=True, check=False)
    if result.returncode != 0:
        detail = (result.stderr or result.stdout).strip()
        suffix = f"\n{detail}" if detail else ""
        raise GeneratorError(f"glslc failed for {source_name} (exit {result.returncode}){suffix}")
    if result.stdout:
        sys.stdout.write(result.stdout)
    if result.stderr:
        sys.stderr.write(result.stderr)


def find_spirv_cross(search_path: str | None = None) -> str:
    spirv_cross = shutil.which("spirv-cross", path=search_path)
    if spirv_cross is None:
        raise GeneratorError("spirv-cross not found (macOS: brew install spirv-cross; it ships with the Vulkan SDK)")
    return spirv_cross


def metal_slots(reflection: dict) -> dict[tuple[int, int], int]:
    """Each buffer's (set, binding) and the [[buffer]] index SDL_GPU's Metal backend binds it at.

    SDL_GPU's SPIR-V layout numbers a stage's sampled textures, then storage textures, then storage buffers in one
    set, and its uniform buffers from 0 in the next; its Metal layout keeps the texture order and puts the uniform
    buffers first in [[buffer]], the storage buffers after them. Textures and uniform buffers keep their binding.
    """
    uniforms = reflection.get("ubos", [])
    slots = {(ubo["set"], ubo["binding"]): ubo["binding"] for ubo in uniforms}
    storage = sorted(reflection.get("ssbos", []), key=lambda ssbo: ssbo["binding"])
    for index, ssbo in enumerate(storage):
        slots[(ssbo["set"], ssbo["binding"])] = len(uniforms) + index
    return slots


def rebind_spirv(data: bytes, slots: dict[tuple[int, int], int]) -> bytes:
    """`data` with each Binding decoration in `slots` replaced by its Metal index."""
    words = list(struct.unpack(f"<{len(data) // 4}I", data))
    sets: dict[int, int] = {}
    bindings: dict[int, int] = {}  # target id -> index of its Binding literal
    at = 5
    while at < len(words):
        count, opcode = words[at] >> 16, words[at] & 0xFFFF
        if count == 0:
            raise GeneratorError("malformed SPIR-V: zero-length instruction")
        if opcode == _OP_DECORATE and count >= 4:
            if words[at + 2] == _DECORATION_DESCRIPTOR_SET:
                sets[words[at + 1]] = words[at + 3]
            elif words[at + 2] == _DECORATION_BINDING:
                bindings[words[at + 1]] = at + 3
        at += count
    for target, literal in bindings.items():
        slot = slots.get((sets.get(target, 0), words[literal]))
        if slot is not None:
            words[literal] = slot
    return struct.pack(f"<{len(words)}I", *words)


def translate_msl(spirv_cross: str, spv_path: Path, output: Path) -> str:
    """The Metal source of `spv_path`, its bindings at SDL_GPU's Metal indices and its subpass input fetched."""
    reflected = subprocess.run([spirv_cross, str(spv_path), "--reflect"], capture_output=True, text=True, check=False)
    if reflected.returncode != 0:
        raise GeneratorError(f"spirv-cross --reflect failed for {spv_path.name}\n{reflected.stderr.strip()}")
    rebound = output.with_suffix(".metal.spv")
    rebound.write_bytes(rebind_spirv(spv_path.read_bytes(), metal_slots(json.loads(reflected.stdout))))
    command = [spirv_cross, str(rebound), "--msl", "--msl-version", MSL_VERSION, "--msl-decoration-binding",
               "--msl-framebuffer-fetch", "--output", str(output)]
    result = subprocess.run(command, capture_output=True, text=True, check=False)
    if result.returncode != 0:
        raise GeneratorError(f"spirv-cross --msl failed for {spv_path.name}\n{(result.stderr or result.stdout).strip()}")
    return output.read_text(encoding="utf-8")


def msl_array(source: str, array_name: str) -> str:
    """`source` as a NUL-terminated byte array; the _len excludes the terminator."""
    data = source.encode("utf-8")
    lines = [f"static const unsigned char {array_name}[] = {{"]
    for start in range(0, len(data), 24):
        lines.append("  " + ", ".join(f"0x{byte:02x}" for byte in data[start : start + 24]) + ",")
    lines.append("  0x00,")
    lines.append("};")
    lines.append(f"static const unsigned {array_name}_len = {len(data)};")
    return "\n".join(lines) + "\n"


def msl_name(array: str) -> str:
    return "msl_" + array.removeprefix("spv_")


def spirv_array(path: Path, array_name: str) -> str:
    data = path.read_bytes()
    if len(data) % 4 != 0:
        raise GeneratorError(f"{path.name}: SPIR-V not word-aligned")
    words = struct.unpack(f"<{len(data) // 4}I", data)
    lines = [f"static const uint32_t {array_name}[] = {{"]
    for start in range(0, len(words), 8):
        chunk = ", ".join(f"0x{word:08x}" for word in words[start : start + 8])
        lines.append(f"  {chunk},")
    lines.append("};")
    lines.append(f"static const unsigned {array_name}_len = sizeof({array_name});")
    return "\n".join(lines) + "\n"


def generate(
    root: Path,
    glslc: str,
    *,
    output: Path,
    tool_path: Path | None = None,
    stamp: Path | None = None,
    announce: bool = True,
    spirv_cross: str | None = None,
) -> bool:
    """Writes the header; with `spirv_cross` it also carries every shader as Metal source (msl_g_*)."""
    tool_path = tool_path or Path(__file__).resolve()
    shader_dir = root / SHADER_DIR_REL
    dependencies = dependency_paths(root, tool_path)
    freshness_owner = stamp or output
    if output.is_file() and path_is_current(freshness_owner, dependencies):
        return False

    missing = [shader.source for shader in SHADERS if not (shader_dir / shader.source).is_file()]
    if missing:
        raise GeneratorError("missing shader source(s): " + ", ".join(missing))

    output.parent.mkdir(parents=True, exist_ok=True)
    op_layout = output.parent / OP_LAYOUT_NAME
    op_layout_text = op_layout_glsl(root)
    if not op_layout.is_file() or op_layout.read_text(encoding="utf-8") != op_layout_text:
        op_layout.write_text(op_layout_text, encoding="utf-8")
    with tempfile.TemporaryDirectory(prefix="gen_gpu_shaders-", dir=output.parent) as temp_name:
        temp_dir = Path(temp_name)
        header = [
            "// GENERATED by tools/gen_gpu_shaders.py — do not edit. SPIR-V (and, where built, Metal) for the SDL_GPU\n",
            "// renderer.\n",
            "#include <stdint.h>\n",
        ]
        # PSXPORT_MSL(name) is a ShaderCode's Metal pair for msl_g_<name>, or none when Metal was not built.
        if spirv_cross is not None:
            header.append("#define PSXPORT_GPU_SHADERS_MSL 1\n")
            header.append("#define PSXPORT_MSL(name) msl_g_##name, msl_g_##name##_len\n")
        else:
            header.append("#define PSXPORT_MSL(name) nullptr, 0\n")
        for shader in SHADERS:
            spv_path = temp_dir / f"{shader.array}.spv"
            compile_shader(glslc, [shader_dir, output.parent], shader_dir, shader.source, spv_path, shader.defines)
            header.append(spirv_array(spv_path, shader.array))
            if spirv_cross is not None:
                source = translate_msl(spirv_cross, spv_path, temp_dir / f"{shader.array}.metal")
                header.append(msl_array(source, msl_name(shader.array)))
        temp_header = temp_dir / output.name
        temp_header.write_text("".join(header), encoding="utf-8")
        header_changed = not output.is_file() or temp_header.read_bytes() != output.read_bytes()
        if header_changed:
            os.replace(temp_header, output)

    if stamp is not None:
        stamp.parent.mkdir(parents=True, exist_ok=True)
        stamp.touch()

    if announce:
        if header_changed:
            print(f"[gen_gpu_shaders] wrote {output}")
        else:
            print("[gen_gpu_shaders] shader bytes unchanged; refreshed dependency stamp")
    return header_changed


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--output",
        type=Path,
        help="generated header path owned by this consumer build tree",
    )
    parser.add_argument(
        "--stamp",
        type=Path,
        help="CMake dependency stamp; updated only after every shader compiles successfully",
    )
    parser.add_argument(
        "--msl",
        action="store_true",
        help="also translate every shader to Metal (spirv-cross), for SDL_GPU's Metal backend",
    )
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent
    try:
        if args.output is None:
            raise GeneratorError("--output is required")
        stamp = args.stamp
        if stamp is None:
            stamp = root / "scratch/gen_gpu_shaders.stamp"
        generate(root, find_glslc(), output=args.output, stamp=stamp,
                 spirv_cross=find_spirv_cross() if args.msl else None)
    except GeneratorError as error:
        print(f"gen_gpu_shaders: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

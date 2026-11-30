#!/usr/bin/env python3
"""Build HarmMonk.ZDL from harmmonk.c + manifest.json + screen.py.

Usage:
  python -B build.py            # full build -> ../../dist/HarmMonk.ZDL (auto-bumps fxid_version)
  python -B build.py --no-bump  # full build without bumping fxid_version
  python -B build.py --headers  # only regenerate harmmonk_params.h (no TI needed)
  python -B build.py --nop      # smoke build: UI only, DSP replaced by NOP
  python -B build.py --no-init  # without the materializing _init (bisect only)
  python -B build.py --out P    # write the ZDL to P instead
  python -B build.py --gid N    # another category (e.g. 7 = SFX), for testing
"""

from __future__ import annotations

import json
import re
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parent.parent                            # Custom-Zoom-ZDL/
sys.path.insert(0, str(PROJECT / "build"))            # linker, screen_image, manifest_params, zdl_build
sys.path.insert(0, str(HERE))                          # screen.py

from manifest_params import write_param_header  # noqa: E402
from zdl_build import compile_c, encode_rle, link_common  # noqa: E402


def _bump_version(ver: str) -> str:
    major_s, minor_s = ver.split(".")
    major, minor = int(major_s), int(minor_s) + 1
    if minor >= 100:
        major += 1
        minor = 0
    return f"{major}.{minor:02d}"


def main() -> None:
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8", errors="replace")

    args = set(sys.argv[1:])
    manifest_path = HERE / "manifest.json"
    manifest_text = manifest_path.read_text()
    manifest = json.loads(manifest_text)
    if "--headers" not in args and "--no-bump" not in args:
        old_ver = manifest.get("fxid_version", "1.00")
        new_ver = _bump_version(old_ver)
        manifest["fxid_version"] = new_ver
        manifest_path.write_text(
            re.sub(r'("fxid_version"\s*:\s*)"[^"]*"', rf'\g<1>"{new_ver}"', manifest_text, count=1)
        )
        print(f"[harmmonk] version {old_ver} -> {new_ver}")

    write_param_header(manifest, HERE / "harmmonk_params.h", "HARMMONK")
    print("[harmmonk] headers regenerated")
    if "--headers" in args:
        return

    from linker import GID_PREFIX, LinkerConfig, link, params_from_manifest  # noqa: E402
    from screen import KNOB_SLOTS, draw  # noqa: E402

    defines: list[str] = []
    if "--gid" in sys.argv:
        manifest["gid"] = int(sys.argv[sys.argv.index("--gid") + 1])
        manifest["audio_func_name"] = f"Fx_{GID_PREFIX[manifest['gid']]}_{manifest['effect_name']}"
        defines.append(f"HM_AUDIO_FUNC={manifest['audio_func_name']}")

    obj = HERE / "harmmonk.obj"
    out_zdl = PROJECT / "dist" / f"{manifest['effect_name']}.ZDL"
    if "--out" in sys.argv:
        out_zdl = Path(sys.argv[sys.argv.index("--out") + 1]).resolve()
    out_zdl.parent.mkdir(parents=True, exist_ok=True)

    compile_c(HERE / "harmmonk.c", obj, defines=defines, space=0)

    cfg = LinkerConfig(
        effect_name=manifest["effect_name"],
        audio_func_name=manifest.get("audio_func_name"),
        gid=manifest["gid"],
        fxid=manifest["fxid"],
        params=params_from_manifest(manifest["params"]),
        obj_path=obj,
        output_path=out_zdl,
        fxid_version=manifest.get("fxid_version", "1.00").encode("ascii"),
        flags_byte=manifest.get("flags_byte", 0x01),
        screen_image=encode_rle(draw()),
        knob_positions=[(i + 2, x, y) for i, (x, y) in enumerate(KNOB_SLOTS)],
        knob_bitmap=(1, 1, 11, bytes(11)),
        audio_nop=manifest.get("audio_nop", False) or "--nop" in args,
        dsp_cost=manifest.get("dsp_cost", 25.0),
        **{
            **link_common(),
            "materialize_init": "--no-init" not in args,
            "init_call_loop": False,
            "drop_ti_abs_symbols": False,
            "dynamic_entries": 21,
            "anon_edit_syms": False,
        },
    )
    link(cfg)
    obj.unlink(missing_ok=True)
    out_png = out_zdl.with_suffix(".png")
    shutil.copyfile(HERE / "screen.png", out_png)
    print(f"\n[harmmonk] done -> {out_zdl} (+ {out_png.name})")


if __name__ == "__main__":
    main()

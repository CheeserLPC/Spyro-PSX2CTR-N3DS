#!/usr/bin/env python3
"""
patch_spyro_widescreen.py - Patch lifted Spyro the Dragon (SCUS-94228) C sources
for true 5:3 Hor+ widescreen on Nintendo 3DS (400x240 top screen).

Why 0.8x on Row 0 (X-axis) of the scaled camera matrix:
  Spyro renders at 512x240 with H=341, OFX=256, OFY=120.
  Originally, Spyro scales Row 1 (Y-axis) by 320/512 = 5/8 = 0.625 so that
  512x240 displays with 1:1 proportions on a 4:3 TV:
    tan(fov_h/2) = 256 / 341 = 0.7507
    tan(fov_v/2) = 120 / (341 * 0.625) = 0.5630   (ratio = 4:3)
  On the 3DS 5:3 (400x240) top screen, scaling Row 0 (X-axis) by 4/5 = 0.8
  while keeping Row 1 at 5/8 preserves vertical FOV and widens horizontal FOV
  by 1.25x (+12.5% per side) with exact 1:1 square-pixel proportions:
    tan(fov_h/2) = 256 / (341 * 0.8) = 0.9384
    tan(fov_v/2) = 0.5630                          (ratio = 5:3)

Frustum culling:
  - Moby cullers (sub_8001F158, sub_800208FC, sub_80022A2C) transform with the
    SCALED camera matrix (0x80076DD0 +0..19), so their 4*|X| >= 3*Z check
    automatically widens to |X_unscaled| >= 0.9375*Z once Row 0 is 0.8x.
  - World-sector / terrain culler (sub_800258F0) transforms with the UNSCALED
    camera matrix (0x80076DE4 +20..39), so its 4*(|X| +/- r_x) - 3*(Z +/- r_z)
    checks must be widened explicitly:
      * Outside-frustum cull: 0.75*Z -> 1.00*Z  (eliminates edge chunk pop-out)
      * Inside-frustum skip-clip: 0.75*Z -> 0.875*Z  (clips chunks near 5:3 edge)

Usage:
  python tools/patch_spyro_widescreen.py <recomp_dir> [--dry-run]
"""

import os
import sys

MARKER = "/* SPYRO_HOR_PLUS_5_3 */"

SCALE_ROW0_SP16 = (
    "    " + MARKER + "\n"
    "    ps1_w16(cpu, cpu->r[29] + (uint32_t)16, (uint16_t)(((int32_t)(int16_t)ps1_r16(cpu, cpu->r[29] + (uint32_t)16) * 4) / 5));\n"
    "    ps1_w16(cpu, cpu->r[29] + (uint32_t)18, (uint16_t)(((int32_t)(int16_t)ps1_r16(cpu, cpu->r[29] + (uint32_t)18) * 4) / 5));\n"
    "    ps1_w16(cpu, cpu->r[29] + (uint32_t)20, (uint16_t)(((int32_t)(int16_t)ps1_r16(cpu, cpu->r[29] + (uint32_t)20) * 4) / 5));\n"
)

SCALE_ROW0_SP48 = (
    "    " + MARKER + "\n"
    "    ps1_w16(cpu, cpu->r[29] + (uint32_t)48, (uint16_t)(((int32_t)(int16_t)ps1_r16(cpu, cpu->r[29] + (uint32_t)48) * 4) / 5));\n"
    "    ps1_w16(cpu, cpu->r[29] + (uint32_t)50, (uint16_t)(((int32_t)(int16_t)ps1_r16(cpu, cpu->r[29] + (uint32_t)50) * 4) / 5));\n"
    "    ps1_w16(cpu, cpu->r[29] + (uint32_t)52, (uint16_t)(((int32_t)(int16_t)ps1_r16(cpu, cpu->r[29] + (uint32_t)52) * 4) / 5));\n"
)

PATCHES = [
    # 1. Main camera projection matrix builder (sub_80033C50 -> 0x80076DD0)
    (
        "recomp_02.c",
        "Main camera matrix Row 0 x0.8 (0x80076DD0)",
        "L_80033E0C:\n"
        "    cpu->r[2] = (uint32_t)((int32_t)cpu->r[2] >> 9);\n"
        "    ps1_w16(cpu, cpu->r[29] + (uint32_t)26, (uint16_t)cpu->r[2]);\n"
        "    cpu->r[4] = (cpu->r[18] + (uint32_t)(-78));",
        "L_80033E0C:\n"
        "    cpu->r[2] = (uint32_t)((int32_t)cpu->r[2] >> 9);\n"
        "    ps1_w16(cpu, cpu->r[29] + (uint32_t)26, (uint16_t)cpu->r[2]);\n"
        + SCALE_ROW0_SP16 +
        "    cpu->r[4] = (cpu->r[18] + (uint32_t)(-78));",
    ),
    # 2. Skybox / transition camera matrix builder (recomp_01.c -> sub_8004EBA8)
    (
        "recomp_01.c",
        "Skybox/transition camera matrix Row 0 x0.8",
        "L_8001A304:\n"
        "    cpu->r[2] = (uint32_t)((int32_t)cpu->r[2] >> 9);\n"
        "    ps1_w16(cpu, cpu->r[29] + (uint32_t)58, (uint16_t)cpu->r[2]);\n"
        "    cpu->r[4] = (0u + (uint32_t)(-1));",
        "L_8001A304:\n"
        "    cpu->r[2] = (uint32_t)((int32_t)cpu->r[2] >> 9);\n"
        "    ps1_w16(cpu, cpu->r[29] + (uint32_t)58, (uint16_t)cpu->r[2]);\n"
        + SCALE_ROW0_SP48 +
        "    cpu->r[4] = (0u + (uint32_t)(-1));",
    ),
    # 3. Secondary 3D / portal / clouds camera matrix builder (sub_80050BE0)
    (
        "recomp_06.c",
        "Secondary 3D / portal camera matrix Row 0 x0.8",
        "L_80050E64:\n"
        "    cpu->r[3] = 0x80070000u;\n"
        "    cpu->r[3] = ps1_r32(cpu, cpu->r[3] + (uint32_t)22716);\n"
        "    cpu->r[2] = (uint32_t)((int32_t)cpu->r[2] >> 9);\n"
        "    ps1_w32(cpu, cpu->r[29] + (uint32_t)264, 0u);\n"
        "    { int _c = ((int32_t)cpu->r[3] <= 0);\n"
        "      ps1_w16(cpu, cpu->r[29] + (uint32_t)58, (uint16_t)cpu->r[2]);\n"
        "      if (_c) goto L_80051F88;\n"
        "    }",
        "L_80050E64:\n"
        "    cpu->r[3] = 0x80070000u;\n"
        "    cpu->r[3] = ps1_r32(cpu, cpu->r[3] + (uint32_t)22716);\n"
        "    cpu->r[2] = (uint32_t)((int32_t)cpu->r[2] >> 9);\n"
        "    ps1_w32(cpu, cpu->r[29] + (uint32_t)264, 0u);\n"
        + SCALE_ROW0_SP48 +
        "    { int _c = ((int32_t)cpu->r[3] <= 0);\n"
        "      ps1_w16(cpu, cpu->r[29] + (uint32_t)58, (uint16_t)cpu->r[2]);\n"
        "      if (_c) goto L_80051F88;\n"
        "    }",
    ),
    # 4. World-sector / terrain outside-frustum horizontal cull (sub_800258F0)
    (
        "recomp_01.c",
        "World-sector outside-frustum X cull (0.75*Z -> 1.00*Z)",
        "L_80025AAC:\n"
        "    cpu->r[1] = (cpu->r[6] - cpu->r[11]);\n"
        "    cpu->r[1] = (cpu->r[1] << 2);\n"
        "    cpu->r[3] = (cpu->r[2] << 1);\n"
        "    cpu->r[2] = (cpu->r[2] + cpu->r[3]);\n"
        "    cpu->r[1] = (cpu->r[1] - cpu->r[2]);",
        "L_80025AAC:\n"
        "    " + MARKER + "\n"
        "    cpu->r[1] = (cpu->r[6] - cpu->r[11]);\n"
        "    cpu->r[1] = (cpu->r[1] - cpu->r[2]);",
    ),
    # 5. World-sector / terrain inside-frustum skip-clip X check (sub_800258F0)
    (
        "recomp_01.c",
        "World-sector skip-clip X check (0.75*Z -> 0.875*Z)",
        "    cpu->r[1] = (cpu->r[6] + cpu->r[11]);\n"
        "    cpu->r[2] = (cpu->r[8] - cpu->r[12]);\n"
        "    cpu->r[1] = (cpu->r[1] << 2);\n"
        "    cpu->r[3] = (cpu->r[2] << 1);\n"
        "    cpu->r[2] = (cpu->r[2] + cpu->r[3]);\n"
        "    cpu->r[1] = (cpu->r[1] - cpu->r[2]);",
        "    " + MARKER + "\n"
        "    cpu->r[1] = (cpu->r[6] + cpu->r[11]);\n"
        "    cpu->r[2] = (cpu->r[8] - cpu->r[12]);\n"
        "    cpu->r[1] = (cpu->r[1] << 3);\n"
        "    cpu->r[3] = (cpu->r[2] << 3);\n"
        "    cpu->r[2] = (cpu->r[3] - cpu->r[2]);\n"
        "    cpu->r[1] = (cpu->r[1] - cpu->r[2]);",
    ),
    # 6. Full 240px vertical DRAWENV (removes 8px top/bottom NTSC overscan bars)
    (
        "recomp_00.c",
        "DRAWENV full 240px height (y=8/248 h=224 -> y=0/240 h=240)",
        "    cpu->r[6] = (0u + (uint32_t)8);\n"
        "    cpu->r[7] = (0u + (uint32_t)512);\n"
        "    cpu->r[17] = (0u + (uint32_t)224);\n"
        "    cpu->r[31] = 0x800122F4u;\n"
        "    ps1_w32(cpu, cpu->r[29] + (uint32_t)16, cpu->r[17]);\n"
        "    sub_8005EA94(cpu);\n"
        "    cpu->r[4] = (cpu->r[16] + (uint32_t)132);\n"
        "    cpu->r[5] = (0u + 0u);\n"
        "    cpu->r[6] = (0u + (uint32_t)248);",
        "    " + MARKER + "\n"
        "    cpu->r[6] = (0u + (uint32_t)0);\n"
        "    cpu->r[7] = (0u + (uint32_t)512);\n"
        "    cpu->r[17] = (0u + (uint32_t)240);\n"
        "    cpu->r[31] = 0x800122F4u;\n"
        "    ps1_w32(cpu, cpu->r[29] + (uint32_t)16, cpu->r[17]);\n"
        "    sub_8005EA94(cpu);\n"
        "    cpu->r[4] = (cpu->r[16] + (uint32_t)132);\n"
        "    cpu->r[5] = (0u + 0u);\n"
        "    cpu->r[6] = (0u + (uint32_t)240);",
    ),
    # 7. World-sector / terrain vertical outside-frustum cull for full 240px height
    (
        "recomp_01.c",
        "World-sector outside-frustum Y cull (17/32 -> 20/32 for 240px)",
        "L_80025AE8:\n"
        "    cpu->r[1] = (cpu->r[7] - cpu->r[13]);\n"
        "    cpu->r[1] = (cpu->r[1] << 5);\n"
        "    cpu->r[3] = (cpu->r[2] << 4);\n"
        "    cpu->r[2] = (cpu->r[2] + cpu->r[3]);\n"
        "    cpu->r[1] = (cpu->r[1] - cpu->r[2]);",
        "L_80025AE8:\n"
        "    " + MARKER + "\n"
        "    cpu->r[1] = (cpu->r[7] - cpu->r[13]);\n"
        "    cpu->r[1] = (cpu->r[1] << 5);\n"
        "    cpu->r[3] = (cpu->r[2] << 4);\n"
        "    cpu->r[2] = ((cpu->r[2] << 2) + cpu->r[3]);\n"
        "    cpu->r[1] = (cpu->r[1] - cpu->r[2]);",
    ),
    # 8. Wire main loop RenderFrame (sub_8001ED5C) through ps1_game_hook_render_frame
    (
        "recomp_00.c",
        "Include ps1_game_hooks.h for render interpolation hook",
        "#include \"recomp_funcs.h\"\n\nvoid sub_80012204(Ps1Cpu *cpu) {",
        "#include \"recomp_funcs.h\"\n#include \"ps1_game_hooks.h\"\n\nvoid sub_80012204(Ps1Cpu *cpu) {",
    ),
    (
        "recomp_00.c",
        "Route main loop sub_8001ED5C through ps1_game_hook_render_frame",
        "    cpu->r[31] = 0x80012284u;\n"
        "    /* nop */\n"
        "    sub_8001ED5C(cpu);\n"
        "    /* nop */\n"
        "    goto L_8001222C;",
        "    cpu->r[31] = 0x80012284u;\n"
        "    " + MARKER + "\n"
        "    if (!ps1_game_hook_render_frame || !ps1_game_hook_render_frame(cpu)) sub_8001ED5C(cpu);\n"
        "    /* nop */\n"
        "    goto L_8001222C;",
    ),
    # 9. Shorten mandatory 210-VBlank (3.5s) boot splash waits once CD loads finish
    (
        "recomp_00.c",
        "Shorten Universal Studios splash wait (210 -> 30 VBlanks)",
        "L_800129C8:\n"
        "    cpu->r[31] = 0x800129D0u;\n"
        "    cpu->r[4] = (0u + (uint32_t)(-1));\n"
        "    sub_8005DBC4(cpu);\n"
        "    cpu->r[2] = (cpu->r[2] - cpu->r[20]);\n"
        "    cpu->r[2] = ((int32_t)cpu->r[2] < 210 ? 1u : 0u);",
        "L_800129C8:\n"
        "    " + MARKER + "\n"
        "    cpu->r[31] = 0x800129D0u;\n"
        "    cpu->r[4] = (0u + (uint32_t)(-1));\n"
        "    sub_8005DBC4(cpu);\n"
        "    cpu->r[2] = (cpu->r[2] - cpu->r[20]);\n"
        "    cpu->r[2] = ((int32_t)cpu->r[2] < 30 ? 1u : 0u);",
    ),
    (
        "recomp_00.c",
        "Shorten second boot splash / black-screen wait (210 -> 1 VBlank)",
        "L_80012B48:\n"
        "    cpu->r[31] = 0x80012B50u;\n"
        "    cpu->r[4] = (0u + (uint32_t)(-1));\n"
        "    sub_8005DBC4(cpu);\n"
        "    cpu->r[2] = (cpu->r[2] - cpu->r[20]);\n"
        "    cpu->r[2] = ((int32_t)cpu->r[2] < 210 ? 1u : 0u);",
        "L_80012B48:\n"
        "    " + MARKER + "\n"
        "    cpu->r[31] = 0x80012B50u;\n"
        "    cpu->r[4] = (0u + (uint32_t)(-1));\n"
        "    sub_8005DBC4(cpu);\n"
        "    cpu->r[2] = (cpu->r[2] - cpu->r[20]);\n"
        "    cpu->r[2] = ((int32_t)cpu->r[2] < 1 ? 1u : 0u);",
    ),
]


def main():
    if len(sys.argv) < 2:
        print("Usage: patch_spyro_widescreen.py <recomp_dir> [--dry-run]")
        sys.exit(1)

    recomp_dir = sys.argv[1]
    dry_run = "--dry-run" in sys.argv[2:]

    files_cache = {}
    applied = 0
    already = 0
    missing = 0

    for fname, desc, old, new in PATCHES:
        fpath = os.path.join(recomp_dir, fname)
        if fpath not in files_cache:
            with open(fpath, "r", encoding="utf-8", newline="") as f:
                raw = f.read()
            files_cache[fpath] = (raw, "\r\n" if "\r\n" in raw else "\n")

        raw, eol = files_cache[fpath]
        norm = raw.replace("\r\n", "\n")

        if new in norm:
            print(f"  [SKIP] {fname}: {desc} (already patched)")
            already += 1
        elif old in norm:
            cnt = norm.count(old)
            if cnt != 1:
                print(f"  [ERROR] {fname}: {desc} matched {cnt} times (expected 1)")
                missing += 1
                continue
            norm = norm.replace(old, new, 1)
            files_cache[fpath] = (norm.replace("\n", eol), eol)
            print(f"  [OK]   {fname}: {desc}")
            applied += 1
        else:
            print(f"  [MISS] {fname}: {desc}")
            missing += 1

    if not dry_run and applied > 0:
        for fpath, (raw, _) in files_cache.items():
            with open(fpath, "w", encoding="utf-8", newline="") as f:
                f.write(raw)

    mode = "DRY RUN" if dry_run else "APPLIED"
    print(f"patch_spyro_widescreen.py ({mode}): {applied} patched, {already} already present, {missing} missing.")
    sys.exit(1 if missing else 0)


if __name__ == "__main__":
    main()

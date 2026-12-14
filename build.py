#!/usr/bin/env python3
"""
One-command builder for Spyro the Dragon (USA, SCUS-94228) -> New Nintendo 3DS (PSX2CTR).

Builds your one-time game.p2c payload (plus hooks.p2c) from your legally dumped
MODE2/2352 Spyro .bin disc image, and optionally downloads the latest open-source
PSX2CTR Universal Runner (.cia / .3dsx) and copies everything to your 3DS SD card.
"""

import argparse
import io
import os
import shutil
import subprocess
import sys
import urllib.request
import zipfile
from pathlib import Path
from typing import Optional

ROOT = Path(__file__).resolve().parent
SDK_DIR = ROOT / "external" / "PSX2CTR"
PSX2CTR_ZIP_URL = "https://github.com/CheeserLPC/PSX2CTR/archive/refs/heads/main.zip"
RUNNER_RELEASE_BASE = "https://github.com/CheeserLPC/PSX2CTR/releases/latest/download"


def log(msg: str) -> None:
    print(msg, flush=True)


def run_step(cmd: list[str], env: Optional[dict] = None, cwd: Optional[Path] = None) -> None:
    log(f"  > {' '.join(cmd)}")
    proc = subprocess.run(cmd, env=env, cwd=str(cwd or ROOT))
    if proc.returncode != 0:
        raise RuntimeError(f"Step failed with exit code {proc.returncode}: {' '.join(cmd)}")


def is_spyro_bin(path: Path) -> bool:
    """Quick header scan for SCUS_942.28 inside a MODE2/2352 or 2048 disc image."""
    if not path.is_file() or path.stat().st_size < 1024 * 1024:
        return False
    try:
        with path.open("rb") as f:
            # SYSTEM.CNF is near the start of the ISO (first ~512 KB covers sector 16..200)
            head = f.read(512 * 1024)
        return b"SCUS_942.28" in head
    except OSError:
        return False


def find_spyro_disc(explicit: Optional[Path]) -> Path:
    if explicit:
        p = explicit.expanduser().resolve()
        if not p.exists():
            raise FileNotFoundError(f"Disc image not found: {p}")
        return p

    search_dirs = [ROOT / "discs", ROOT]
    candidates: list[Path] = []
    for d in search_dirs:
        if d.is_dir():
            for ext in ("*.bin", "*.BIN", "*.iso", "*.ISO"):
                candidates.extend(sorted(d.glob(ext)))

    for c in candidates:
        if is_spyro_bin(c):
            return c

    if candidates:
        return candidates[0]

    # Check for common compressed/alternative formats in discs/ to give a helpful hint
    discs_dir = ROOT / "discs"
    hint = ""
    if discs_dir.is_dir():
        other_files = [p.name for p in sorted(discs_dir.iterdir()) if p.is_file()]
        if other_files:
            hint = (
                f"\n\nFound these files in 'discs/': {', '.join(other_files[:5])}\n"
                "If your game is inside a .zip, .7z, or .rar archive, extract it first so the .bin file is directly inside 'discs/'."
            )

    raise FileNotFoundError(
        "No Spyro the Dragon (.bin) disc image found!\n"
        "Drop your legally dumped SCUS-94228 .bin file into the 'discs/' folder\n"
        "or pass --disc path/to/spyro.bin" + hint
    )


def ensure_psx2ctr_sdk() -> None:
    if (SDK_DIR / "platform" / "3ds" / "core.mk").exists():
        return

    log("[0/5] PSX2CTR submodule is empty — fetching PSX2CTR SDK...")
    if (ROOT / ".git").exists() and shutil.which("git"):
        res = subprocess.run(["git", "submodule", "update", "--init", "--recursive"], cwd=str(ROOT))
        if res.returncode == 0 and (SDK_DIR / "platform" / "3ds" / "core.mk").exists():
            return

    log(f"  Downloading {PSX2CTR_ZIP_URL} ...")
    req = urllib.request.Request(PSX2CTR_ZIP_URL, headers={"User-Agent": "Spyro-PSX2CTR-Builder"})
    with urllib.request.urlopen(req, timeout=60) as resp:
        zip_bytes = resp.read()

    SDK_DIR.parent.mkdir(parents=True, exist_ok=True)
    if SDK_DIR.exists():
        shutil.rmtree(SDK_DIR)

    with zipfile.ZipFile(io.BytesIO(zip_bytes)) as zf:
        top_dir = zf.namelist()[0].split("/")[0]
        zf.extractall(SDK_DIR.parent)
    extracted = SDK_DIR.parent / top_dir
    extracted.rename(SDK_DIR)

    if not (SDK_DIR / "platform" / "3ds" / "core.mk").exists():
        raise RuntimeError("Failed to populate external/PSX2CTR SDK.")
    log("  PSX2CTR SDK ready.")


def build_env() -> dict:
    env = os.environ.copy()
    if sys.platform == "win32":
        dkp = Path(env.get("DEVKITPRO", "C:/devkitPro"))
        if not dkp.is_dir() and Path("C:/devkitPro").is_dir():
            dkp = Path("C:/devkitPro")
        extra = [
            str(dkp / "msys2" / "usr" / "bin"),
            str(dkp / "devkitARM" / "bin"),
            str(dkp / "tools" / "bin"),
        ]
        existing = [p for p in extra if Path(p).is_dir()]
        if existing:
            env["PATH"] = os.pathsep.join(existing) + os.pathsep + env.get("PATH", "")
    return env


def check_toolchain(env: dict) -> str:
    gcc = shutil.which("arm-none-eabi-gcc", path=env.get("PATH"))
    make_bin = shutil.which("make", path=env.get("PATH"))
    if not gcc or not make_bin:
        raise RuntimeError(
            "devkitARM / make not found!\n"
            "Install devkitPro (dkp-pacman -S 3ds-dev) from https://devkitpro.org/\n"
            "OR use the zero-install Docker builder (build-docker.bat / ./build-docker.sh)."
        )
    return make_bin


def download_file(url: str, dst: Path) -> bool:
    try:
        dst.parent.mkdir(parents=True, exist_ok=True)
        req = urllib.request.Request(url, headers={"User-Agent": "Spyro-PSX2CTR-Builder"})
        with urllib.request.urlopen(req, timeout=60) as resp, dst.open("wb") as out:
            shutil.copyfileobj(resp, out)
        return True
    except Exception as e:
        log(f"  [WARN] Could not download {url}: {e}")
        return False


def main() -> int:
    parser = argparse.ArgumentParser(description="Build Spyro the Dragon (N3DS) game.p2c + hooks.p2c.")
    parser.add_argument("--disc", type=Path, default=None, help="Path to Spyro (SCUS-94228) .bin disc image")
    parser.add_argument("--sd", type=Path, default=None, help="Optional 3DS SD card root (e.g. E:\\) to copy output")
    parser.add_argument("--work-dir", type=Path, default=ROOT, help="Working directory for assets/src/build-3ds")
    parser.add_argument("--clean", action="store_true", help="Clean assets, lifted C, and build-3ds before building")
    parser.add_argument("--fetch-runner", action="store_true", help="Also download latest PSX2CTR runner.cia & runner.3dsx")
    parser.add_argument("--jobs", "-j", type=int, default=os.cpu_count() or 4, help="Parallel compile jobs")
    args = parser.parse_args()

    work = args.work_dir.expanduser().resolve()
    assets_dir = work / "assets"
    recomp_dir = work / "src" / "recomp"
    ovl_assets = assets_dir / "overlays"
    ovl_recomp = recomp_dir / "overlays"
    build_dir = work / "build-3ds"

    try:
        ensure_psx2ctr_sdk()
        env = build_env()
        make_bin = check_toolchain(env)
        disc_path = find_spyro_disc(args.disc)
    except Exception as e:
        log(f"\n[ERROR] {e}")
        return 1

    log(f"=== Spyro the Dragon (N3DS) PSX2CTR Builder ===")
    log(f"  Disc      : {disc_path}")
    log(f"  Work dir  : {work}")
    log(f"  Jobs      : {args.jobs}")

    if args.clean:
        log("\n[Clean] Removing previous assets/, src/recomp/, and build-3ds/...")
        for p in (assets_dir, recomp_dir, build_dir):
            if p.exists():
                shutil.rmtree(p)

    py = sys.executable

    try:
        exe_path = assets_dir / "SCUS_942.28"
        if not exe_path.exists():
            log("\n[1/5] Extracting SCUS_942.28 from disc image...")
            run_step([py, str(SDK_DIR / "tools" / "extract_psx_iso.py"),
                      "--bin", str(disc_path), "--out", str(assets_dir)], env=env)
        else:
            log("\n[1/5] SCUS_942.28 already extracted (use --clean to re-extract).")

        if not ovl_assets.exists() or not any(ovl_assets.glob("*.bin")):
            log("\n[2/5] Extracting Spyro WAD level overlays...")
            run_step([py, str(ROOT / "tools" / "extract_spyro_overlays.py"),
                      "--bin", str(disc_path), "--out", str(ovl_assets)], env=env)
        else:
            log("\n[2/5] WAD overlays already extracted.")

        if not recomp_dir.exists() or not any(recomp_dir.glob("recomp_*.c")):
            log("\n[3/5] Lifting SCUS_942.28 and WAD overlays to C...")
            run_step([py, str(SDK_DIR / "tools" / "lift_ps1.py"),
                      "--config", str(ROOT / "game_config.json"),
                      "--exe", str(exe_path), "--out", str(recomp_dir)], env=env)
            run_step([py, str(SDK_DIR / "tools" / "lift_overlays.py"),
                      "--config", str(ROOT / "game_config.json"),
                      "--overlays-dir", str(ovl_assets), "--out", str(ovl_recomp)], env=env)
            log("\n[4/5] Applying Hor+ 5:3 widescreen frustum patches...")
            run_step([py, str(ROOT / "tools" / "patch_spyro_widescreen.py"),
                      "--recomp-dir", str(recomp_dir)], env=env)
        else:
            log("\n[3-4/5] Lifted C sources already present (use --clean to re-lift).")

        log("\n[5/5] Compiling game.p2c and hooks.p2c...")
        common_make = [
            make_bin, f"-j{args.jobs}",
            f"TESTING_DIR={work.as_posix()}",
            f"PYTHON={Path(py).as_posix()}",
        ]
        run_step(common_make + ["BUILD_MODE=payload"], env=env)
        run_step(common_make + ["BUILD_MODE=hooks"], env=env)

        sd_stage = build_dir / "sdmc" / "psx2ctr" / "spyro"
        game_p2c = sd_stage / "game.p2c"
        hooks_p2c = sd_stage / "hooks.p2c"

        runner_cia = build_dir / "runner.cia"
        runner_3dsx = build_dir / "runner.3dsx"
        if args.fetch_runner or args.sd is not None:
            log("\n[Runner] Downloading latest PSX2CTR Universal Runner (.cia & .3dsx)...")
            download_file(f"{RUNNER_RELEASE_BASE}/runner.cia", runner_cia)
            download_file(f"{RUNNER_RELEASE_BASE}/runner.3dsx", runner_3dsx)
            if runner_cia.exists():
                (build_dir / "sdmc" / "cias").mkdir(parents=True, exist_ok=True)
                shutil.copy2(runner_cia, build_dir / "sdmc" / "cias" / "PSX2CTR_runner.cia")
            if runner_3dsx.exists():
                (build_dir / "sdmc" / "3ds").mkdir(parents=True, exist_ok=True)
                shutil.copy2(runner_3dsx, build_dir / "sdmc" / "3ds" / "PSX2CTR.3dsx")

        if args.sd is not None:
            sd_root = args.sd.expanduser().resolve()
            if not sd_root.exists():
                raise FileNotFoundError(f"SD card path does not exist: {sd_root}")
            dst_spyro = sd_root / "psx2ctr" / "spyro"
            dst_spyro.mkdir(parents=True, exist_ok=True)
            log(f"\n[SD Copy] Copying files to {sd_root} ...")
            shutil.copy2(game_p2c, dst_spyro / "game.p2c")
            shutil.copy2(hooks_p2c, dst_spyro / "hooks.p2c")
            dst_disc = dst_spyro / "disc1.bin"
            if not dst_disc.exists():
                log("  Copying disc1.bin (this may take a minute)...")
                shutil.copy2(disc_path, dst_disc)
            if runner_cia.exists():
                (sd_root / "cias").mkdir(parents=True, exist_ok=True)
                shutil.copy2(runner_cia, sd_root / "cias" / "PSX2CTR_runner.cia")
            if runner_3dsx.exists():
                (sd_root / "3ds").mkdir(parents=True, exist_ok=True)
                shutil.copy2(runner_3dsx, sd_root / "3ds" / "PSX2CTR.3dsx")
            log("  SD card copy complete!")

        log("\n============================================================")
        log("BUILD COMPLETE!")
        log(f"  game.p2c  : {game_p2c} ({game_p2c.stat().st_size / (1024*1024):.2f} MB)")
        log(f"  hooks.p2c : {hooks_p2c} ({hooks_p2c.stat().st_size / 1024:.1f} KB)")
        if runner_cia.exists():
            log(f"  runner.cia: {runner_cia} (install via FBI on New 3DS)")
        if runner_3dsx.exists():
            log(f"  runner.3dsx: {runner_3dsx} (or copy to sdmc:/3ds/PSX2CTR.3dsx)")
        log("\nSD card layout:")
        log("  sdmc:/psx2ctr/spyro/game.p2c")
        log("  sdmc:/psx2ctr/spyro/hooks.p2c")
        log("  sdmc:/psx2ctr/spyro/disc1.bin")
        log("============================================================")
        return 0
    except Exception as e:
        log(f"\n[ERROR] {e}")
        return 1


if __name__ == "__main__":
    sys.exit(main())

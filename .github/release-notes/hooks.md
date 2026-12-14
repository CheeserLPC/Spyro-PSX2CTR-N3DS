# Spyro the Dragon — New 3DS Port (`v__VERSION__`)

This update to the native New Nintendo 3DS static recompilation of *Spyro the Dragon* (**USA, `SCUS-94228`**) adds **hardware stereoscopic 3D**, an in-game **OPTIONS** tab, a 60 FPS toggle, and a cutscene-audio fix — all delivered as an open-source `hooks.p2c` update. Your existing `game.p2c` does **not** need to be rebuilt.

> **Note:** No copyrighted game assets, disc images, or lifted `game.p2c` binaries are included. The `runner.cia`, `runner.3dsx`, and `hooks.p2c` below are 100% open-source MIT software. You build `game.p2c` once on PC from your own legally obtained MODE2/2352 `.bin` dump of *Spyro the Dragon* (`SCUS-94228`), and receive all future Runner and Spyro hook updates over Wi-Fi on your New 3DS.

> **Looking for Old 3DS / 2DS?** This release targets **New Nintendo 3DS / New 2DS XL + Luma3DS**. A separate monolithic Old 3DS branch (Work in Progress / Pre-Alpha, without OTA) lives at [Spyro-PSX2CTR-O3DS](https://github.com/CheeserLPC/Spyro-PSX2CTR-O3DS).

---

## What's Included in This Release

- **`hooks.p2c` *(~36 KB, MIT)*:** Updated Spyro hooks with hardware stereoscopic 3D, OPTIONS tab, 60 FPS toggle, opt-in Tracker/Atlas, and the SPU cutscene-voice fix. Copy to `sdmc:/psx2ctr/spyro/hooks.p2c` **or** update on-device via `[Y] -> [X]`.
- **`runner.cia` *(Recommended — 178 MB Mode + In-App OTA Self-Update, ABI v1.2)*:** The PSX2CTR Universal Runner CIA. Install via FBI. Required for the new stereoscopic-3D features.
- **`runner.3dsx` *(Homebrew Launcher — 124 MB Mode, ABI v1.2)*:** Copy to `sdmc:/3ds/PSX2CTR.3dsx` if launching from the Homebrew Launcher.
- **`manifest.json` & `manifest.sig`:** Cryptographically signed (**RFC 8032 Ed25519** + **SHA-256**) OTA metadata (minimum runner `v__VERSION__`).
- **`runner_cia_qr.png`:** QR code for one-shot FBI remote install over Wi-Fi.

> **Important:** This `hooks.p2c` targets **ABI v1.2** (`pal_get_3d_slider`). Install the bundled **`runner.cia` / `runner.3dsx`** below (or update the Runner in-app) with this hooks update; older runners (ABI v1.1) cannot drive the stereoscopic-3D slider.

---

## Highlights

- **800px Wide 2D Mode (`enable_800px_2d`):** Automatically renders at native `800×240` when the 3D slider is off for extra-crisp text, HUD, and polygon edges (and seamlessly switches to `400×240` Stereoscopic 3D when the slider is raised).
- **Hardware Stereoscopic 3D:**
  - Full stereo rendering with a right-eye presentation pass, so the world gains real depth on the New 3DS top screen.
  - **GTE depth-cache fallback** keeps 3D correct where per-vertex transforms would otherwise be reused incorrectly.
  - **2D-in-3D:** HUD, menus, and flat elements stay properly layered.
  - Depth tracks the **physical 3D slider** through ABI v1.2 (`pal_get_3d_slider`).
- **New OPTIONS Tab:** In-game bottom-screen options for 60 FPS interpolation, 3D, Tracker/Atlas, and more. Settings are saved to `sdmc:/psx2ctr/spyro/spyro_opts.cfg`.
- **60 FPS Interpolation (On by Default):** Smooth 60 Hz rendering from the 30 Hz simulation; toggle in OPTIONS.
- **Live Level Tracker & Quick-Access Atlas — Now Opt-In:** Off by default for zero per-frame overhead; enable in OPTIONS when you want the bottom-screen tracker/atlas.
- **Cutscene Audio Fix (SPU KON/KOFF):** Key-on now correctly wins over key-off in the same SPU register write cycle, so narration/voice (voice 0) is no longer silenced during intro/cutscene playback.
- **Retained:** Build `game.p2c` once and update over the air; Hor+ 5:3 widescreen; PICA200 rendering; 44.1 kHz `ndsp` audio with SPU reverb and CD-XA; DualShock; dual Memory Cards; Spyro-styled bottom-screen UI.

---

## Upgrading From `v0.1.0-beta`

You do **not** need to rebuild `game.p2c`. Either:

- Copy the new `hooks.p2c` to `sdmc:/psx2ctr/spyro/hooks.p2c`, or
- On your New 3DS: Game Picker -> `[Y]` -> `[X]` to fetch the signed hooks update over Wi-Fi.

Then install/update the bundled **ABI v1.2 Runner** (`[A]` in the updater, or the QR code below).

---

## How to Build `game.p2c` (First Time Install — Choose Any of the 3 Easy Options)

> **New to this?** Follow the **[Step-by-Step Beginner's Install Guide (INSTALL.md)](https://github.com/CheeserLPC/Spyro-PSX2CTR-N3DS/blob/main/INSTALL.md)** — it walks through everything in plain English (including what to do after installing Docker Desktop and how to copy files to your New 3DS SD card).

If this is your first time installing, you must build `game.p2c` **once** on a PC from your own disc (you cannot build it directly on the 3DS). First, download and extract the **Source code (zip)** below *(no `git` needed—`build.py` automatically fetches the `PSX2CTR` SDK if the submodule folder is empty!)*, and have your legally obtained *Spyro the Dragon* (`SCUS-94228`) MODE2/2352 `.bin` disc dump ready.

### Option 1: Docker Build *(Easiest — Zero Toolchain Setup)*
Best if you don't want to install compilers or devkitPro—only [Docker Desktop](https://www.docker.com/products/docker-desktop/) (or Docker Engine on Linux) is needed.

1. **Open Docker Desktop** and wait until it says **Engine running**.
2. Put your Spyro `.bin` inside the `discs/` folder in the extracted project folder (`build-docker.bat` will also create `discs/` for you if it doesn't exist).
3. Run the Docker builder:
   - **Windows:** Double-click `build-docker.bat` *(also offers to copy everything directly to your 3DS SD card when finished!)*
   - **Linux / macOS:** Run `./build-docker.sh`
4. Your finished `game.p2c`, `hooks.p2c`, `PSX2CTR_runner.cia`, and `PSX2CTR.3dsx` will be staged in `build-3ds/sdmc/`.

### Option 2: Graphical Builder *(Point & Click)*
Best if you already have [devkitPro](https://devkitpro.org/) (`dkp-pacman -S 3ds-dev`) and Python 3.10+ installed and prefer a simple window with file pickers.

1. Launch the GUI:
   - **Windows:** Double-click `build-gui.bat`
   - **Linux / macOS:** Run `python3 tools/build_gui.py`
2. Browse for your **Spyro `.bin`** (and optionally your **3DS SD card drive** to auto-copy `game.p2c`, `hooks.p2c`, `disc1.bin`, and the latest `runner.cia`/`runner.3dsx` when finished).
3. Click **Build Spyro for New 3DS**.

### Option 3: One-Command CLI
Best for developers or power users with [devkitPro](https://devkitpro.org/) (`dkp-pacman -S 3ds-dev`) and Python 3.10+ installed.

1. Drop your Spyro `.bin` into `discs/` (or pass `--disc path/to/spyro.bin`).
2. Run:
   - **Windows:** `build.bat` *(or `python build.py --sd E:`)*
   - **Linux / macOS:** `./build.sh` *(or `python3 build.py --sd /media/3ds`)*

Useful flags: `--disc <path>`, `--sd <path>` (copy everything directly to your 3DS SD card), `--fetch-runner` (download latest `runner.cia`/`runner.3dsx`), `--clean` (full rebuild).

---

## Required Disc (`SCUS-94228`)

Your legally obtained **MODE2/2352** `.bin` dump of *Spyro the Dragon* (USA) should match these hashes:

| Field | Value |
| :--- | :--- |
| **Size** | `661,547,040` bytes |
| **CRC-32** | `d5e11056` |
| **MD5** | `387185f71cd0043fd75a19521dc75104` |
| **SHA-256** | `fc866b2a02e010a6658f8af2de28bb3001eb33513e5924af014e35643c6dee37` |

---

## Install `runner.cia` via FBI (QR Code)

Open **FBI** on your New 3DS -> **Remote Install** -> **Scan QR Code** and scan below to install the ABI v1.2 `runner.cia` directly:

![FBI QR Code for runner.cia](__BASE_URL__/runner_cia_qr.png)

---

## 3DS SD Card Setup

1. Install **`runner.cia`** via FBI *(or copy **`runner.3dsx`** to `sdmc:/3ds/PSX2CTR.3dsx`)*.
2. Place your files on your SD card as:

```text
sdmc:/psx2ctr/spyro/game.p2c    <- your user-built payload (once, on PC)
sdmc:/psx2ctr/spyro/hooks.p2c   <- download below (or pull via OTA: [Y] -> [X])
sdmc:/psx2ctr/spyro/disc1.bin   <- your legally dumped Spyro (SCUS-94228) MODE2/2352 .bin
```

Launch **PSX2CTR** on a **New Nintendo 3DS / New 3DS XL / New 2DS XL** (with **Luma3DS**) and enjoy!

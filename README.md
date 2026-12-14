# Spyro the Dragon — New 3DS Static Recompilation (`PSX2CTR`)

> **Status: Playable Split/OTA Beta (`N3DS`)** — A native static recompilation of the PlayStation 1 game *Spyro the Dragon* (**USA, `SCUS-94228`**) running on the **New Nintendo 3DS / New 2DS XL**, powered by the open-source [PSX2CTR](https://github.com/CheeserLPC/PSX2CTR) SDK. Built on PSX2CTR's **3-way split architecture**, you build your `game.p2c` payload **once** on PC from your own disc dump, and receive future runtime, graphics, audio, and Spyro hook improvements **over the air (OTA)** directly on your New 3DS.

**No copyrighted game assets, prebuilt game binaries, or lifted game C sources are included** in this repository—you must build `game.p2c` from your own *legally obtained* MODE2/2352 `.bin` disc dump of *Spyro the Dragon* (`SCUS-94228`).

> **Looking for Old 3DS / 2DS?** This repository is the **New 3DS split/OTA edition** (requires New 3DS / New 2DS XL + Luma3DS). A separate monolithic build without OTA updates for Original 3DS / 2DS is maintained separately in `Spyro-PSX2CTR-O3DS`.

> **New to this or confused by the setup?** Read the **[Step-by-Step Beginner's Install Guide](INSTALL.md)**! It explains everything in plain English (whether you need a PC, what to do after installing Docker Desktop, and how to copy files to your 3DS).

---

## Features

- **Native New 3DS Static Recompilation (804 MHz + L2 Cache):**
  - Lifts MIPS R3000A + GTE machine code from `SCUS_942.28` and all `WAD` level overlays directly to native ARM11 C11 with `PS1_INLINE_MEM` fast-paths, hot-overlay `-O2` tuning, and cross-overlay function deduplication.
  - Runs at full New 3DS clock speed (`osSetSpeedupEnable(true)`) with 178 MB extended application memory (`runner.cia`) or 124 MB (`runner.3dsx`).
- **60 FPS Interpolated Gameplay (30 Hz Simulation + 60 Hz Render):**
  - Smooth 60 FPS rendering driven by Spyro's `RenderFrame` (`0x8001ED5C`) load-time function detour inside `hooks.p2c`, with zero permanent patching of lifted game code required.
  - **Interpolation toggle:** Switch between interpolated **60 FPS** and the original **30 FPS** mode on the fly from the bottom-screen **`OPTIONS`** tab; the choice is saved automatically.
- **Universal Runner & 3-Way Legal Split (`game.p2c` + `hooks.p2c`):**
  - **Universal Runner (`runner.cia` / `runner.3dsx`):** 100% open-source MIT runtime + 3DS PAL with a built-in Game Picker scanning `sdmc:/psx2ctr/<game_id>/` (with 1-second cancellable auto-boot when a single game is present).
  - **User-Built Game Payload (`game.p2c`, ~9.1 MB):** Built once on PC from your disc. Dynamically mapped RX via Luma3DS `MEMOP_MAP` with direct-`BL` import patching and an unmapped boot-only PS-X EXE tail streamed directly into RAM at boot (0 bytes of permanent `.rodata` FCRAM wasted).
  - **Open-Source Game Hooks (`hooks.p2c`, ~36 KB):** Contains only MIT-licensed Spyro configuration, 60 FPS render detour, runtime-extracted Spyro memory-card yellow font & metallic silver border, bottom-screen `TRACKER` / `ATLAS` / `OPTIONS` tabs, and `vsync_poll_addrs`—updatable independently without ever rebuilding `game.p2c`.
  - **Runner ABI v1.2 (`get_3d_slider`):** `hooks.p2c` links against PSX2CTR's runner ABI **v1.2**, exposing the physical stereoscopic **3D slider** position (`pal_get_3d_slider`) to game hooks.
- **Cryptographic Over-the-Air (OTA) Updates Directly on New 3DS:**
  - Press **`Y`** (or tap the bottom screen) in the Game Picker to check for and install updates to **both** the Universal Runner (`.cia` self-install via `am:net` + automatic relaunch, or atomic `.3dsx` replace) and Spyro's `hooks.p2c`.
  - Protected end-to-end by **TLS 1.2/1.3** (`libcurl` + `mbedtls` with embedded minimal root CA bundle), **RFC 8032 Ed25519** detached manifest signatures (`manifest.json` + `manifest.sig`), and incremental **SHA-256** verification before any file is touched.
  - **Instant offline boot:** Wi-Fi / `socInit()` is never initialized at boot—only while inside the Updates menu—and is cleanly torn down before launching any game so zero FCRAM is wasted during gameplay.
- **Hor+ 5:3 Widescreen (`400×240`) & Frustum Widening:**
  - Expands horizontal 3D projection to native `400×240` (`widescreen_hor_plus`) and widens Spyro's GTE frustum culling (`tools/patch_spyro_widescreen.py`) to eliminate edge pop-in across realms.
- **Hardware-Accelerated PICA200 Rendering (`citro3d`):**
  - Translates PS1 `GP0`/`GP1` packets and DMA2 Ordering Tables into batched `citro3d` draws with 1 MB shadow VRAM, 4/8/15-bit texture & CLUT caching, 8×8 Morton swizzling, and ABR semi-transparency blending.
- **44.1 kHz `ndsp` Audio, SPU Reverb & CD-XA Streaming:**
  - 24-voice PS1 SPU ADPCM mixer with ADSR/ADSR2 envelopes, hardware-accurate SPU reverb, and Stewart Copeland's CD-XA soundtrack streaming via `ndsp`.
  - **PS1-accurate same-cycle `KON`/`KOFF` priority:** A key-on now wins over a key-off issued in the same sample cycle, matching real SPU behavior so one-shot voices and cutscene dialogue are no longer cut off (fixes the silent intro-cutscene narration).
- **Bottom-Screen Tabbed Overlay (`TRACKER` / `ATLAS` / `OPTIONS`):**
  - **Live Level Tracker tab:** Displays current level & Homeworld, color-coded **Sparx health** (Gold / Blue / Green / None), live **Gems (`X/Y` + remaining count)**, **Dragons**, **Dragon Eggs**, **Lives**, and a **Total Completion % (`0–120%`)** progress bar—redrawn only when values change for zero 60 FPS overhead.
  - **Quick-Access Atlas tab (read-only):** Browse all 6 Homeworlds and all 35 levels with per-level Gems, Dragons, and Eggs progress via touch without pausing the game.
  - **Off by default (opt-in):** The Tracker/Atlas overlay is disabled on first boot for zero polling overhead; enable or disable it anytime from the **`OPTIONS`** tab, and the choice is remembered across boots.
  - **`OPTIONS` tab:** Toggle **60 FPS interpolation** (on by default) and the **`TRACKER` / `ATLAS`** overlay (off by default); settings persist to `sdmc:/psx2ctr/spyro/spyro_opts.cfg`.
  - Styled with the **runtime-extracted Spyro 3D memory-card yellow font** (loaded directly from `disc1.bin`) and **metallic silver beveled border**, plus toggleable FPS counter (`L + R`).
- **DualShock Controls & Dual Memory Cards:**
  - Full analog Circle Pad + C-Stick + D-Pad + face/shoulder button mapping and dual 128 KB Memory Cards (`spyro_mc1.mcr` / `spyro_mc2.mcr`).
- **Hardware Stereoscopic 3D (`enable_stereo_3d`):**
  - Native dual-eye 3D rendering from a single PICA200 vertex-shader pass, using GTE per-vertex depth (`SZ`) to drive stereo disparity, with zero CPU overhead when the 3D slider is off.
  - Driven by the physical 3D slider through the ABI v1.2 `get_3d_slider` import; 2D HUD, menu boxes, and dialogue frames stay locked on the screen plane while gameplay and 3D cutscenes render in full depth.

---

## Controls

| New 3DS Input | PS1 Equivalent |
| :--- | :--- |
| **Circle Pad** | Left Analog Stick |
| **C-Stick** | Right Analog Stick |
| **D-Pad** | D-Pad |
| **A / B / X / Y** | Circle / Cross / Triangle / Square |
| **L / R** | L1 / R1 |
| **ZL / ZR** | L2 / R2 |
| **START / SELECT** | START / SELECT |
| **L + R** *(press together)* | Toggle bottom-screen FPS counter |
| **Touch Bottom Screen** *(in-game)* | Switch `TRACKER` / `ATLAS` / `OPTIONS` tabs & browse all 6 Homeworlds |
| **Touch `OPTIONS` tab** *(in-game)* | Toggle 60 FPS interpolation & the Tracker/Atlas overlay |
| **Y / Tap Bottom Screen** *(in Game Picker)* | Open OTA Updater (Runner & `hooks.p2c`) |

---

## Quick Setup Overview (PC One-Time Build -> 3DS)

You **must build `game.p2c` once on a PC** (Windows, Mac, or Linux) from your own Spyro disc—you cannot build it directly on the 3DS. Once it's on your SD card, you never need the PC again; future updates are downloaded directly on your New 3DS over Wi-Fi.

### Required Disc (`SCUS-94228`)

You need a **New Nintendo 3DS / New 2DS XL** running **Luma3DS** and your own **MODE2/2352** `.bin` dump of *Spyro the Dragon* (USA, `SCUS-94228`) matching these Redump verification hashes:

| Field | Value |
| :--- | :--- |
| **Title / Serial** | *Spyro the Dragon* (USA) — `SCUS-94228` |
| **Size** | `661,547,040` bytes |
| **CRC-32** | `d5e11056` |
| **MD5** | `387185f71cd0043fd75a19521dc75104` |
| **SHA-256** | `fc866b2a02e010a6658f8af2de28bb3001eb33513e5924af014e35643c6dee37` |

---

## Step 1: Build `game.p2c` on PC (3 Options — One-Time Setup)

Choose whichever option is easiest for you (even if you downloaded GitHub's **Source code (zip)** without git, `build.py` automatically fetches the `PSX2CTR` SDK for you!).

### Option 1: Docker Build *(Easiest — Zero Toolchain Setup)*
No devkitPro, Python, or compiler installation required—only [Docker Desktop](https://www.docker.com/products/docker-desktop/) (or Docker Engine on Linux). *(See [INSTALL.md](INSTALL.md) for a full walkthrough.)*

1. **Open Docker Desktop** and wait until it says **Engine running**.
2. Put your Spyro `.bin` inside the `discs/` folder in the project root (if `discs/` doesn't exist yet, `build-docker.bat` will create it for you).
3. Run the Docker wrapper:
   - **Windows:** Double-click `build-docker.bat` *(also offers to copy everything directly to your 3DS SD card when finished!)*
   - **Linux / macOS:** Run `./build-docker.sh`
4. Your finished `game.p2c`, `hooks.p2c`, `PSX2CTR_runner.cia`, and `PSX2CTR.3dsx` are staged in `build-3ds/sdmc/`.

### Option 2: Graphical Builder *(Point & Click)*
Requires [devkitPro](https://devkitpro.org/) (`dkp-pacman -S 3ds-dev`) and Python 3.10+.

- **Windows:** Double-click `build-gui.bat`
- **Linux / macOS:** Run `python3 tools/build_gui.py`

Browse for your Spyro `.bin` (and optionally your **3DS SD card drive** to auto-copy `game.p2c`, `hooks.p2c`, `disc1.bin`, and the latest `runner.cia`/`runner.3dsx`), then click **Build Spyro for New 3DS**.

### Option 3: One-Command CLI
Requires [devkitPro](https://devkitpro.org/) (`dkp-pacman -S 3ds-dev`) and Python 3.10+.

1. Drop your Spyro `.bin` into `discs/` (or pass `--disc path/to/spyro.bin`).
2. Run:
   - **Windows:** `build.bat` *(or `python build.py --sd E:`)*
   - **Linux / macOS:** `./build.sh` *(or `python3 build.py --sd /media/3ds`)*

Useful flags for `build.py`:
- `--disc path/to/spyro.bin` — specify disc image explicitly
- `--sd E:` — automatically copy `game.p2c`, `hooks.p2c`, `disc1.bin`, `runner.cia`, and `runner.3dsx` to your 3DS SD card
- `--fetch-runner` — download the latest `runner.cia` and `runner.3dsx` from `PSX2CTR` Releases
- `--clean` — re-extract, re-lift, and clean rebuild from scratch

---

## Step 2: Copy to Your 3DS SD Card & Install

If you didn't use the automatic SD card copy in `build-docker.bat` or `build.py --sd`, copy the contents of `build-3ds/sdmc/` to the root of your 3DS SD card and copy your Spyro `.bin` as `disc1.bin`:

```text
sdmc:/cias/PSX2CTR_runner.cia    <- install via FBI on your New 3DS (178 MB mode + OTA self-update)
sdmc:/3ds/PSX2CTR.3dsx           <- optional, only if using Homebrew Launcher (124 MB mode)
sdmc:/psx2ctr/spyro/game.p2c     <- built once on PC from your disc
sdmc:/psx2ctr/spyro/hooks.p2c    <- open-source hooks (built locally or fetched via OTA)
sdmc:/psx2ctr/spyro/disc1.bin    <- your legally dumped Spyro (SCUS-94228) MODE2/2352 .bin
```

1. **Install `PSX2CTR_runner.cia`** via **FBI** on your New 3DS (`SD` -> `cias` -> `PSX2CTR_runner.cia` -> **Install and delete CIA**), or launch `PSX2CTR.3dsx` from the Homebrew Launcher.
2. Launch **PSX2CTR** from your HOME Menu!

Memory Card saves are created automatically at `sdmc:/psx2ctr/spyro/spyro_mc1.mcr` and `sdmc:/psx2ctr/spyro/spyro_mc2.mcr`.

---

## Over-the-Air (OTA) Updates

Once `game.p2c` is on your SD card, you **never need to rebuild `game.p2c`** when new Runner or Spyro hook updates are released:

1. Launch **PSX2CTR** on your New 3DS and press **`Y`** (or tap the bottom screen) before auto-boot finishes.
2. Press **`A`** to update the **Universal Runner** (`CheeserLPC/PSX2CTR`), or **`X`** to update **Spyro's `hooks.p2c`** (`CheeserLPC/Spyro-PSX2CTR-N3DS`).
3. Every manifest is verified with the baked-in **Ed25519** public key and every downloaded binary is verified with **SHA-256** before installation. Previous `hooks.p2c` / `.3dsx` files are backed up to `.bak` automatically.

---

## Credits

- **PSX2CTR SDK, MIPS Lifter, Runtime, 3DS PAL, OTA System & Spyro Port:** [CheeserLPC](https://github.com/CheeserLPC)

---

## Licenses

- **Original Game:** *Spyro the Dragon* © 1998 Insomniac Games / Sony Computer Entertainment America. No original game assets, disc images, PS-X executables, or lifted game code are distributed in this repository.
- **Spyro Hooks, Patchers & Build Configuration (`spyro_game_hooks.c`, `tools/`, `Makefile`):** Licensed under the **MIT License** ([LICENSE](LICENSE)) by CheeserLPC.
- **PSX2CTR SDK (`external/PSX2CTR`):** Licensed under the **MIT License** ([external/PSX2CTR/LICENSE](external/PSX2CTR/LICENSE)).

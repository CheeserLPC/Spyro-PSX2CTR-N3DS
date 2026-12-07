# Spyro the Dragon (PS1 -> New 3DS) Makefile using PSX2CTR submodule
# Keeps copyrighted assets, lifted C sources, and build outputs in TESTING_DIR.
TESTING_DIR ?= ../Spyro-PSX2CTR-Testing
SDK_DIR     ?= external/PSX2CTR
TARGET_NAME := spyro
APP_TITLE       := Spyro the Dragon
APP_DESCRIPTION := A PSX2CTR Spyro Static Recompilation
APP_AUTHOR      := CheeserLPC
BUILD_DIR   ?= $(TESTING_DIR)/build-3ds
GAME_HOOKS  := spyro_game_hooks.c
RECOMP_DIR  ?= $(TESTING_DIR)/src/recomp
OVL_DIR     ?= $(TESTING_DIR)/src/recomp/overlays
HOT_OVERLAYS := ovl_wad_002 ovl_wad_009
FAST_R32_UNITS := recomp_01 recomp_06
EXE_SRC     ?= $(TESTING_DIR)/assets/SCUS_942.28

include $(SDK_DIR)/platform/3ds/core.mk

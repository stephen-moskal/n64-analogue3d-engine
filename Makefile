# SMozN64 Engine
#
#   make                  debug build   -> engine-debug.z64  (asserts, RDP validator, profiler)
#   make BUILD=release    release build -> engine.z64        (debug code compiled out)
#   make GAME=examples/minimal   another game on the same engine: the minimal example
#                         -> minimal-debug.z64 / minimal.z64 (own build dir:
#                         build/games/minimal; docs/GETTING_STARTED.md)
#
# The demo game's boot modes (they set ENGINE_* defines its src/main.c reads):
#   make BENCH=1          debug build that boots straight into the full benchmark
#                         -> engine-debug-bench.z64 (own build dir: build/debug-bench)
#   make BENCH=1 BENCH_KIND=AUDIO   ... into one benchmark kind instead of All
#   make BENCH=1 BENCH_KIND="ALL MESH"   ... into several, one after another (ALL,MESH works too)
#   make BENCH=1 BENCH_VALIDATOR=1  ... with the RDP validator on (Debug > RDP Check)
#   make BENCH=1 BENCH_RDPLOG=1     ... capturing one frame of RDP commands per step
#   make BENCH=1 BENCH_SHOTS=1      ... sending one picture per step to the PC (SC64; debug/remote.h)
#   make TOUR=1           debug build that walks the demo through a scripted screenshot
#                         tour -> engine-debug-tour.z64 (build/debug-tour; docs/DEBUGGING.md)
#   make SHOWCASE=1       debug build that boots into the Showcase and runs its measured
#                         tour once -> engine-debug-showcase.z64 (build/debug-showcase;
#                         docs/SHOWCASE.md)
#
# Engine measurement builds (any game):
#   make LAYOUT_PAD=448   moves every function and static variable that is not pinned
#                         by 448 bytes: a layout-stability test (docs/HARDWARE.md, D34, D35)
#   make HEAP_PAD=N       moves every heap block (framebuffers, command buffers) by N bytes
#                         of RDRAM: a placement test (D37)
#
# Via the Docker toolchain: `libdragon make` / `libdragon make BUILD=release`.

BUILD ?= debug
ifeq ($(filter $(BUILD),debug release),)
$(error BUILD must be 'debug' or 'release' (got '$(BUILD)'))
endif

# BENCH=1 boots straight into a benchmark run (unattended capture): All, or
# the kinds named by BENCH_KIND (BenchKind names without BENCH_, e.g. AUDIO),
# separated by spaces or commas: a playlist, run one after another after one
# reset (src/main.c). It builds into its own directory and ROM, so the normal
# build is untouched.
BENCH_SUFFIX := $(if $(filter 1,$(BENCH)),-bench,)
BENCH_KIND ?= ALL
BENCH_VALIDATOR ?= 0
BENCH_RDPLOG ?= 0
BENCH_SHOTS ?= 0
comma := ,
empty :=
space := $(empty) $(empty)
BENCH_KINDS := $(strip $(subst $(comma),$(space),$(BENCH_KIND)))

# TOUR=1: the demo walks through a fixed list of states on a timer (options,
# the Start menu, overlay pages, the dialog, a benchmark) for screenshots
# without a controller (src/scenes/demo_tour.c). Own directory and ROM too.
TOUR_SUFFIX := $(if $(filter 1,$(TOUR)),-tour,)
# SHOWCASE=1: boots into the Showcase scene, whose tour measures each of its
# views (SHOW rows) and sends a picture of it (src/scenes/showcase_scene.c).
# Own directory and ROM too.
SHOWCASE_SUFFIX := $(if $(filter 1,$(SHOWCASE)),-showcase,)
VARIANT_SUFFIX := $(BENCH_SUFFIX)$(TOUR_SUFFIX)$(SHOWCASE_SUFFIX)

SOURCE_DIR = src

# ---- The game -------------------------------------------------------------
# The engine is every src/*/ directory but src/scenes/; a build links it with
# one game, chosen by GAME (docs/GETTING_STARTED.md, "Start your own game"):
#   GAME=demo (the default)  the demo game: src/main.c, src/scenes/ and assets/,
#                            its settings in src/scenes/game.mk; built in
#                            build/<variant>/ into engine-debug.z64 / engine.z64
#   GAME=<dir>               a game in a directory of its own inside the
#                            repository (examples/minimal): its .c files (one
#                            subdirectory level deep too), its <dir>/assets/
#                            folder and an optional <dir>/game.mk; built in
#                            build/games/<name>/<variant>/ into <name>-debug.z64
#                            / <name>.z64, <name> being the directory's last part
#                            (letters, digits, '_' and '-'; the directory's path:
#                            those and '/' and '.')
# A game.mk may set (with ?=, so the command line wins):
#   GAME_TITLE         the ROM header's title: at most 20 characters (n64tool cuts
#                      a longer one, with a warning), no " ` or \ (they would end
#                      the shell's quoting)
#   GAME_ROM           the ROMs' base name (letters, digits, '_', '-'; not the demo's
#                      engine or engine-...)
#   GAME_SAVETYPE      the cart's save type (none, eeprom4k, sram256k, ...: libdragon's n64.mk)
#   GAME_SRCS          the game's C files, all inside <dir> (default: <dir>/*.c and
#                      <dir>/*/*.c), none in a subdirectory named like an engine
#                      directory (render/, scene/, ...: the cache-layout scripts
#                      select objects by such paths)
#   GAME_ASSETS        the folder its assets are converted from (default: <dir>/assets)
#   GAME_DEBUG_ASSETS  files built under $(DEBUG_FS)/ by rules of its own and packed
#                      into its debug ROMs only (the demo: its benchmark's extra data)
GAME ?= demo
game_error = $(error GAME=$(GAME): $(1))
ifeq ($(strip $(GAME)),)
$(error GAME is empty: GAME=demo (the default) or GAME=<a game's directory>)
endif
ifneq ($(word 2,$(GAME))$(findstring ',$(GAME))$(findstring ",$(GAME)),)
$(call game_error,a game's path has no spaces or quotes)
endif
ifeq ($(GAME),demo)
GAME_DIR   := $(SOURCE_DIR)/scenes
GAME_NAME  := demo
GAME_BUILD := build
else
# The directory relative to the repository, without ./ parts or trailing
# slashes (abspath normalises them); an absolute result is outside it
GAME_DIR   := $(patsubst $(CURDIR)/%,%,$(abspath $(GAME)))
GAME_NAME  := $(notdir $(GAME_DIR))
GAME_BUILD := build/games/$(GAME_NAME)
ifneq ($(filter /%,$(GAME_DIR)),)
$(call game_error,not a directory inside the repository (the build container sees the repository only))
endif
ifneq ($(filter src build filesystem assets libdragon tools tests docs,$(firstword $(subst /, ,$(GAME_DIR)))),)
$(call game_error,$(GAME_DIR) is the engine's$(comma) the demo's or the build's: a game lives in a directory of its own (the demo is GAME=demo))
endif
ifeq ($(wildcard $(GAME_DIR)/.),)
$(call game_error,no such directory)
endif
ifneq ($(shell printf '%s' '$(GAME_DIR)' | grep -Eq '^[A-Za-z0-9_./-]+$$' && printf '%s' '$(GAME_NAME)' | grep -Eq '^[A-Za-z0-9][A-Za-z0-9_-]*$$' && echo ok),ok)
$(call game_error,a game's directory is named with letters$(comma) digits$(comma) '_' and '-' (its path may add '/' and '.'))
endif
endif

BUILD_DIR = $(GAME_BUILD)/$(BUILD)$(VARIANT_SUFFIX)

# Two game directories with the same last part would share build/games/<name>/
# (its converted assets: one game's would ship in the other's ROM). The folder
# remembers whose it is (written below, once every check has passed)
ifneq ($(GAME),demo)
GAME_PATH_STAMP := $(GAME_BUILD)/game.path
ifneq ($(wildcard $(GAME_PATH_STAMP)),)
ifneq ($(file <$(GAME_PATH_STAMP)),$(GAME_DIR))
$(call game_error,$(GAME_BUILD)/ belongs to the game in $(file <$(GAME_PATH_STAMP)): two game directories may not share a last name ($(GAME_NAME)))
endif
endif
endif

# libdragon APIs still marked "preview" are allowed, but each use warns, so
# the engine's dependence on unstable API stays visible (0 = error, 2 = silent).
LIBDRAGON_PREVIEW = 1

include $(N64_INST)/include/n64.mk

# Debug-only data, built under $(DEBUG_FS)/ instead of the game's asset
# output: a debug ROM packs a staging copy of the asset output plus these
# files (GAME_DEBUG_ASSETS), a release ROM packs the asset output alone
DEBUG_FS  := $(BUILD_DIR)/fs-debug
DFS_STAGE := $(BUILD_DIR)/fs-stage

# The game's settings, then the defaults for what it leaves unset. Where its
# converted assets go: the demo's into filesystem/ (as always), another
# game's into build/games/<name>/filesystem/, shared by its variants; that
# folder is the root of the game's ROM filesystem (rom:/)
ifeq ($(GAME),demo)
include $(GAME_DIR)/game.mk
GAME_FS := filesystem
else
-include $(GAME_DIR)/game.mk
GAME_FS := $(GAME_BUILD)/filesystem
N64_MKDFS_ROOT := $(GAME_FS)
endif
GAME_TITLE        ?= $(GAME_NAME)
GAME_ROM          ?= $(GAME_NAME)
GAME_SAVETYPE     ?= none
GAME_SRCS         ?= $(wildcard $(GAME_DIR)/*.c $(GAME_DIR)/*/*.c)
GAME_ASSETS       ?= $(GAME_DIR)/assets
GAME_DEBUG_ASSETS ?=

# What a game's settings may hold (the demo's are known good)
ifneq ($(findstring ",$(GAME_TITLE))$(findstring `,$(GAME_TITLE))$(findstring \,$(GAME_TITLE)),)
$(error GAME_TITLE '$(GAME_TITLE)': no double quote, backquote or backslash (the title is passed to n64tool in double quotes))
endif
ifneq ($(GAME),demo)
ifneq ($(word 2,$(GAME_ROM))$(findstring ',$(GAME_ROM))$(findstring ",$(GAME_ROM)),)
$(error GAME_ROM '$(GAME_ROM)': letters, digits, '_' and '-' only)
endif
ifneq ($(shell printf '%s' '$(GAME_ROM)' | grep -Eq '^[A-Za-z0-9][A-Za-z0-9_-]*$$' && echo ok),ok)
$(error GAME_ROM '$(GAME_ROM)': letters, digits, '_' and '-' only)
endif
ifneq ($(filter engine engine-%,$(GAME_ROM)),)
$(error GAME_ROM '$(GAME_ROM)': engine and engine-... are the demo's ROM names (set GAME_ROM in $(GAME_DIR)/game.mk))
endif
ifneq ($(filter-out $(GAME_DIR)/%,$(GAME_SRCS)),)
$(error GAME_SRCS: $(filter-out $(GAME_DIR)/%,$(GAME_SRCS)) outside $(GAME_DIR)/: a game's sources live in its directory)
endif
# The cache-layout scripts select objects by the end of their path
# (*render/mesh.o, *scenes/demo_scene.o): a game file under a directory named
# like the engine's would be placed as the engine's
game_subdirs := $(sort $(foreach s,$(GAME_SRCS:$(GAME_DIR)/%=%),$(if $(findstring /,$(s)),$(firstword $(subst /, ,$(s))))))
ifneq ($(filter $(notdir $(wildcard $(SOURCE_DIR)/*)),$(game_subdirs)),)
$(error $(GAME_DIR)/$(firstword $(filter $(notdir $(wildcard $(SOURCE_DIR)/*)),$(game_subdirs)))/: a game's subdirectory may not be named like one of src/ (the cache-layout scripts would take its files for the engine's): rename it)
endif
# Every check passed: the game's build folder is this game's from now on
ifeq ($(wildcard $(GAME_PATH_STAMP)),)
$(shell mkdir -p $(GAME_BUILD))
$(file >$(GAME_PATH_STAMP),$(GAME_DIR))
endif
endif

ifeq ($(BUILD),release)
ROM_NAME = $(GAME_ROM)$(VARIANT_SUFFIX)
CFLAGS  += -DNDEBUG -DLIBDRAGON_PROFILE=0 -DENGINE_DEBUG=0 -DENGINE_PROFILE=0
else
ROM_NAME = $(GAME_ROM)-debug$(VARIANT_SUFFIX)
CFLAGS  += -DENGINE_DEBUG=1 -DENGINE_PROFILE=1
endif
CFLAGS  += -DENGINE_TOUR=$(if $(filter 1,$(TOUR)),1,0)
CFLAGS  += -DENGINE_SHOWCASE=$(if $(filter 1,$(SHOWCASE)),1,0)

N64_ROM_TITLE    = "$(GAME_TITLE)"
N64_ROM_SAVETYPE = $(GAME_SAVETYPE)

CFLAGS += -I$(SOURCE_DIR)

# Build options (make VAR=value):
#   SND_OPUS=1   links libdragon's Opus decoder (about 94 KB more RAM) so music
#                encoded with --wav-compress 3 plays (AUDIOCONV_MUSIC_FLAGS
#                below); the audio benchmark then measures Opus too
SND_OPUS ?= 0
CFLAGS += -DSND_ENABLE_OPUS=$(SND_OPUS)
#   LAYOUT_PAD=N adds N unused bytes (a multiple of 4) after the hot text and
#                after each pinned data group (src/engine/layout_pad.c), moving
#                all other code and static data: with the render path pinned
#                (hot_text.ld, hot_data.ld) nothing measured should change
LAYOUT_PAD ?= 0
#   LAYOUT_PAD_TEXT=N / LAYOUT_PAD_DATA=N move only the code or only the static data
#                (both default to LAYOUT_PAD): which of the two a timing follows (D37)
LAYOUT_PAD_TEXT ?= $(LAYOUT_PAD)
LAYOUT_PAD_DATA ?= $(LAYOUT_PAD)
#   LAYOUT_PAD_RODATA / _SBSS / _BSS=N: the three data pads on their own (default: LAYOUT_PAD_DATA)
LAYOUT_PAD_RODATA ?= $(LAYOUT_PAD_DATA)
LAYOUT_PAD_SBSS ?= $(LAYOUT_PAD_DATA)
LAYOUT_PAD_BSS ?= $(LAYOUT_PAD_DATA)
CFLAGS += -DENGINE_LAYOUT_PAD=$(LAYOUT_PAD) -DENGINE_LAYOUT_PAD_TEXT=$(LAYOUT_PAD_TEXT) -DENGINE_LAYOUT_PAD_RODATA=$(LAYOUT_PAD_RODATA) -DENGINE_LAYOUT_PAD_SBSS=$(LAYOUT_PAD_SBSS) -DENGINE_LAYOUT_PAD_BSS=$(LAYOUT_PAD_BSS)
#   HEAP_PAD=N   allocates N bytes first thing in engine_init, so every later
#                heap block (framebuffers, libdragon's command buffers) sits N
#                bytes further into RDRAM; code and static data do not move
HEAP_PAD ?= 0
CFLAGS += -DENGINE_HEAP_PAD=$(HEAP_PAD)
#   REMOTE_POLL=1  the remote module (debug/remote.h) watches the cart by polling once
#                per frame even where the cart interrupt works: identical code, for an
#                A/B of the two modes
REMOTE_POLL ?= 0
CFLAGS += -DENGINE_REMOTE_POLL=$(REMOTE_POLL)

# make does not track CFLAGS: the option values are kept in a stamp file,
# rewritten only when they change, that every object and the DFS depend on
BUILD_OPTIONS := SND_OPUS=$(SND_OPUS) LAYOUT_PAD=$(LAYOUT_PAD)/$(LAYOUT_PAD_TEXT)/$(LAYOUT_PAD_RODATA)/$(LAYOUT_PAD_SBSS)/$(LAYOUT_PAD_BSS) HEAP_PAD=$(HEAP_PAD) REMOTE_POLL=$(REMOTE_POLL)$(if $(filter 1,$(BENCH)), BENCH_KIND=$(BENCH_KINDS) BENCH_VALIDATOR=$(BENCH_VALIDATOR) BENCH_RDPLOG=$(BENCH_RDPLOG) BENCH_SHOTS=$(BENCH_SHOTS))
OPTIONS_STAMP := $(BUILD_DIR)/options.stamp
$(shell mkdir -p $(BUILD_DIR) && (echo '$(BUILD_OPTIONS)' | cmp -s - $(OPTIONS_STAMP) || echo '$(BUILD_OPTIONS)' > $(OPTIONS_STAMP)))
# The ROM header's settings: a change rewrites the ROM, not the objects
ROM_OPTIONS := title=$(GAME_TITLE) savetype=$(GAME_SAVETYPE)
ROM_STAMP := $(BUILD_DIR)/rom.stamp
ifneq ($(file <$(ROM_STAMP)),$(ROM_OPTIONS))
$(file >$(ROM_STAMP),$(ROM_OPTIONS))
endif

ifeq ($(BENCH),1)
CFLAGS += -DENGINE_BOOT_BENCHMARK=1 -DENGINE_BOOT_VALIDATOR=$(BENCH_VALIDATOR)
CFLAGS += -DENGINE_BOOT_BENCHMARK_KINDS=$(subst $(space),$(comma),$(addprefix BENCH_,$(BENCH_KINDS)))
CFLAGS += -DENGINE_BENCH_RDPLOG=$(BENCH_RDPLOG)
CFLAGS += -DENGINE_BENCH_SHOTS=$(BENCH_SHOTS)
endif

# Sources. The demo: every src/*.c and src/*/*.c (one directory level deep),
# its own files included, linked in the order every demo build before had.
# Another game: the engine's files, then the game's, whose objects go to
# $(BUILD_DIR)/game/ (tools/check_boundary.sh --game-objects game).
ENGINE_SRCS := $(filter-out $(SOURCE_DIR)/scenes/%,$(wildcard $(SOURCE_DIR)/*/*.c))
ifeq ($(GAME),demo)
SRCS := $(wildcard $(SOURCE_DIR)/*.c $(SOURCE_DIR)/*/*.c)
OBJS := $(SRCS:$(SOURCE_DIR)/%.c=$(BUILD_DIR)/%.o)
GAME_OBJS :=
else
GAME_OBJS := $(GAME_SRCS:$(GAME_DIR)/%.c=$(BUILD_DIR)/game/%.o)
OBJS := $(ENGINE_SRCS:$(SOURCE_DIR)/%.c=$(BUILD_DIR)/%.o) $(GAME_OBJS)
endif
$(OBJS): $(OPTIONS_STAMP)

$(BUILD_DIR)/game/%.o: $(GAME_DIR)/%.c
	@mkdir -p $(dir $@)
	@echo "    [CC] $<"
	$(CC) -c $(CFLAGS) -o $@ $<

# Asset conversion: the game's assets ($(GAME_ASSETS)) into its ROM filesystem
# ($(GAME_FS)). Every rule below is the same for every game.
# Sprites
assets_png  = $(wildcard $(GAME_ASSETS)/*.png)
assets_conv = $(addprefix $(GAME_FS)/,$(notdir $(assets_png:%.png=%.sprite)))

MKSPRITE_FLAGS ?= --format RGBA16
# Per-sprite flags: an optional sidecar <assets>/<name>.mksprite (one line of
# mksprite flags) replaces MKSPRITE_FLAGS for that sprite, which is rebuilt
# when the sidecar changes (docs/TEXTURES.md)
assets_mksprite = $(wildcard $(GAME_ASSETS)/*.mksprite)
sprite_flags    = $(if $(wildcard $(GAME_ASSETS)/$(1).mksprite),$(strip $(shell cat $(GAME_ASSETS)/$(1).mksprite)),$(MKSPRITE_FLAGS))

# Asset conversion — audio
assets_sfx_wav     = $(wildcard $(GAME_ASSETS)/audio/sfx/*.wav)
assets_music_wav   = $(wildcard $(GAME_ASSETS)/audio/music/*.wav)
assets_music_xm    = $(wildcard $(GAME_ASSETS)/audio/music/*.xm)
assets_sfx_wav64   = $(addprefix $(GAME_FS)/audio/sfx/,$(notdir $(assets_sfx_wav:%.wav=%.wav64)))
assets_music_wav64 = $(addprefix $(GAME_FS)/audio/music/,$(notdir $(assets_music_wav:%.wav=%.wav64)))
assets_music_xm64  = $(addprefix $(GAME_FS)/audio/music/,$(notdir $(assets_music_xm:%.xm=%.xm64)))

# Asset conversion — fonts. Monochrome and without outline: outlined fonts
# fake transparency with coverage blending, which leaves the alpha bit clear
# when text is rendered into a cached UI layer (docs/UI.md). The engine's two
# UI fonts (assets/fonts/: FONT_UI_MONO, FONT_UI_VAR, ui/text.h) go into
# every game's rom:/fonts/, a game's own fonts (<assets>/fonts/) beside them;
# a game's font of the same name replaces the engine's (the rules below)
ENGINE_FONT_DIR  := assets/fonts
engine_font_ttf  = $(wildcard $(ENGINE_FONT_DIR)/*.ttf)
assets_font_ttf  = $(wildcard $(GAME_ASSETS)/fonts/*.ttf)
assets_font64    = $(sort $(addprefix $(GAME_FS)/fonts/,$(notdir $(engine_font_ttf:%.ttf=%.font64) $(assets_font_ttf:%.ttf=%.font64))))
MKFONT_FLAGS    ?= --monochrome --range 20-7F

# Dialog: <assets>/dialog/*.json -> <fs>/dialog/*.dlg (tools/dialog_build.py,
# format in docs/DIALOG.md). The tool checks every reference and fails the build
# with the JSON location of the mistake.
assets_dialog_json = $(wildcard $(GAME_ASSETS)/dialog/*.json)
assets_dialog      = $(addprefix $(GAME_FS)/dialog/,$(notdir $(assets_dialog_json:%.json=%.dlg)))

# Meshes: <assets>/meshes/*.json -> <fs>/meshes/*.mesh (tools/mesh_build.py,
# the MSH1 format; docs/MESH_SYSTEM.md "Runtime meshes"), loaded with
# mesh_load("rom:/meshes/<name>.mesh"). The tool enforces the engine's mesh rules
# with the limits read from mesh.h, and fails the build with the JSON location
# of a mistake.
assets_mesh_json = $(wildcard $(GAME_ASSETS)/meshes/*.json)
assets_mesh      = $(addprefix $(GAME_FS)/meshes/,$(notdir $(assets_mesh_json:%.json=%.mesh)))

# Animated sprite sheets: <assets>/anim/*.json -> <fs>/anim/*.anim
# (tools/anim_build.py, the ANM1 format; docs/SPRITE_ANIM.md), loaded with
# anim_sheet_load("rom:/anim/<name>.anim"). The sheet's image is an ordinary
# sprite (<assets>/<image>.png and its .mksprite sidecar); the tool checks the
# frame grid against it and the clips against the limits in anim_sprite.h, so
# a sheet is rebuilt when any sprite source changes.
assets_anim_json = $(wildcard $(GAME_ASSETS)/anim/*.json)
assets_anim      = $(addprefix $(GAME_FS)/anim/,$(notdir $(assets_anim_json:%.json=%.anim)))

ifeq ($(BUILD),debug)
debug_assets := $(GAME_DEBUG_ASSETS)
endif

# Audio encodings (audioconv64 --wav-compress: 0 raw, 1 VADPCM, 2 ULC, 3 Opus).
# VADPCM is libdragon's default: about 4:1 smaller than raw and decoded by the
# RSP mixer. docs/AUDIO.md has the measured cost of each (Bench = Audio).
AUDIOCONV_SFX_FLAGS   ?= --wav-compress 1
AUDIOCONV_MUSIC_FLAGS ?= --wav-compress 1

all: $(ROM_NAME).z64
.DEFAULT_GOAL := all

# Sprite conversion rule: <assets>/*.png -> <fs>/*.sprite, with the flags
# of its sidecar if it has one (a sprite with a sidecar also depends on it)
$(GAME_FS)/%.sprite: $(GAME_ASSETS)/%.png
	@mkdir -p $(dir $@)
	@echo "    [SPRITE] $@"
	@$(N64_MKSPRITE) $(call sprite_flags,$*) -o $(GAME_FS) "$<"
ifneq ($(assets_mksprite),)
$(assets_mksprite:$(GAME_ASSETS)/%.mksprite=$(GAME_FS)/%.sprite): $(GAME_FS)/%.sprite: $(GAME_ASSETS)/%.mksprite
endif

# Audio conversion rules
$(GAME_FS)/audio/sfx/%.wav64: $(GAME_ASSETS)/audio/sfx/%.wav
	@mkdir -p $(dir $@)
	@echo "    [WAV64] $@"
	@$(N64_AUDIOCONV) $(AUDIOCONV_SFX_FLAGS) -o $(dir $@) "$<"

$(GAME_FS)/audio/music/%.wav64: $(GAME_ASSETS)/audio/music/%.wav
	@mkdir -p $(dir $@)
	@echo "    [WAV64] $@"
	@$(N64_AUDIOCONV) $(AUDIOCONV_MUSIC_FLAGS) -o $(dir $@) "$<"

# Fonts: a game's own, else the engine's. Of two pattern rules that both
# apply, make takes the first: so a game's <assets>/fonts/monogram.ttf
# replaces the engine's FONT_UI_MONO file in that game's ROM (for the demo,
# whose assets/fonts/ is the engine's, the two rules are one)
$(GAME_FS)/fonts/%.font64: $(GAME_ASSETS)/fonts/%.ttf
	@mkdir -p $(dir $@)
	@echo "    [FONT] $@"
	@$(N64_MKFONT) $(MKFONT_FLAGS) -o $(dir $@) "$<"

$(GAME_FS)/fonts/%.font64: $(ENGINE_FONT_DIR)/%.ttf
	@mkdir -p $(dir $@)
	@echo "    [FONT] $@"
	@$(N64_MKFONT) $(MKFONT_FLAGS) -o $(dir $@) "$<"

$(GAME_FS)/dialog/%.dlg: $(GAME_ASSETS)/dialog/%.json tools/dialog_build.py $(SOURCE_DIR)/dialog/dialog.h $(SOURCE_DIR)/ui/ui_layer.h
	@mkdir -p $(dir $@)
	@echo "    [DIALOG] $@"
	@python3 tools/dialog_build.py "$<" -o $@

$(GAME_FS)/meshes/%.mesh: $(GAME_ASSETS)/meshes/%.json tools/mesh_build.py src/render/mesh.h
	@mkdir -p $(dir $@)
	@echo "    [MESH] $@"
	@python3 tools/mesh_build.py "$<" -o $@ --assets $(GAME_ASSETS)

$(GAME_FS)/anim/%.anim: $(GAME_ASSETS)/anim/%.json tools/anim_build.py src/render/anim_sprite.h $(assets_png) $(assets_mksprite)
	@mkdir -p $(dir $@)
	@echo "    [ANIM] $@"
	@python3 tools/anim_build.py "$<" -o $@ --assets $(GAME_ASSETS)

$(GAME_FS)/audio/music/%.xm64: $(GAME_ASSETS)/audio/music/%.xm
	@mkdir -p $(dir $@)
	@echo "    [XM64] $@"
	@$(N64_AUDIOCONV) -o $(dir $@) "$<"

# Hot text and hot data (ROADMAP_v2 D25, D34). The per-triangle render path is
# linked as one contiguous block so it never collides with itself in the 16 KB
# direct-mapped I-cache (src/engine/hot_text.ld), and the static data the
# drawing loops touch is pinned to fixed colours of the 8 KB direct-mapped
# D-cache, away from the render stack (src/engine/hot_data.ld). The link script
# is libdragon's n64.ld with both inserted by src/engine/engine_ld.awk; it is
# regenerated when any of them changes, and the build fails if an anchor is
# missing. tools/hot_text.py and tools/hot_data.py check the result.
ENGINE_LD    := $(BUILD_DIR)/engine.ld
HOT_TEXT_LD  := $(SOURCE_DIR)/engine/hot_text.ld
HOT_DATA_LD  := $(SOURCE_DIR)/engine/hot_data.ld
ENGINE_LD_AWK := $(SOURCE_DIR)/engine/engine_ld.awk
N64_LDFLAGS  := $(subst -Tn64.ld,-T$(ENGINE_LD),$(N64_LDFLAGS))

$(ENGINE_LD): $(N64_LIBDIR)/n64.ld $(HOT_TEXT_LD) $(HOT_DATA_LD) $(ENGINE_LD_AWK)
	@mkdir -p $(dir $@)
	@echo "    [LDSCRIPT] $@"
	@awk -v hot_text="$(HOT_TEXT_LD)" -v hot_data="$(HOT_DATA_LD)" -f $(ENGINE_LD_AWK) \
		$(N64_LIBDIR)/n64.ld > $@.tmp && mv $@.tmp $@

$(ROM_NAME).z64: $(BUILD_DIR)/$(ROM_NAME).dfs $(ROM_STAMP)

$(BUILD_DIR)/$(ROM_NAME).dfs: $(assets_conv) $(assets_sfx_wav64) $(assets_music_wav64) $(assets_music_xm64) $(assets_font64) $(assets_dialog) $(assets_mesh) $(assets_anim) \
                              $(debug_assets) $(OPTIONS_STAMP) | $(N64_MKDFS_ROOT)
ifeq ($(BUILD),debug)
	@mkdir -p $(dir $@)
	@echo "    [DFS] $@"
	@rm -rf $(DFS_STAGE) && mkdir -p $(DFS_STAGE)
	@cp -r $(N64_MKDFS_ROOT)/. $(DFS_STAGE)/
	$(if $(debug_assets),@cd $(DEBUG_FS) && cp --parents $(patsubst $(DEBUG_FS)/%,%,$(debug_assets)) $(abspath $(DFS_STAGE))/)
	@$(N64_MKDFS) $@ "$(DFS_STAGE)" >/dev/null
endif
# (release: n64.mk's rule packs $(N64_MKDFS_ROOT), i.e. the game's asset output)

# A game without a single asset still gets a (nearly empty) ROM filesystem.
# Its own rule, after the recipe above: a rule placed between a target and
# its recipe takes the recipe's lines as its own
$(N64_MKDFS_ROOT):
	@mkdir -p $@

$(BUILD_DIR)/$(ROM_NAME).elf: $(OBJS) $(ENGINE_LD)

# Header dependency tracking (n64.mk compiles with -MMD). -MP adds an empty
# rule per header to each .d file, and the pattern rule below covers .d files
# written before -MP: a header that was deleted or moved makes its users
# rebuild instead of stopping make with "No rule to make target".
CFLAGS += -MP
$(SOURCE_DIR)/%.h: ;
$(GAME_DIR)/%.h: ;
-include $(wildcard $(BUILD_DIR)/*.d $(BUILD_DIR)/*/*.d $(GAME_OBJS:.o=.d))

# Only the variants' folders: build/ also holds console logs, pictures and
# CSVs of benchmark runs, which a clean must not take with it. Each game's
# clean takes its own folders and ROMs only: the ROM names of every variant
# (<rom>[-debug][-bench][-tour][-showcase].z64), not a pattern that could
# match another game's
rom_variants = $(foreach d,X -debug,$(foreach b,X -bench,$(foreach t,X -tour,$(foreach s,X -showcase,$(d)$(b)$(t)$(s)))))
GAME_ROMS    = $(foreach v,$(rom_variants),$(GAME_ROM)$(subst X,,$(v)).z64)
ifeq ($(GAME),demo)
clean:
	rm -rf build/debug build/debug-* build/release build/release-* $(GAME_ROMS) *.elf *.dfs filesystem/*.sprite filesystem/audio filesystem/fonts filesystem/dialog filesystem/meshes filesystem/anim
else
clean:
	rm -rf $(GAME_BUILD) $(GAME_ROMS)
endif

.PHONY: all clean

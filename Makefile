# SMozN64 Engine
#
#   make                  debug build   -> engine-debug.z64  (asserts, RDP validator, profiler)
#   make BUILD=release    release build -> engine.z64        (debug code compiled out)
#   make BENCH=1          debug build that boots straight into the full benchmark
#                         -> engine-debug-bench.z64 (own build dir: build/debug-bench)
#   make BENCH=1 BENCH_KIND=AUDIO   ... into one benchmark kind instead of All
#   make BENCH=1 BENCH_KIND="ALL MESH"   ... into several, one after another (ALL,MESH works too)
#   make BENCH=1 BENCH_VALIDATOR=1  ... with the RDP validator on (Debug > RDP Check)
#   make BENCH=1 BENCH_RDPLOG=1     ... capturing one frame of RDP commands per step
#   make BENCH=1 BENCH_SHOTS=1      ... sending one picture per step to the PC (SC64; debug/remote.h)
#   make LAYOUT_PAD=448   moves every function and static variable that is not pinned
#                         by 448 bytes: a layout-stability test (docs/HARDWARE.md, D34, D35)
#   make HEAP_PAD=N       moves every heap block (framebuffers, command buffers) by N bytes
#                         of RDRAM: a placement test (D37)
#   make TOUR=1           debug build that walks the demo through a scripted screenshot
#                         tour -> engine-debug-tour.z64 (build/debug-tour; docs/DEBUGGING.md)
#   make SHOWCASE=1       debug build that boots into the Showcase and runs its measured
#                         tour once -> engine-debug-showcase.z64 (build/debug-showcase;
#                         docs/SHOWCASE.md)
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

BUILD_DIR  = build/$(BUILD)$(VARIANT_SUFFIX)
SOURCE_DIR = src

# libdragon APIs still marked "preview" are allowed, but each use warns, so
# the engine's dependence on unstable API stays visible (0 = error, 2 = silent).
LIBDRAGON_PREVIEW = 1

include $(N64_INST)/include/n64.mk

ifeq ($(BUILD),release)
ROM_NAME = engine$(VARIANT_SUFFIX)
CFLAGS  += -DNDEBUG -DLIBDRAGON_PROFILE=0 -DENGINE_DEBUG=0 -DENGINE_PROFILE=0
else
ROM_NAME = engine-debug$(VARIANT_SUFFIX)
CFLAGS  += -DENGINE_DEBUG=1 -DENGINE_PROFILE=1
endif
CFLAGS  += -DENGINE_TOUR=$(if $(filter 1,$(TOUR)),1,0)
CFLAGS  += -DENGINE_SHOWCASE=$(if $(filter 1,$(SHOWCASE)),1,0)

N64_ROM_TITLE    = "SMozN64 Engine"
N64_ROM_SAVETYPE = none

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

ifeq ($(BENCH),1)
CFLAGS += -DENGINE_BOOT_BENCHMARK=1 -DENGINE_BOOT_VALIDATOR=$(BENCH_VALIDATOR)
CFLAGS += -DENGINE_BOOT_BENCHMARK_KINDS=$(subst $(space),$(comma),$(addprefix BENCH_,$(BENCH_KINDS)))
CFLAGS += -DENGINE_BENCH_RDPLOG=$(BENCH_RDPLOG)
CFLAGS += -DENGINE_BENCH_SHOTS=$(BENCH_SHOTS)
endif

# All sources under src/ (one directory level deep)
SRCS := $(wildcard $(SOURCE_DIR)/*.c $(SOURCE_DIR)/*/*.c)
OBJS := $(SRCS:$(SOURCE_DIR)/%.c=$(BUILD_DIR)/%.o)
$(OBJS): $(OPTIONS_STAMP)

# Asset conversion — sprites
assets_png  = $(wildcard assets/*.png)
assets_conv = $(addprefix filesystem/,$(notdir $(assets_png:%.png=%.sprite)))

MKSPRITE_FLAGS ?= --format RGBA16
# Per-sprite flags: an optional sidecar assets/<name>.mksprite (one line of
# mksprite flags) replaces MKSPRITE_FLAGS for that sprite, which is rebuilt
# when the sidecar changes (docs/TEXTURES.md)
assets_mksprite = $(wildcard assets/*.mksprite)
sprite_flags    = $(if $(wildcard assets/$(1).mksprite),$(strip $(shell cat assets/$(1).mksprite)),$(MKSPRITE_FLAGS))

# Asset conversion — audio
assets_sfx_wav     = $(wildcard assets/audio/sfx/*.wav)
assets_music_wav   = $(wildcard assets/audio/music/*.wav)
assets_music_xm    = $(wildcard assets/audio/music/*.xm)
assets_sfx_wav64   = $(addprefix filesystem/audio/sfx/,$(notdir $(assets_sfx_wav:%.wav=%.wav64)))
assets_music_wav64 = $(addprefix filesystem/audio/music/,$(notdir $(assets_music_wav:%.wav=%.wav64)))
assets_music_xm64  = $(addprefix filesystem/audio/music/,$(notdir $(assets_music_xm:%.xm=%.xm64)))

# Asset conversion — fonts. Monochrome and without outline: outlined fonts
# fake transparency with coverage blending, which leaves the alpha bit clear
# when text is rendered into a cached UI layer (docs/UI.md)
assets_font_ttf  = $(wildcard assets/fonts/*.ttf)
assets_font64    = $(addprefix filesystem/fonts/,$(notdir $(assets_font_ttf:%.ttf=%.font64)))
MKFONT_FLAGS    ?= --monochrome --range 20-7F

# Dialog: assets/dialog/*.json -> filesystem/dialog/*.dlg (tools/dialog_build.py,
# format in docs/DIALOG.md). The tool checks every reference and fails the build
# with the JSON location of the mistake.
assets_dialog_json = $(wildcard assets/dialog/*.json)
assets_dialog      = $(addprefix filesystem/dialog/,$(notdir $(assets_dialog_json:%.json=%.dlg)))

# Meshes: assets/meshes/*.json -> filesystem/meshes/*.mesh (tools/mesh_build.py,
# the MSH1 format; docs/MESH_SYSTEM.md "Runtime meshes"), loaded with
# mesh_load("rom:/meshes/<name>.mesh"). The tool enforces the engine's mesh rules
# with the limits read from mesh.h, and fails the build with the JSON location
# of a mistake.
assets_mesh_json = $(wildcard assets/meshes/*.json)
assets_mesh      = $(addprefix filesystem/meshes/,$(notdir $(assets_mesh_json:%.json=%.mesh)))

# Animated sprite sheets: assets/anim/*.json -> filesystem/anim/*.anim
# (tools/anim_build.py, the ANM1 format; docs/SPRITE_ANIM.md), loaded with
# anim_sheet_load("rom:/anim/<name>.anim"). The sheet's image is an ordinary
# sprite (assets/<image>.png and its .mksprite sidecar); the tool checks the
# frame grid against it and the clips against the limits in anim_sprite.h, so
# a sheet is rebuilt when any sprite source changes.
assets_anim_json = $(wildcard assets/anim/*.json)
assets_anim      = $(addprefix filesystem/anim/,$(notdir $(assets_anim_json:%.json=%.anim)))

# Debug-only data, built under $(DEBUG_FS)/ instead of filesystem/: a debug ROM
# packs a staging copy of filesystem/ plus these files, a release ROM packs
# filesystem/ alone. Now: the demo track in the other encodings the audio
# benchmark compares (Bench = Audio; it skips a track that is not packed), and
# the RGBA16 twins of the slot textures that ship as CI4 (Bench = TMEM,
# rom:/tex16/<name>.sprite; it skips the RGBA16 steps without them).
DEBUG_FS  := $(BUILD_DIR)/fs-debug
DFS_STAGE := $(BUILD_DIR)/fs-stage
TEX_TWINS := face_front face_back face_top face_bottom face_right face_left marker tree
ifeq ($(BUILD),debug)
debug_assets := $(DEBUG_FS)/audio/bench/demo_raw.wav64
ifeq ($(SND_OPUS),1)
debug_assets += $(DEBUG_FS)/audio/bench/demo_opus.wav64
endif
debug_assets += $(TEX_TWINS:%=$(DEBUG_FS)/tex16/%.sprite)
endif

# Audio encodings (audioconv64 --wav-compress: 0 raw, 1 VADPCM, 2 ULC, 3 Opus).
# VADPCM is libdragon's default: about 4:1 smaller than raw and decoded by the
# RSP mixer. docs/AUDIO.md has the measured cost of each (Bench = Audio).
AUDIOCONV_SFX_FLAGS   ?= --wav-compress 1
AUDIOCONV_MUSIC_FLAGS ?= --wav-compress 1

all: $(ROM_NAME).z64
.DEFAULT_GOAL := all

# Sprite conversion rule: assets/*.png -> filesystem/*.sprite, with the flags
# of its sidecar if it has one (a sprite with a sidecar also depends on it)
filesystem/%.sprite: assets/%.png
	@mkdir -p $(dir $@)
	@echo "    [SPRITE] $@"
	@$(N64_MKSPRITE) $(call sprite_flags,$*) -o filesystem "$<"
ifneq ($(assets_mksprite),)
$(assets_mksprite:assets/%.mksprite=filesystem/%.sprite): filesystem/%.sprite: assets/%.mksprite
endif

# Audio conversion rules
filesystem/audio/sfx/%.wav64: assets/audio/sfx/%.wav
	@mkdir -p $(dir $@)
	@echo "    [WAV64] $@"
	@$(N64_AUDIOCONV) $(AUDIOCONV_SFX_FLAGS) -o $(dir $@) "$<"

filesystem/audio/music/%.wav64: assets/audio/music/%.wav
	@mkdir -p $(dir $@)
	@echo "    [WAV64] $@"
	@$(N64_AUDIOCONV) $(AUDIOCONV_MUSIC_FLAGS) -o $(dir $@) "$<"

# audioconv64 names its output after the input file: convert into a scratch
# directory, then rename
$(DEBUG_FS)/audio/bench/demo_raw.wav64: assets/audio/music/demo.wav
	@mkdir -p $(dir $@) $(BUILD_DIR)/audio_raw
	@echo "    [WAV64] $@"
	@$(N64_AUDIOCONV) --wav-compress 0 -o $(BUILD_DIR)/audio_raw "$<"
	@mv $(BUILD_DIR)/audio_raw/demo.wav64 $@

$(DEBUG_FS)/audio/bench/demo_opus.wav64: assets/audio/music/demo.wav
	@mkdir -p $(dir $@) $(BUILD_DIR)/audio_opus
	@echo "    [WAV64] $@"
	@$(N64_AUDIOCONV) --wav-compress 3 -o $(BUILD_DIR)/audio_opus "$<"
	@mv $(BUILD_DIR)/audio_opus/demo.wav64 $@

# A texture's RGBA16 twin: the default flags, whatever its sidecar says
$(DEBUG_FS)/tex16/%.sprite: assets/%.png
	@mkdir -p $(dir $@)
	@echo "    [SPRITE] $@"
	@$(N64_MKSPRITE) $(MKSPRITE_FLAGS) -o $(dir $@) "$<"

filesystem/fonts/%.font64: assets/fonts/%.ttf
	@mkdir -p $(dir $@)
	@echo "    [FONT] $@"
	@$(N64_MKFONT) $(MKFONT_FLAGS) -o $(dir $@) "$<"

filesystem/dialog/%.dlg: assets/dialog/%.json tools/dialog_build.py $(SOURCE_DIR)/dialog/dialog.h $(SOURCE_DIR)/ui/ui_layer.h
	@mkdir -p $(dir $@)
	@echo "    [DIALOG] $@"
	@python3 tools/dialog_build.py "$<" -o $@

filesystem/meshes/%.mesh: assets/meshes/%.json tools/mesh_build.py src/render/mesh.h
	@mkdir -p $(dir $@)
	@echo "    [MESH] $@"
	@python3 tools/mesh_build.py "$<" -o $@

filesystem/anim/%.anim: assets/anim/%.json tools/anim_build.py src/render/anim_sprite.h $(assets_png) $(assets_mksprite)
	@mkdir -p $(dir $@)
	@echo "    [ANIM] $@"
	@python3 tools/anim_build.py "$<" -o $@

filesystem/audio/music/%.xm64: assets/audio/music/%.xm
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

$(ROM_NAME).z64: $(BUILD_DIR)/$(ROM_NAME).dfs

$(BUILD_DIR)/$(ROM_NAME).dfs: $(assets_conv) $(assets_sfx_wav64) $(assets_music_wav64) $(assets_music_xm64) $(assets_font64) $(assets_dialog) $(assets_mesh) $(assets_anim) \
                              $(debug_assets) $(OPTIONS_STAMP)
ifeq ($(BUILD),debug)
	@mkdir -p $(dir $@)
	@echo "    [DFS] $@"
	@rm -rf $(DFS_STAGE) && mkdir -p $(DFS_STAGE)
	@cp -r $(N64_MKDFS_ROOT)/. $(DFS_STAGE)/
	$(if $(debug_assets),@cd $(DEBUG_FS) && cp --parents $(patsubst $(DEBUG_FS)/%,%,$(debug_assets)) $(abspath $(DFS_STAGE))/)
	@$(N64_MKDFS) $@ "$(DFS_STAGE)" >/dev/null
endif
# (release: n64.mk's rule packs $(N64_MKDFS_ROOT), i.e. filesystem/)
$(BUILD_DIR)/$(ROM_NAME).elf: $(OBJS) $(ENGINE_LD)

# Header dependency tracking (n64.mk compiles with -MMD). -MP adds an empty
# rule per header to each .d file, and the pattern rule below covers .d files
# written before -MP: a header that was deleted or moved makes its users
# rebuild instead of stopping make with "No rule to make target".
CFLAGS += -MP
$(SOURCE_DIR)/%.h: ;
-include $(wildcard $(BUILD_DIR)/*.d $(BUILD_DIR)/*/*.d)

# Only the variants' folders: build/ also holds console logs, pictures and
# CSVs of benchmark runs, which a clean must not take with it
clean:
	rm -rf build/debug build/debug-* build/release build/release-* *.z64 *.elf *.dfs filesystem/*.sprite filesystem/audio filesystem/fonts filesystem/dialog filesystem/meshes filesystem/anim

.PHONY: all clean

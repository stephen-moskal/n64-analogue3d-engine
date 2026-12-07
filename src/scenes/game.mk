# The demo game's build settings: what the Makefile needs to know about this
# game ("The game" there; GAME=demo is the default). Its sources are
# src/main.c and src/scenes/*.c, its assets assets/: the layout from before
# games had directories of their own, which the Makefile keeps for the demo
# alone (examples/minimal/ is a game laid out the usual way).

# Tiny3D is on unless the make line says T3D=0: the demo boots into the
# shrine valley, which it draws (src/scenes/valley_scene.c). make T3D=0 builds
# the demo without it, the CPU path alone, booting into the Showcase
# (-plain: build/debug-plain/, engine-debug-plain.z64). First in this file:
# the build directory's name depends on it (the Makefile, "The game")
GAME_T3D_DEFAULT := 1

GAME_TITLE    ?= SMozN64 Engine
GAME_ROM      ?= engine
GAME_SAVETYPE ?= none
GAME_ASSETS   ?= assets

# Debug-only data for the benchmark scene, packed into debug ROMs only: the
# demo track in the other encodings Bench = Audio compares (it skips a track
# that is not packed), and the RGBA16 twins of the slot textures that ship as
# CI4 (Bench = TMEM, rom:/tex16/<name>.sprite; it skips the RGBA16 steps
# without them)
TEX_TWINS := face_front face_back face_top face_bottom face_right face_left marker tree
# Bench = Formats' sources (tools/gen_texfmt_assets.py writes them; each PNG
# has its .mksprite sidecar beside it)
TEXFMT_DIR    := $(GAME_ASSETS)/bench/formats
TEXFMT_IMAGES := fmt_rgba16 fmt_ci4 fmt_ci8 fmt_i4 fmt_i8 fmt_ia4 fmt_ia8 fmt_ia16 fmt_rgba32 fmt_rgba32s \
                 pal_water pal_team pal_fire fmt_flip
TEXFMT_SHEETS := fmt_smoke fmt_glow
ifeq ($(BUILD),debug)
GAME_DEBUG_ASSETS := $(DEBUG_FS)/audio/bench/demo_raw.wav64
ifeq ($(SND_OPUS),1)
GAME_DEBUG_ASSETS += $(DEBUG_FS)/audio/bench/demo_opus.wav64
endif
GAME_DEBUG_ASSETS += $(TEX_TWINS:%=$(DEBUG_FS)/tex16/%.sprite)
# Bench = Material's fallback step: the ground texture with mip levels and
# sampling parameters of its own, a sprite the TMEM owner does not place
GAME_DEBUG_ASSETS += $(DEBUG_FS)/fxtest/fx_ground.sprite
endif

# Bench = Formats (Phase 4 X1) exists only in a boot benchmark that runs it
# (make BENCH=1 BENCH_KIND=FORMATS; src/scenes/benchmark_scene.h): every other
# build links none of its code, nor the palette and format modules only it
# uses in the demo. Its data, in its debug ROMs: a texture in every format
# the slots draw, palette textures and a flipbook (rom:/texfmt/<name>.sprite),
# two particle sheets (rom:/anim/<name>.anim with rom:/<name>.sprite).
# BENCH_FORMATS_GROUPS=<bits> on the make line runs part of it (bench_formats.c:
# 1 the formats, 2 the other drawers, 4 the palettes; the build options stamp
# records it, so a change rebuilds)
ifeq ($(BENCH),1)
ifneq ($(filter FORMATS,$(BENCH_KINDS)),)
CFLAGS += -DENGINE_BENCH_FORMATS=1
ifneq ($(BENCH_FORMATS_GROUPS),)
CFLAGS += -DBENCH_FORMATS_GROUPS=$(BENCH_FORMATS_GROUPS)
endif
ifeq ($(BUILD),debug)
GAME_DEBUG_ASSETS += $(TEXFMT_IMAGES:%=$(DEBUG_FS)/texfmt/%.sprite) $(TEXFMT_SHEETS:%=$(DEBUG_FS)/%.sprite) \
                     $(TEXFMT_SHEETS:%=$(DEBUG_FS)/anim/%.anim)
endif
endif
endif

# The shrine valley's effects at compile time (src/scenes/valley_fx.h), for a
# measuring build that attributes cost per effect: make VALLEY=1 VALLEY_FX=<mask>
# (1 fog, 2 panorama, 4 flames, 8 fireflies, 16 shadows, 32 the roof's
# underside; unset: all). The build options stamp records it, so a change
# rebuilds; a build without Tiny3D has no valley and ignores it
ifneq ($(VALLEY_FX),)
CFLAGS += -DVALLEY_FX=$(VALLEY_FX)
endif
# The blended-shadow exploration in the valley (src/scenes/valley_fx.h; Phase 4
# SH1): make VALLEY=1 VALLEY_SHADOW=<n> builds the valley's style choice and
# starts in style n (0 hard; 1 blended; 2 blended once per pixel; 3 the same
# with soft blobs; 4 the lanterns stacked by piece; 5 the pieces by depth bias),
# debug or release, D-Right stepping through them. Unset: none of it is linked,
# the valley is as before SH1. The build options stamp records it. A value
# that is not one style stops the build here, with Tiny3D or without (a T3D=0
# build has no valley: the option changes nothing there); the list follows
# VALLEY_SHADOW_STYLES, which valley_fx.c checks with Tiny3D on. Without
# VALLEY=1 the ROM keeps the variant's usual name (engine-debug.z64 ...): copy
# and name it by hand; its log says which in a VALLEY_SHADOW_META row
ifneq ($(VALLEY_SHADOW),)
ifneq ($(words $(VALLEY_SHADOW))$(filter-out 0 1 2 3 4 5,$(VALLEY_SHADOW)),1)
$(error VALLEY_SHADOW=$(VALLEY_SHADOW): one style of src/scenes/valley_fx.h, 0 to 5)
endif
CFLAGS += -DVALLEY_SHADOW=$(VALLEY_SHADOW)
endif

# audioconv64 names its output after the input file: convert into a scratch
# directory, then rename
$(DEBUG_FS)/audio/bench/demo_raw.wav64: $(GAME_ASSETS)/audio/music/demo.wav
	@mkdir -p $(dir $@) $(BUILD_DIR)/audio_raw
	@echo "    [WAV64] $@"
	@$(N64_AUDIOCONV) --wav-compress 0 -o $(BUILD_DIR)/audio_raw "$<"
	@mv $(BUILD_DIR)/audio_raw/demo.wav64 $@

$(DEBUG_FS)/audio/bench/demo_opus.wav64: $(GAME_ASSETS)/audio/music/demo.wav
	@mkdir -p $(dir $@) $(BUILD_DIR)/audio_opus
	@echo "    [WAV64] $@"
	@$(N64_AUDIOCONV) --wav-compress 3 -o $(BUILD_DIR)/audio_opus "$<"
	@mv $(BUILD_DIR)/audio_opus/demo.wav64 $@

# A texture's RGBA16 twin: the default flags, whatever its sidecar says
$(DEBUG_FS)/tex16/%.sprite: $(GAME_ASSETS)/%.png
	@mkdir -p $(dir $@)
	@echo "    [SPRITE] $@"
	@$(N64_MKSPRITE) $(MKSPRITE_FLAGS) -o $(dir $@) "$<"

# The ground texture as libdragon's sprite upload draws it, not the owner
$(DEBUG_FS)/fxtest/fx_ground.sprite: $(GAME_ASSETS)/fx_ground.png
	@mkdir -p $(dir $@)
	@echo "    [SPRITE] $@"
	@$(N64_MKSPRITE) --format CI4 --mipmap BOX --texparms 0,0,1,0 -o $(dir $@) "$<"

# Bench = Formats: each image with the flags of its sidecar
$(TEXFMT_IMAGES:%=$(DEBUG_FS)/texfmt/%.sprite): $(DEBUG_FS)/texfmt/%.sprite: $(TEXFMT_DIR)/%.png $(TEXFMT_DIR)/%.mksprite
	@mkdir -p $(dir $@)
	@echo "    [SPRITE] $@"
	@$(N64_MKSPRITE) $$(cat "$(TEXFMT_DIR)/$*.mksprite") -o $(dir $@) "$<"

# Its particle sheets: the image at the filesystem's top (a sheet names
# rom:/<image>.sprite), the sheet checked against it by the real tool
$(TEXFMT_SHEETS:%=$(DEBUG_FS)/%.sprite): $(DEBUG_FS)/%.sprite: $(TEXFMT_DIR)/%.png $(TEXFMT_DIR)/%.mksprite
	@mkdir -p $(dir $@)
	@echo "    [SPRITE] $@"
	@$(N64_MKSPRITE) $$(cat "$(TEXFMT_DIR)/$*.mksprite") -o $(dir $@) "$<"

$(TEXFMT_SHEETS:%=$(DEBUG_FS)/anim/%.anim): $(DEBUG_FS)/anim/%.anim: $(TEXFMT_DIR)/%.json $(TEXFMT_DIR)/%.png \
                                                    $(TEXFMT_DIR)/%.mksprite tools/anim_build.py src/render/anim_sprite.h
	@mkdir -p $(dir $@)
	@echo "    [ANIM] $@"
	@python3 tools/anim_build.py "$<" -o $@ --assets $(TEXFMT_DIR)

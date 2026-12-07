# SMozN64 Engine
#
#   make                  debug build   -> engine-debug.z64  (asserts, RDP validator, profiler)
#   make BUILD=release    release build -> engine.z64        (debug code compiled out)
#                         The demo builds with Tiny3D (external/tiny3d) and boots into its
#                         shrine valley; make T3D=0 is the demo without Tiny3D (below)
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
#   make VALLEY=1         debug build that boots into the shrine valley and measures its
#                         views (VALLEY rows, pictures; docs/SHOWCASE2.md), then switches
#                         through the scenes -> engine-debug-valley.z64 (build/debug-valley)
#   make VALLEY=1 VALLEY_FX=<mask>   ... with only the valley's effects in the mask
#                         (src/scenes/valley_fx.h: 1 fog, 2 panorama, 4 flames, 8 fireflies,
#                         16 shadows, 32 roof underside; default all); the options stamp
#                         records it, so a change rebuilds
#
# Tiny3D, the second render path (any game; docs/RENDER_PATHS.md): T3D=1 switches it on,
# T3D=0 off; left out, the game's default (GAME_T3D_DEFAULT in its game.mk: on for the
# demo, off for a game that does not set it). A build with the game's default has no
# suffix; one switched away from it builds beside it, in a directory and ROM of its own:
#   make T3D=0            the demo without Tiny3D (no src/model/, no valley): the CPU path
#                         alone, booting into the Showcase -> engine-debug-plain.z64
#                         (build/debug-plain; -bench-plain, -tour-plain ... likewise)
#   make GAME=examples/minimal T3D=1   a game whose default is off, with Tiny3D: compiles
#                         src/model/ and links Tiny3D (built by tools/t3d_build.sh)
#                         -> minimal-debug-t3d.z64 (build/games/minimal/debug-t3d)
#   GAME_T3D := 1         in a game's game.mk: the game draws with Tiny3D, always on, no
#                         T3D on its command line (make GAME=examples/t3d -> t3d-debug.z64)
#   make T3D_KEEP=1       ... and the module's functions linked though no code calls
#                         them (a game that never calls them links none of Tiny3D): the
#                         twin of a game that draws with all of it, for the layout check
#                         (tools/layout_twin.py) -> engine-debug-t3dkeep.z64 (build/debug-t3dkeep)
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
# Bench = T3D's step groups (src/scenes/bench_t3d.c, a bit mask; 127: all), and
# BENCH_T3D_LONG=<param>: that one step alone, 1,800 measured frames (30 s)
BENCH_T3D_GROUPS ?= 127
BENCH_T3D_LONG ?= 0
# BENCH_T3D_PERCALL=1: the pillars' matrices taken one call each (bench_t3d.c, pillars())
BENCH_T3D_PERCALL ?= 0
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
# VALLEY=1 (the demo, with Tiny3D): boots into the shrine valley, which
# measures each of its views first (VALLEY rows, a picture of each;
# src/scenes/valley_scene.c). Own directory and ROM too.
VALLEY_SUFFIX := $(if $(filter 1,$(VALLEY)),-valley,)
# T3D: Tiny3D switched on (1) or off (0) from the command line; left out, the
# game's default (the build switch below, "Tiny3D"). A build with the game's
# default has no suffix; one switched away from it has its own directory and
# ROM, -t3d (on) or -plain (off), so that the same game's builds with and
# without Tiny3D exist side by side (a twin comparison needs both ROMs);
# T3D_KEEP=1 has -t3dkeep. The default is the game's GAME_T3D_DEFAULT (or
# GAME_T3D), set in its game.mk, which is read further down: until then these
# are recursive, and they are fixed right after it ("The game")
T3D_KEEP ?= 0
t3d_default    = $(if $(filter 1,$(GAME_T3D) $(GAME_T3D_DEFAULT)),1,0)
T3D_SUFFIX     = $(if $(filter 1,$(T3D_KEEP)),-t3dkeep,$(if $(filter-out $(t3d_default),$(strip $(T3D))),$(if $(filter 1,$(T3D)),-t3d,-plain)))
VARIANT_SUFFIX = $(BENCH_SUFFIX)$(TOUR_SUFFIX)$(SHOWCASE_SUFFIX)$(VALLEY_SUFFIX)$(T3D_SUFFIX)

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
#   GAME_T3D           1: the game draws with Tiny3D, which is then always on for it
#                      (the build switch below, "Tiny3D")
#   GAME_T3D_DEFAULT   1: Tiny3D is on unless the command line says T3D=0 (the demo:
#                      its valley is drawn with it, and its T3D=0 build, -plain, is the
#                      game without the valley); 0 or unset: off unless it says T3D=1.
#                      Set it (with :=) before any line of the game.mk that names
#                      $(BUILD_DIR) or $(DEBUG_FS): the build directory's name depends on it
#   MODEL_SCALE        engine units per Blender unit of its Tiny3D models (default 64;
#                      "Tiny3D models" below, docs/ASSET_PIPELINE.md)
# The game.mk is read before libdragon's n64.mk: n64.mk's variables (N64_MKSPRITE,
# N64_AUDIOCONV ...) belong in its recipes, which make expands later.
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

# The variant's build directory, and in it the debug-only data, built under
# $(DEBUG_FS)/ instead of the game's asset output: a debug ROM packs a staging
# copy of the asset output plus these files (GAME_DEBUG_ASSETS), a release ROM
# packs the asset output alone. Recursive while the game's settings are read
# (its GAME_T3D_DEFAULT names the directory), fixed after them
BUILD_DIR = $(GAME_BUILD)/$(BUILD)$(VARIANT_SUFFIX)
DEBUG_FS  = $(BUILD_DIR)/fs-debug
DFS_STAGE = $(BUILD_DIR)/fs-stage

# The game's settings, before libdragon's n64.mk, whose rules name the build
# directory: the game's default for Tiny3D is part of the directory's name
ifeq ($(GAME),demo)
include $(GAME_DIR)/game.mk
else
-include $(GAME_DIR)/game.mk
endif
VARIANT_SUFFIX := $(VARIANT_SUFFIX)
BUILD_DIR      := $(BUILD_DIR)
DEBUG_FS       := $(DEBUG_FS)
DFS_STAGE      := $(DFS_STAGE)

# libdragon APIs still marked "preview" are allowed, but each use warns, so
# the engine's dependence on unstable API stays visible (0 = error, 2 = silent).
LIBDRAGON_PREVIEW = 1

include $(N64_INST)/include/n64.mk

# The defaults for what the game's settings leave unset. Where its converted
# assets go: the demo's into filesystem/ (as always), another game's into
# build/games/<name>/filesystem/, shared by its variants; that folder is the
# root of the game's ROM filesystem (rom:/)
ifeq ($(GAME),demo)
GAME_FS := filesystem
else
GAME_FS := $(GAME_BUILD)/filesystem
N64_MKDFS_ROOT := $(GAME_FS)
endif
GAME_TITLE        ?= $(GAME_NAME)
GAME_ROM          ?= $(GAME_NAME)
GAME_SAVETYPE     ?= none
GAME_SRCS         ?= $(wildcard $(GAME_DIR)/*.c $(GAME_DIR)/*/*.c)
GAME_ASSETS       ?= $(GAME_DIR)/assets
GAME_DEBUG_ASSETS ?=
GAME_T3D          ?= 0
GAME_T3D_DEFAULT  ?= 0
# A game.mk that named $(DEBUG_FS) before it set GAME_T3D_DEFAULT built its
# debug files for another variant's directory
ifneq ($(filter-out $(DEBUG_FS)/%,$(GAME_DEBUG_ASSETS)),)
$(error GAME_DEBUG_ASSETS: $(firstword $(filter-out $(DEBUG_FS)/%,$(GAME_DEBUG_ASSETS))) is not under $(DEBUG_FS)/ (in the game.mk, set GAME_T3D_DEFAULT before any line that names $$(DEBUG_FS)))
endif

# ---- Tiny3D, the second render path (docs/RENDER_PATHS.md) ----------------
# On with T3D=1, off with T3D=0 (any game); left out, the game's default:
# GAME_T3D_DEFAULT := 1 in its game.mk (the demo) puts it on, else it is off.
# A build switched away from the default has its own build directory
# (VARIANT_SUFFIX above: -t3d, -plain). GAME_T3D := 1 (a game whose code
# draws with it in every build) has it always on, no suffix, no build
# without it. Then:
#   - ENGINE_T3D is 1 (0 otherwise) and src/model/ is compiled: the engine's
#     module that runs Tiny3D's passes (model_*); without T3D it is not built;
#   - Tiny3D's headers (external/tiny3d/src) are on the include path of
#     src/model/ and of the game's own files only (tools/check_boundary.sh
#     keeps every other engine directory off them);
#   - Tiny3D is built by tools/t3d_build.sh (its own Makefiles, never
#     installed) into build/t3d/libt3d.a, an archive linked before libdragon:
#     a member is linked only when the game's code reaches it, so Tiny3D
#     switched on and not called costs nothing;
#   - engine.ld places Tiny3D's sections last in each output section
#     (src/engine/tail.ld), so that the engine's, the game's and
#     libdragon's code and data keep the colours they have without it
#     (tools/layout_twin.py compares the two builds).
t3d_arg := $(strip $(T3D))
ifneq ($(filter-out 0 1,$(t3d_arg) $(GAME_T3D) $(GAME_T3D_DEFAULT)),)
$(error T3D, GAME_T3D and GAME_T3D_DEFAULT are 0 or 1 (got T3D=$(t3d_arg), GAME_T3D=$(GAME_T3D), GAME_T3D_DEFAULT=$(GAME_T3D_DEFAULT)))
endif
# A game with GAME_T3D := 1 has Tiny3D on in every build: T3D on its command
# line could only name a second, -t3d build directory of the same build (or
# ask for one without Tiny3D, which it cannot have)
ifeq ($(GAME_T3D),1)
ifeq ($(t3d_arg),1)
$(error GAME=$(GAME) has Tiny3D always on (GAME_T3D := 1 in its game.mk): build it without T3D=1)
else ifeq ($(t3d_arg),0)
$(error GAME=$(GAME) draws with Tiny3D (GAME_T3D := 1 in its game.mk): it has no build without it)
endif
endif
T3D_ON  := $(if $(filter 1,$(GAME_T3D)),1,$(if $(t3d_arg),$(t3d_arg),$(t3d_default)))
T3D_DIR := external/tiny3d
T3D_LIB :=
ifeq ($(T3D_ON),1)
# (a clean alone needs no Tiny3D; any other goal, `clean all` included, does)
ifeq ($(wildcard $(T3D_DIR)/Makefile),)
ifneq ($(if $(MAKECMDGOALS),$(filter-out clean,$(MAKECMDGOALS)),all),)
$(error T3D: $(T3D_DIR) is empty: git submodule update --init $(T3D_DIR) (docs/SETUP.md)$(if $(filter 1,$(GAME_T3D)),,$(if $(filter 1,$(t3d_default)),; or build without Tiny3D: make$(if $(filter-out demo,$(GAME)), GAME=$(GAME)) T3D=0,; or build without T3D=1)))
endif
endif
T3D_LIB := build/t3d/libt3d.a
T3D_CFLAGS := -I$(T3D_DIR)/src
endif
CFLAGS += -DENGINE_T3D=$(T3D_ON)
ifeq ($(VALLEY)$(T3D_ON),10)
$(error VALLEY=1 boots into the valley, which is drawn with Tiny3D: $(if $(filter 0,$(t3d_arg)),it has no T3D=0 build (leave T3D=0 out),add T3D=1))
endif
# T3D_KEEP=1 (Tiny3D on): the module's public functions (src/model/model.h,
# model_light.h, model_scenery.h, model_instances.h) are roots of the link, so what they
# reach of Tiny3D is linked as in a game that calls them. A measurement
# build: the layout check needs a twin that contains Tiny3D, and the demo does
# not call it. A function added to those headers goes here too (CI checks)
T3D_KEEP_SYMBOLS := model_start model_release model_pass_begin model_pass_begin_ex model_pass_end model_frame_matrix model_frame_matrices model_matrix_srt model_matrix_st model_matrix_alloc model_matrix_free model_load model_free model_draw model_draw_translucent model_draw_srt model_draw_part model_draw_part_list model_part_find model_part_name model_part_bounds model_part_translucent model_part_material model_part_triangles model_material_find model_set_scroll model_set_material model_draw_outline model_object_draw model_draw_objects model_stats model_scenery_build model_scenery_bytes model_scenery_free model_scenery_select model_scenery_draw model_scenery_draw_translucent model_scenery_reset_levels model_lod_chain_load model_lod_chain_add model_lod_chain_set_ratio model_lod_chain_free model_instances_init model_instances_bytes model_instances_add_model model_instances_add_chain model_instances_add model_instances_set model_instances_show model_instances_remove model_instances_select model_instances_draw model_instances_draw_translucent model_instances_reset_levels model_instances_free model_light_set model_light_reset model_shadow_caster model_shadow_box model_colliders_add model_colliders_remove model_object_collider model_hide_parts model_hidden_parts model_part_next model_part_box model_part_label
ifeq ($(T3D_KEEP),1)
ifeq ($(GAME_T3D),1)
$(error GAME=$(GAME) calls the Tiny3D module (GAME_T3D := 1): it links what it calls, T3D_KEEP is for a game that does not)
endif
ifneq ($(T3D_ON),1)
$(error T3D_KEEP=1 keeps the module of a build with Tiny3D: $(if $(filter 0,$(t3d_arg)),not with T3D=0,add T3D=1))
endif
N64_LDFLAGS += $(addprefix --undefined=,$(T3D_KEEP_SYMBOLS))
endif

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
CFLAGS  += -DENGINE_VALLEY=$(if $(filter 1,$(VALLEY)),1,0)

N64_ROM_TITLE    = "$(GAME_TITLE)"
N64_ROM_SAVETYPE = $(GAME_SAVETYPE)

CFLAGS += -I$(SOURCE_DIR)

# Build options (make VAR=value):
#   SND_OPUS=1   links libdragon's Opus decoder (about 94 KB more RAM) so music
#                encoded with --wav-compress 3 plays (AUDIOCONV_MUSIC_FLAGS
#                below); the audio benchmark then measures Opus too
SND_OPUS ?= 0
CFLAGS += -DSND_ENABLE_OPUS=$(SND_OPUS)

#   HOLD_RELEASE=1  EXPERIMENTAL: the engine's Z clear also ends libdragon's hold on the
#                   frame's RDP commands (engine_clear_z, docs/ENGINE.md "The hold
#                   released"). It raised the benchmark's ceilings; not soaked on the
#                   console yet: for measurements, not for a game. Default 0;
#                   recorded in options.stamp
HOLD_RELEASE ?= 0
ifeq ($(HOLD_RELEASE),1)
CFLAGS += -DENGINE_HOLD_RELEASE=1
endif
#   RDP_SETTLE=0    TEST ONLY: leaves out the RSP's wait after a SYNC_FULL inside a frame
#                   (engine_rdp_settle, D48). A ROM built with it can hang the RDP; it is
#                   the control for the tour's Dialog Soak, which must then hang.
#                   Default 1; recorded in options.stamp
RDP_SETTLE ?= 1
ifeq ($(RDP_SETTLE),0)
CFLAGS += -DENGINE_RDP_SETTLE=0
endif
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
# rewritten only when they change, that every object and the DFS depend on.
# SOURCE_DATE_EPOCH (from the environment) fixes __DATE__ and __TIME__, which
# are compiled into the log's first row: builds that should be compared
# symbol by symbol set the same one (tools/ci_build.sh, tools/layout_twin.py;
# two files compiled in different seconds keep two time strings, 16 bytes
# more of read-only data)
BUILD_OPTIONS := SND_OPUS=$(SND_OPUS) HOLD_RELEASE=$(HOLD_RELEASE) RDP_SETTLE=$(RDP_SETTLE) T3D=$(T3D_ON) SOURCE_DATE_EPOCH=$(SOURCE_DATE_EPOCH) LAYOUT_PAD=$(LAYOUT_PAD)/$(LAYOUT_PAD_TEXT)/$(LAYOUT_PAD_RODATA)/$(LAYOUT_PAD_SBSS)/$(LAYOUT_PAD_BSS) HEAP_PAD=$(HEAP_PAD) REMOTE_POLL=$(REMOTE_POLL)$(if $(filter 1,$(BENCH)), BENCH_KIND=$(BENCH_KINDS) BENCH_VALIDATOR=$(BENCH_VALIDATOR) BENCH_RDPLOG=$(BENCH_RDPLOG) BENCH_SHOTS=$(BENCH_SHOTS)$(if $(filter T3D,$(BENCH_KINDS)), BENCH_T3D_GROUPS=$(BENCH_T3D_GROUPS) BENCH_T3D_LONG=$(BENCH_T3D_LONG) BENCH_T3D_PERCALL=$(BENCH_T3D_PERCALL))$(if $(filter FORMATS,$(BENCH_KINDS)), BENCH_FORMATS_GROUPS=$(BENCH_FORMATS_GROUPS)))$(if $(VALLEY_FX), VALLEY_FX=$(VALLEY_FX))$(if $(VALLEY_SHADOW), VALLEY_SHADOW=$(VALLEY_SHADOW))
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
# Bench = T3D (Phase 4 T2) measures Tiny3D: it exists only with Tiny3D on (the
# demo's default) and only when it is among the kinds (ENGINE_BENCH_T3D:
# another benchmark build with Tiny3D, a twin that must link none of Tiny3D
# through the kind, has none of it), draws up to 256
# objects with a matrix of the frame each in up to 16 passes (the module's
# limits raised for this build), and runs the RSP span's status sampler
# (src/engine/rsp_span.h); BENCH_T3D_GROUPS runs some of its groups,
# BENCH_T3D_LONG one step for 30 s (BENCH_MEASURE_FRAMES raised for it)
ifneq ($(filter T3D,$(BENCH_KINDS)),)
ifneq ($(T3D_ON),1)
$(error BENCH_KIND=T3D measures Tiny3D: $(if $(filter 0,$(t3d_arg)),it has no T3D=0 build (leave T3D=0 out),add T3D=1))
endif
CFLAGS += -DENGINE_BENCH_T3D=1 -DMODEL_FRAME_MATRICES=256 -DMODEL_PASSES_PER_FRAME=16 -DENGINE_RSP_SAMPLER=1
CFLAGS += -DBENCH_T3D_GROUPS=$(BENCH_T3D_GROUPS) -DBENCH_T3D_PERCALL=$(BENCH_T3D_PERCALL)
# Its experiment with the frame's Z clear (bench_t3d.c) diverts libdragon's
# __rdpq_clear_z at link time: no engine file changes, so scene.o and the
# render path's stack frames are those of every other build
N64_LDFLAGS += --wrap=__rdpq_clear_z
ifneq ($(BENCH_T3D_LONG),0)
CFLAGS += -DBENCH_T3D_LONG=$(BENCH_T3D_LONG) -DBENCH_MEASURE_FRAMES=1800
endif
endif
# Bench = Terrain (Phase 4 H1) exists only in a boot benchmark that runs it
# (ENGINE_BENCH_TERRAIN): every other build of the demo links none of the
# height field's code through it (src/scenes/bench_terrain.c)
ifneq ($(filter TERRAIN,$(BENCH_KINDS)),)
CFLAGS += -DENGINE_BENCH_TERRAIN=1
endif
endif

# Sources. The demo: every src/*.c and src/*/*.c (one directory level deep),
# its own files included, linked in the order every demo build before had.
# Another game: the engine's files, then the game's, whose objects go to
# $(BUILD_DIR)/game/ (tools/check_boundary.sh --game-objects game).
# src/model/ is not among them: with Tiny3D on, its objects are packed into
# an archive (MODEL_LIB, below), linked only as far as the game calls them.
ENGINE_SRCS := $(filter-out $(SOURCE_DIR)/scenes/% $(SOURCE_DIR)/model/%,$(wildcard $(SOURCE_DIR)/*/*.c))
ifeq ($(GAME),demo)
SRCS := $(filter-out $(SOURCE_DIR)/model/%,$(wildcard $(SOURCE_DIR)/*.c $(SOURCE_DIR)/*/*.c))
OBJS := $(SRCS:$(SOURCE_DIR)/%.c=$(BUILD_DIR)/%.o)
GAME_OBJS :=
else
GAME_OBJS := $(GAME_SRCS:$(GAME_DIR)/%.c=$(BUILD_DIR)/game/%.o)
OBJS := $(ENGINE_SRCS:$(SOURCE_DIR)/%.c=$(BUILD_DIR)/%.o) $(GAME_OBJS)
endif
$(OBJS): $(OPTIONS_STAMP)

# The module src/model/, an archive like Tiny3D's: an object file is always
# linked whole and its references pull in Tiny3D's members (and the libm ones
# they name, in another order), even where --gc-sections then drops every
# function; an archive member is linked only when the game calls into it, so
# a game with Tiny3D on that never calls the module is its twin's image
MODEL_OBJS :=
MODEL_LIB  :=
ifeq ($(T3D_ON),1)
MODEL_OBJS := $(patsubst $(SOURCE_DIR)/%.c,$(BUILD_DIR)/%.o,$(wildcard $(SOURCE_DIR)/model/*.c))
MODEL_LIB  := $(BUILD_DIR)/model/libmodel.a
$(MODEL_OBJS): $(OPTIONS_STAMP)
$(MODEL_LIB): $(MODEL_OBJS)
	@echo "    [AR] $@"
	@rm -f $@ && $(N64_AR) rcsD $@ $^
endif

# Tiny3D's headers: the module's objects and the game's own (the demo's are
# src/main.c and src/scenes/), no other engine directory
ifeq ($(T3D_ON),1)
# The module is cold code (a pass and a few calls per frame): built for size,
# which keeps it inside its static RAM budget (-Os after n64.mk's -O2 wins;
# every other flag of the build stays)
$(BUILD_DIR)/model/%.o: CFLAGS += $(T3D_CFLAGS) -Os
ifeq ($(GAME),demo)
$(BUILD_DIR)/main.o: CFLAGS += $(T3D_CFLAGS)
$(BUILD_DIR)/scenes/%.o: CFLAGS += $(T3D_CFLAGS)
else
$(BUILD_DIR)/game/%.o: CFLAGS += $(T3D_CFLAGS)
endif
# The library, rebuilt when a source of Tiny3D's, the script or the installed
# libdragon is newer (tools/t3d_build.sh; its generated headers are outputs)
T3D_SRCS := $(filter-out %/rsp_tiny3d.h %/rsp_tinypx.h,$(wildcard $(T3D_DIR)/Makefile \
            $(T3D_DIR)/src/t3d/*.c $(T3D_DIR)/src/t3d/*.h $(T3D_DIR)/src/t3d/rsp/*.S \
            $(T3D_DIR)/src/t3d/rsp/*.inc $(T3D_DIR)/src/t3d/rsp/*.rspl $(T3D_DIR)/src/t3d/rsp/inc/*))
$(T3D_LIB): $(T3D_SRCS) tools/t3d_build.sh $(N64_LIBDIR)/libdragon.a
	@bash tools/t3d_build.sh lib
endif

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

# Terrain: <assets>/terrain/*.json -> <fs>/terrain/*.hf (tools/heightfield_build.py,
# the HFD1 format; docs/TERRAIN.md), loaded with
# heightfield_load("rom:/terrain/<name>.hf"). A source in Blender units becomes
# MODEL_SCALE engine units per unit, as the models do (a changed MODEL_SCALE
# rebuilds every field: the stamp); the tool's limits come from heightfield.h.
assets_terrain_json = $(wildcard $(GAME_ASSETS)/terrain/*.json)
assets_terrain      = $(addprefix $(GAME_FS)/terrain/,$(notdir $(assets_terrain_json:%.json=%.hf)))

# Animated sprite sheets: <assets>/anim/*.json -> <fs>/anim/*.anim
# (tools/anim_build.py, the ANM1 format; docs/SPRITE_ANIM.md), loaded with
# anim_sheet_load("rom:/anim/<name>.anim"). The sheet's image is an ordinary
# sprite (<assets>/<image>.png and its .mksprite sidecar); the tool checks the
# frame grid against it and the clips against the limits in anim_sprite.h, so
# a sheet is rebuilt when any sprite source changes.
assets_anim_json = $(wildcard $(GAME_ASSETS)/anim/*.json)
assets_anim      = $(addprefix $(GAME_FS)/anim/,$(notdir $(assets_anim_json:%.json=%.anim)))

# Light probes: <assets>/probes/*.json -> <fs>/probes/*.lpb (tools/probe_build.py,
# the LPB1 format; docs/LIGHTING.md "Light probes"), loaded with
# light_probe_load("rom:/probes/<name>.lpb"). Baked in Blender by
# tools/blender_bake_light.py --probes (Blender never runs here); the tool checks
# a set against the limits in src/render/light_probe.h and fails the build with
# the JSON location of a mistake.
assets_probe_json = $(wildcard $(GAME_ASSETS)/probes/*.json)
assets_probe      = $(addprefix $(GAME_FS)/probes/,$(notdir $(assets_probe_json:%.json=%.lpb)))

# Tiny3D models: <assets>/models/*.glb (Blender + Fast64, committed; Blender
# never runs here) -> rom:/models/<name>.t3dm, in builds with Tiny3D on only
# (docs/ASSET_PIPELINE.md). tools/model_check.py checks each .glb (an error
# names the object, the material and the Blender setting), Tiny3D's importer
# gltf_to_t3d converts it with MODEL_SCALE engine units per Blender unit, then
# the checker reads the result (MODEL rows) and the budget over all models
# (<assets>/models/budget.json, optional). The importer is run from the
# repository with --asset-path=<assets>, so a material's foo.png becomes the
# game's ordinary sprite rom:/foo.sprite. The .t3dm files are built under
# $(GAME_BUILD)/t3d-fs/, not into the game's filesystem folder, and staged into
# the ROMs of Tiny3D builds only: a build without Tiny3D (which could not draw
# them) packs none, whatever was built before it, and notes that it skips them.
# A game sets MODEL_SCALE in its game.mk (an integer; all of its models)
MODEL_SCALE      ?= 64
assets_model_glb  = $(wildcard $(GAME_ASSETS)/models/*.glb)
MODEL_BUDGET      = $(wildcard $(GAME_ASSETS)/models/budget.json)
MODEL_FS         := $(GAME_BUILD)/t3d-fs
T3D_IMPORTER     := $(T3D_DIR)/tools/gltf_importer/gltf_to_t3d
assets_model     :=
ifeq ($(T3D_ON),1)
assets_model      = $(addprefix $(MODEL_FS)/models/,$(notdir $(assets_model_glb:%.glb=%.t3dm)))
else ifneq ($(assets_model_glb),)
ifeq ($(filter clean,$(MAKECMDGOALS)),)
$(info     [MODEL] note: $(words $(assets_model_glb)) model(s) in $(GAME_ASSETS)/models/ not built: Tiny3D is off$(if $(filter 0,$(t3d_arg)), (T3D=0), (T3D=1, or GAME_T3D_DEFAULT := 1 or GAME_T3D := 1 in the game.mk)); docs/ASSET_PIPELINE.md)
endif
endif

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

# A limit raised with -DHEIGHTFIELD_MAX_*=N in CFLAGS (a game's game.mk) is
# handed to the tool too, so it accepts what the loader will.
TERRAIN_DEFINES := $(patsubst -D%,--define %,$(filter -DHEIGHTFIELD_%,$(CFLAGS)))
ifneq ($(assets_terrain),)
TERRAIN_STAMP := $(GAME_BUILD)/terrain.stamp
TERRAIN_STAMP_TEXT := $(strip scale=$(MODEL_SCALE) $(TERRAIN_DEFINES))
ifneq ($(file <$(TERRAIN_STAMP)),$(TERRAIN_STAMP_TEXT))
$(shell mkdir -p $(GAME_BUILD))
$(file >$(TERRAIN_STAMP),$(TERRAIN_STAMP_TEXT))
endif
endif
$(GAME_FS)/terrain/%.hf: $(GAME_ASSETS)/terrain/%.json tools/heightfield_build.py src/collision/heightfield.h $(TERRAIN_STAMP)
	@mkdir -p $(dir $@)
	@echo "    [TERRAIN] $@"
	@python3 tools/heightfield_build.py "$<" -o $@ --scale $(MODEL_SCALE) $(TERRAIN_DEFINES)

$(GAME_FS)/anim/%.anim: $(GAME_ASSETS)/anim/%.json tools/anim_build.py src/render/anim_sprite.h $(assets_png) $(assets_mksprite)
	@mkdir -p $(dir $@)
	@echo "    [ANIM] $@"
	@python3 tools/anim_build.py "$<" -o $@ --assets $(GAME_ASSETS)

$(GAME_FS)/probes/%.lpb: $(GAME_ASSETS)/probes/%.json tools/probe_build.py src/render/light_probe.h
	@mkdir -p $(dir $@)
	@echo "    [PROBES] $@"
	@python3 tools/probe_build.py "$<" -o $@

# Tiny3D models (above). The importer is Tiny3D's, built by tools/t3d_build.sh
# in the submodule's tree (its Makefile does not see a header change: the
# touch keeps the binary newer than its sources once it was asked to build).
# A changed MODEL_SCALE rebuilds every model (the stamp)
ifneq ($(assets_model),)
MODEL_STAMP   := $(MODEL_FS)/model.stamp
MODEL_OPTIONS := scale=$(MODEL_SCALE) sprite=$(MKSPRITE_FLAGS)
ifneq ($(file <$(MODEL_STAMP)),$(MODEL_OPTIONS))
$(shell mkdir -p $(MODEL_FS))
$(file >$(MODEL_STAMP),$(MODEL_OPTIONS))
endif
model_check = python3 tools/model_check.py --assets $(GAME_ASSETS) --scale $(MODEL_SCALE) \
              --sprite-flags "$(MKSPRITE_FLAGS)" $(if $(MODEL_BUDGET),--budget $(MODEL_BUDGET))
# Every PNG under the assets folder, not only its top level: the importer finds a
# texture by name anywhere in that tree, so a file of the same name added in a
# subfolder changes what it would take (the checker refuses the ambiguity)
assets_png_tree := $(shell find $(GAME_ASSETS) -type f -name '*.png' 2>/dev/null)
T3D_IMPORTER_SRCS := $(wildcard $(T3D_DIR)/tools/gltf_importer/Makefile $(T3D_DIR)/tools/gltf_importer/src/*.cpp \
                     $(T3D_DIR)/tools/gltf_importer/src/*.h $(T3D_DIR)/tools/gltf_importer/src/*/*.cpp \
                     $(T3D_DIR)/tools/gltf_importer/src/*/*.h)
$(T3D_IMPORTER): $(T3D_IMPORTER_SRCS) tools/t3d_build.sh
	@bash tools/t3d_build.sh importer && touch $@

$(MODEL_FS)/models/%.t3dm: $(GAME_ASSETS)/models/%.glb $(T3D_IMPORTER) tools/model_check.py $(MODEL_STAMP) \
                           $(MODEL_BUDGET) $(assets_png_tree) $(assets_mksprite)
	@mkdir -p $(dir $@)
	@echo "    [MODEL] $@"
	@$(model_check) -q "$<"
	@$(T3D_IMPORTER) "$<" "$@.tmp" --asset-path=$(GAME_ASSETS) --base-scale=$(MODEL_SCALE) > "$@.log" 2>&1 \
		|| { cat "$@.log"; rm -f "$@.tmp"; echo "gltf_to_t3d failed on $<"; exit 1; }
	@$(model_check) --t3dm "$@.tmp" "$<" || { rm -f "$@.tmp"; exit 1; }
	@mv "$@.tmp" $@ && rm -f "$@.log"

# The budget over all of the game's models ("total" in budget.json), once per variant
MODEL_CHECKED := $(BUILD_DIR)/models.checked
$(MODEL_CHECKED): $(assets_model) $(MODEL_BUDGET) tools/model_check.py
	@$(model_check) --total --t3dm-dir $(MODEL_FS)/models $(assets_model_glb)
	@touch $@
endif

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
# missing. tools/hot_text.py and tools/hot_data.py check the result. The same
# script places Tiny3D and src/model/ last in each output section
# (src/engine/tail.ld; empty parts in a build without them).
ENGINE_LD    := $(BUILD_DIR)/engine.ld
HOT_TEXT_LD  := $(SOURCE_DIR)/engine/hot_text.ld
HOT_DATA_LD  := $(SOURCE_DIR)/engine/hot_data.ld
TAIL_LD      := $(SOURCE_DIR)/engine/tail.ld
ENGINE_LD_AWK := $(SOURCE_DIR)/engine/engine_ld.awk
N64_LDFLAGS  := $(subst -Tn64.ld,-T$(ENGINE_LD),$(N64_LDFLAGS))

$(ENGINE_LD): $(N64_LIBDIR)/n64.ld $(HOT_TEXT_LD) $(HOT_DATA_LD) $(TAIL_LD) $(ENGINE_LD_AWK)
	@mkdir -p $(dir $@)
	@echo "    [LDSCRIPT] $@"
	@awk -v hot_text="$(HOT_TEXT_LD)" -v hot_data="$(HOT_DATA_LD)" -v tail="$(TAIL_LD)" -f $(ENGINE_LD_AWK) \
		$(N64_LIBDIR)/n64.ld > $@.tmp && mv $@.tmp $@

$(ROM_NAME).z64: $(BUILD_DIR)/$(ROM_NAME).dfs $(ROM_STAMP)

$(BUILD_DIR)/$(ROM_NAME).dfs: $(assets_conv) $(assets_sfx_wav64) $(assets_music_wav64) $(assets_music_xm64) $(assets_font64) $(assets_dialog) $(assets_mesh) $(assets_anim) $(assets_probe) $(assets_terrain) \
                              $(assets_model) $(MODEL_CHECKED) $(debug_assets) $(OPTIONS_STAMP) | $(N64_MKDFS_ROOT)
ifneq ($(BUILD)$(if $(assets_model),+models),release)
	@mkdir -p $(dir $@)
	@echo "    [DFS] $@"
	@rm -rf $(DFS_STAGE) && mkdir -p $(DFS_STAGE)
	@cp -r $(N64_MKDFS_ROOT)/. $(DFS_STAGE)/
	$(if $(debug_assets),@cd $(DEBUG_FS) && cp --parents $(patsubst $(DEBUG_FS)/%,%,$(debug_assets)) $(abspath $(DFS_STAGE))/)
	$(if $(assets_model),@mkdir -p $(DFS_STAGE)/models && cp $(assets_model) $(DFS_STAGE)/models/)
	@$(N64_MKDFS) $@ "$(DFS_STAGE)" >/dev/null
endif
# (release without models: n64.mk's rule packs $(N64_MKDFS_ROOT), i.e. the
# game's asset output; debug builds, and release builds with Tiny3D models,
# pack a staging copy of it with their extra files)

# A game without a single asset still gets a (nearly empty) ROM filesystem.
# Its own rule, after the recipe above: a rule placed between a target and
# its recipe takes the recipe's lines as its own
$(N64_MKDFS_ROOT):
	@mkdir -p $@

# (Tiny3D on: n64.mk links the .a prerequisites after the objects, in this
# order, and before libdragon: the module, which calls Tiny3D, which calls
# libdragon)
$(BUILD_DIR)/$(ROM_NAME).elf: $(OBJS) $(ENGINE_LD) $(MODEL_LIB) $(T3D_LIB)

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
# (<rom>[-debug][-bench][-tour][-showcase][-valley][-t3d|-t3dkeep|-plain].z64), not a pattern that could
# match another game's. Tiny3D's own build output (build/t3d/, shared by every
# game) stays: tools/t3d_build.sh clean
rom_variants = $(foreach d,X -debug,$(foreach b,X -bench,$(foreach t,X -tour,$(foreach s,X -showcase,$(foreach v,X -valley,$(foreach k,X -t3d -t3dkeep -plain,$(d)$(b)$(t)$(s)$(v)$(k)))))))
GAME_ROMS    = $(foreach v,$(rom_variants),$(GAME_ROM)$(subst X,,$(v)).z64)
ifeq ($(GAME),demo)
clean:
	rm -rf build/debug build/debug-* build/release build/release-* build/t3d-fs $(GAME_ROMS) *.elf *.dfs filesystem/*.sprite filesystem/audio filesystem/fonts filesystem/dialog filesystem/meshes filesystem/anim filesystem/probes filesystem/terrain
else
clean:
	rm -rf $(GAME_BUILD) $(GAME_ROMS)
endif

.PHONY: all clean

# Host unit tests for the engine's pure-logic modules (ROADMAP_v2 P1.9).
#
#   libdragon exec make -C tests/host run      # inside the build container (has gcc)
#   make -C tests/host run                     # any machine with gcc / clang
#
# Modules are compiled against tests/host/shim/libdragon.h instead of the real
# libdragon, so only code without rendering/RSP dependencies belongs here.
#
# A new test file needs no entry here: every test_<name>.c is compiled, and
# its entry point run_<name>_tests() is called through the generated suite
# list (build/suites.inc, see test_main.c). The engine module it tests gets
# one line in ENGINE_SRCS, kept in alphabetical order so that two branches
# adding modules rarely touch the same line.

CC      ?= gcc
SRC     := ../../src
BUILD   := build
CFLAGS  := -std=gnu17 -Wall -Werror -O1 -g -I shim -I $(SRC) -I . -I $(BUILD) -DENGINE_STATS=1 -DHEIGHTFIELD_TEST_HOOKS
LDLIBS  := -lm

ENGINE_SRCS := \
	$(SRC)/audio/snd_mix.c \
	$(SRC)/collision/collision.c \
	$(SRC)/collision/heightfield.c \
	$(SRC)/collision/heightfield_load.c \
	$(SRC)/collision/walker.c \
	$(SRC)/debug/debug_menu_items.c \
	$(SRC)/debug/frametime.c \
	$(SRC)/debug/stats.c \
	$(SRC)/dialog/dialog.c \
	$(SRC)/engine/display_opts.c \
	$(SRC)/engine/engine_setup.c \
	$(SRC)/engine/instance_table.c \
	$(SRC)/engine/rsp_span_track.c \
	$(SRC)/input/action.c \
	$(SRC)/input/pad.c \
	$(SRC)/model/model_instances_pick.c \
	$(SRC)/model/model_ring.c \
	$(SRC)/model/model_scenery_pick.c \
	$(SRC)/model/model_select.c \
	$(SRC)/physics/physics.c \
	$(SRC)/render/anim_sprite.c \
	$(SRC)/render/atmosphere_preset.c \
	$(SRC)/render/camera.c \
	$(SRC)/render/camera_limits.c \
	$(SRC)/render/draw_order.c \
	$(SRC)/render/instance.c \
	$(SRC)/render/light_anim.c \
	$(SRC)/render/light_probe.c \
	$(SRC)/render/lighting.c \
	$(SRC)/render/material_fx.c \
	$(SRC)/render/mesh_build.c \
	$(SRC)/render/mesh_defs.c \
	$(SRC)/render/mesh_load.c \
	$(SRC)/render/mesh_lod.c \
	$(SRC)/render/mesh_textures.c \
	$(SRC)/render/palette.c \
	$(SRC)/render/particle.c \
	$(SRC)/render/postfx_grade.c \
	$(SRC)/render/sky_band.c \
	$(SRC)/render/texture_format.c \
	$(SRC)/render/tmem.c \
	$(SRC)/scene/scene_objects.c \
	$(SRC)/scene/scene_reset.c \
	$(SRC)/scenes/asset_view.c \
	$(SRC)/scenes/demo_controls.c \
	$(SRC)/scenes/game_settings.c \
	$(SRC)/scenes/showcase_view.c \
	$(SRC)/ui/menu.c \
	$(SRC)/ui/settings.c \
	$(SRC)/ui/ui_blit.c

# test_main.c and every suite test_<name>.c
TEST_SRCS := $(sort $(wildcard test_*.c)) shim/shim.c
SUITES    := $(filter-out main,$(patsubst test_%.c,%,$(sort $(wildcard test_*.c))))

OBJS := $(patsubst %.c,$(BUILD)/%.o,$(notdir $(TEST_SRCS) $(ENGINE_SRCS)))
vpath %.c . shim $(sort $(dir $(ENGINE_SRCS)))

all: $(BUILD)/run_tests

# One SUITE(<name>) line per test file; rewritten only when the list changes
SUITES_INC := $(BUILD)/suites.inc
$(SUITES_INC): FORCE | $(BUILD)
	@printf 'SUITE(%s)\n' $(SUITES) > $@.tmp
	@cmp -s $@.tmp $@ && rm $@.tmp || mv $@.tmp $@
$(BUILD)/test_main.o: $(SUITES_INC)

# -MMD: each object also lists the headers it included, so a header change
# (a struct layout) rebuilds every test object that uses it
$(BUILD)/%.o: %.c | $(BUILD)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

-include $(OBJS:.o=.d)

$(BUILD)/run_tests: $(OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDLIBS)

$(BUILD):
	mkdir -p $@

# The dialog tests load a bank compiled from JSON by the real tool
DIALOG_BANK := $(BUILD)/test_dialog.dlg
$(DIALOG_BANK): data/test_dialog.json ../../tools/dialog_build.py $(SRC)/dialog/dialog.h $(SRC)/ui/ui_layer.h | $(BUILD)
	python3 ../../tools/dialog_build.py $< -o $@

# The mesh loader tests load MSH1 files built by the real tool: every
# committed assets/meshes/*.json (the four built-in shapes, and the scenes'
# meshes the placement model of test_mesh_pool.c loads; textures from
# assets/), the fixtures from data/ (their textures from data/).
# test_mesh_load.c writes its JSON dump of mesh_defs.c into $(MESH_DUMP),
# test_mesh_pool.c its placement model into $(BUILD)/mesh_heap.csv.
MESH_TOOL     := ../../tools/mesh_build.py
MESH_DEPS     := $(MESH_TOOL) $(SRC)/render/mesh.h $(SRC)/engine/hot.h
MESH_SHAPES   := $(patsubst ../../assets/meshes/%.json,$(BUILD)/mesh/%.mesh,$(wildcard ../../assets/meshes/*.json))
MESH_FIXTURES := $(patsubst data/%.json,$(BUILD)/mesh/%.mesh,$(wildcard data/test_mesh_*.json))
MESH_DUMP     := $(BUILD)/mesh_dump
$(MESH_SHAPES): $(BUILD)/mesh/%.mesh: ../../assets/meshes/%.json $(MESH_DEPS) $(wildcard ../../assets/*.png) \
		$(wildcard ../../assets/*.mksprite)
	@mkdir -p $(dir $@)
	python3 $(MESH_TOOL) $< -o $@
$(MESH_FIXTURES): $(BUILD)/mesh/%.mesh: data/%.json $(MESH_DEPS) $(wildcard data/*.png) $(wildcard data/*.mksprite)
	@mkdir -p $(dir $@)
	python3 $(MESH_TOOL) --assets data $< -o $@
$(MESH_DUMP):
	mkdir -p $@

# The sprite animation tests load ANM1 sheets built by the real tool: the
# placeholder sheet from the committed assets/anim/flipbook.json, and the
# fixtures data/test_anim_*.json, which cut the placeholder's image into other
# grids (their image from assets/ too)
ANIM_TOOL     := ../../tools/anim_build.py
ANIM_DEPS     := $(ANIM_TOOL) $(SRC)/render/anim_sprite.h ../../assets/flipbook.png ../../assets/flipbook.mksprite
ANIM_SHEETS   := $(BUILD)/anim/flipbook.anim
ANIM_FIXTURES := $(patsubst data/%.json,$(BUILD)/anim/%.anim,$(wildcard data/test_anim_*.json))
$(ANIM_SHEETS): $(BUILD)/anim/%.anim: ../../assets/anim/%.json $(ANIM_DEPS)
	@mkdir -p $(dir $@)
	python3 $(ANIM_TOOL) $< -o $@
$(ANIM_FIXTURES): $(BUILD)/anim/%.anim: data/%.json $(ANIM_DEPS)
	@mkdir -p $(dir $@)
	python3 $(ANIM_TOOL) --assets ../../assets $< -o $@

# The height field tests load files built by the real tool from the fixtures
# data/test_hf_*.json (Blender units, MODEL_SCALE 64)
HF_TOOL     := ../../tools/heightfield_build.py
HF_FIXTURES := $(patsubst data/%.json,$(BUILD)/terrain/%.hf,$(wildcard data/test_hf_*.json))
$(HF_FIXTURES): $(BUILD)/terrain/%.hf: data/%.json $(HF_TOOL) $(SRC)/collision/heightfield.h
	@mkdir -p $(dir $@)
	python3 $(HF_TOOL) $< -o $@ --scale 64

# The light-probe tests load LPB1 sets built by the real tool from the
# fixtures data/test_probe_*.json
PROBE_TOOL     := ../../tools/probe_build.py
PROBE_FIXTURES := $(patsubst data/%.json,$(BUILD)/probe/%.lpb,$(wildcard data/test_probe_*.json))
$(PROBE_FIXTURES): $(BUILD)/probe/%.lpb: data/%.json $(PROBE_TOOL) $(SRC)/render/light_probe.h
	@mkdir -p $(dir $@)
	python3 $(PROBE_TOOL) $< -o $@

run: $(BUILD)/run_tests $(DIALOG_BANK) $(MESH_SHAPES) $(MESH_FIXTURES) $(ANIM_SHEETS) $(ANIM_FIXTURES) $(PROBE_FIXTURES) $(HF_FIXTURES) \
		| $(MESH_DUMP)
	./$(BUILD)/run_tests

clean:
	rm -rf $(BUILD)

FORCE:
.PHONY: all run clean FORCE

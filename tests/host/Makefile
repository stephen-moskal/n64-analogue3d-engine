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
CFLAGS  := -std=gnu17 -Wall -Werror -O1 -g -I shim -I $(SRC) -I . -I $(BUILD) -DENGINE_STATS=1
LDLIBS  := -lm

ENGINE_SRCS := \
	$(SRC)/audio/snd_mix.c \
	$(SRC)/collision/collision.c \
	$(SRC)/debug/frametime.c \
	$(SRC)/debug/stats.c \
	$(SRC)/dialog/dialog.c \
	$(SRC)/input/action.c \
	$(SRC)/input/pad.c \
	$(SRC)/physics/physics.c \
	$(SRC)/render/camera.c \
	$(SRC)/render/mesh_build.c \
	$(SRC)/render/mesh_defs.c \
	$(SRC)/render/particle.c \
	$(SRC)/scene/scene_objects.c \
	$(SRC)/scenes/demo_controls.c \
	$(SRC)/ui/menu.c \
	$(SRC)/ui/settings.c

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
$(DIALOG_BANK): data/test_dialog.json ../../tools/dialog_build.py | $(BUILD)
	python3 ../../tools/dialog_build.py $< -o $@

run: $(BUILD)/run_tests $(DIALOG_BANK)
	./$(BUILD)/run_tests

clean:
	rm -rf $(BUILD)

FORCE:
.PHONY: all run clean FORCE

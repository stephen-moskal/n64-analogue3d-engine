# The valley grey-box's build settings (the Makefile, "The game"): one scene
# that measures the second showcase's valley as blocks (docs/SHOWCASE2.md).
# Its model is assets/models/valley.glb (assets/blender/valley.py), built into
# rom:/models/valley.t3dm; its ROMs are valley-debug.z64 and valley.z64.
# VALLEY_AA=1, VALLEY_DITHER=1 and VALLEY_UNLIT=1 on the make line build the
# variants valley_scene.c describes (a clean build each: they are not in the
# options stamp).

GAME_TITLE ?= Valley Greybox

GAME_T3D := 1

ifeq ($(VALLEY_AA),1)
CFLAGS += -DVALLEY_AA=1
endif
ifeq ($(VALLEY_DITHER),1)
CFLAGS += -DVALLEY_DITHER=1
endif
ifeq ($(VALLEY_UNLIT),1)
CFLAGS += -DVALLEY_UNLIT=1
endif

# The valley grey-box's build settings (the Makefile, "The game"): one scene
# that measures the second showcase's valley as blocks (docs/SHOWCASE2.md).
# Its model is assets/models/valley.glb (assets/blender/valley.py), built into
# rom:/models/valley.t3dm; its ROMs are valley-debug.z64 and valley.z64.
# Its models: valley_art (the art pass, the default) and valley (the blocks:
# VALLEY_BLOCKS=1). VALLEY_CULL=0, VALLEY_LOD=0, VALLEY_AA=1, VALLEY_DITHER=1 and VALLEY_UNLIT=0/1 on the make line build the
# variants valley_scene.c describes (a clean build each: they are not in the
# options stamp).

GAME_TITLE ?= Valley Greybox

GAME_T3D := 1

ifeq ($(VALLEY_BLOCKS),1)
CFLAGS += -DVALLEY_BLOCKS=1
endif
ifeq ($(VALLEY_AA),1)
CFLAGS += -DVALLEY_AA=1
endif
ifeq ($(VALLEY_DITHER),1)
CFLAGS += -DVALLEY_DITHER=1
endif
ifneq ($(VALLEY_CULL),)
CFLAGS += -DVALLEY_CULL=$(VALLEY_CULL)
endif
ifneq ($(VALLEY_LOD),)
CFLAGS += -DVALLEY_LOD=$(VALLEY_LOD)
endif
ifneq ($(VALLEY_UNLIT),)
CFLAGS += -DVALLEY_UNLIT=$(VALLEY_UNLIT)
endif

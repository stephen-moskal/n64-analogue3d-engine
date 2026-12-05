# The valley's build settings (the Makefile, "The game"): the second showcase's
# shrine valley as a Tiny3D model, to walk through and to measure
# (docs/SHOWCASE2.md). Its models are assets/models/valley_art.glb (the art
# pass; assets/blender/valley_art.py, which also writes valley_ground.inc) and
# valley.glb (the blocks of the first measurement: VALLEY_BLOCKS=1), built into
# rom:/models/; the relic is the CPU path's (assets/meshes/relic_cube.json and
# its six face sprites, copies of the demo's). ROMs: valley-debug.z64, valley.z64.

GAME_TITLE ?= Valley

GAME_T3D := 1

# The options' build-time defaults and the measuring switch (valley.h); not in
# the options stamp: touch valley_scene.c and main.c, or build clean, after changing one
VALLEY_FLAGS := BLOCKS MEASURE AA DITHER CULL LOD LIT
CFLAGS += $(foreach f,$(VALLEY_FLAGS),$(if $(VALLEY_$(f)),-DVALLEY_$(f)=$(VALLEY_$(f))))

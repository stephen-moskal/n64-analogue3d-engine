# The terrain example's build settings (the Makefile, "The game"). Its
# sources are the .c files here, its assets one height field
# (assets/terrain/hills.json, built into rom:/terrain/hills.hf by
# tools/heightfield_build.py; made in Blender by assets/blender/hills.py and
# tools/blender_heightfield.py, docs/TERRAIN.md) beside the engine's two UI
# fonts, and its ROMs are terrain-debug.z64 and terrain.z64. The field is in
# the engine's units at the default MODEL_SCALE (64 per Blender unit).

GAME_TITLE ?= Terrain Example

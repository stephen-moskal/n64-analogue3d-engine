# The Tiny3D example's build settings (the Makefile, "The game"). Its sources
# are the .c files here, it has no assets of its own (its ROM filesystem holds
# the engine's two UI fonts), and its ROMs are t3d-debug.z64 and t3d.z64.

GAME_TITLE ?= Tiny3D Example

# The game draws with Tiny3D (example_scene.c): the module src/model/ and the
# library are built and linked, and Tiny3D's headers are on this game's
# include path (docs/RENDER_PATHS.md, "Switching Tiny3D on").
GAME_T3D := 1

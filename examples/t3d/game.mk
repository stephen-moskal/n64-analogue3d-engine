# The Tiny3D example's build settings (the Makefile, "The game"). Its sources
# are the .c files here, its assets three models (assets/models/lantern.glb,
# pane.glb and gate.glb, built into rom:/models/*.t3dm, docs/ASSET_PIPELINE.md),
# their textures (assets/lantern_stone.png, pane_water.png) and the lantern's
# shadow proxy (assets/meshes/lantern_proxy.json, a runtime mesh built into
# rom:/meshes/lantern_proxy.mesh, exported at --scale 64: docs/MODELS.md,
# "Shadows of models"), beside the engine's two UI fonts, and its ROMs are
# t3d-debug.z64 and t3d.z64. Its models are in the engine's units at the
# default MODEL_SCALE (64 per Blender unit)

GAME_TITLE ?= Tiny3D Example

# The game draws with Tiny3D (example_scene.c): the module src/model/ and the
# library are built and linked, and Tiny3D's headers are on this game's
# include path (docs/RENDER_PATHS.md, "Switching Tiny3D on").
GAME_T3D := 1

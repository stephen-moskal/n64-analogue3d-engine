# The materials example's build settings (the Makefile, "The game";
# docs/MATERIALS.md). Its sources are the .c files here, its assets two models
# (assets/models/gallery.glb: one object per material class on a floor;
# layers.glb: one flat layer per class, which the tour measures) and their
# textures (assets/gal_*.png with their .mksprite sidecars), made by
# assets/blender/gallery.py. Its ROMs are materials-debug.z64 and
# materials.z64; make GAME=examples/materials TOUR=1 builds the unattended
# tour that pictures and measures every class (materials-debug-tour.z64).

GAME_TITLE ?= Tiny3D Materials

# The game draws with Tiny3D: the module src/model/ and the library are built
# and linked (docs/RENDER_PATHS.md, "Switching Tiny3D on")
GAME_T3D := 1

# The lighting example's build settings (the Makefile, "The game"). Its sources
# are the .c files here; its assets two Tiny3D models (assets/models/room.glb,
# its light baked by tools/blender_bake_light.py, and figure.glb), their two
# textures (assets/lighting_floor.png, lighting_wall.png) and the light probes
# baked with the room (assets/probes/room.json, built into rom:/probes/room.lpb
# by tools/probe_build.py); assets/blender/room.py makes them all (its
# docstring has the chain). Its ROMs are lighting-debug.z64 and lighting.z64.

GAME_TITLE ?= Lighting Example

# The game draws with Tiny3D (court_scene.c): the module src/model/ and the
# library are built and linked (docs/RENDER_PATHS.md, "Switching Tiny3D on")
GAME_T3D := 1

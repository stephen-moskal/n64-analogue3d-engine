"""The lighting example's part of the cache-layout checks (tools/hot_text.py,
tools/hot_data.py with HOT_GAME_FILE=examples/lighting/hot_game.py; the format
is explained in tools/hot_game.py, the demo game's).

It has no pinned code of the CPU path: the engine draws its orb in its own
pinned object loop (scene_draw_objects). Its loop over the Tiny3D figures
(court_scene.c, draw_figures) is marked MODEL_HOT_LOOP and checked with the
model block, which takes every function it finds there.
"""

# The engine phase this game draws: the mesh (the orb), never the floor,
# shadows or particles (the linker drops those functions, a note)
PHASES_USED = ["mesh"]

ROOTS = {}
VARIANTS = {}
CHAINS = {}

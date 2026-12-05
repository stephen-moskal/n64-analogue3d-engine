"""The Tiny3D example's part of the cache-layout checks (tools/hot_text.py,
tools/hot_data.py with HOT_GAME_FILE=examples/t3d/hot_game.py; the format is
explained in tools/hot_game.py, the demo game's).

It has no pinned code: the engine draws its pillar in its own pinned object
loop (scene_draw_objects), and the Tiny3D pass (src/model/) is cold code that
runs once a frame, before the CPU path, never between two of its triangles.
"""

# The engine phases this game draws: the mesh (the pillar) and the floor,
# never shadows or particles (the linker drops those functions, a note)
PHASES_USED = ["mesh", "floor"]

ROOTS = {}
VARIANTS = {}
# The scene callback that draws the floor (after the Tiny3D pass): its stack
# frame lies above the floor phase's code
CHAINS = {"floor": [["example_draw"]]}

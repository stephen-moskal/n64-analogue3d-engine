"""The materials example's part of the cache-layout checks (tools/hot_text.py,
tools/hot_data.py with HOT_GAME_FILE=examples/materials/hot_game.py; the format
is explained in tools/hot_game.py, the demo game's).

It has no pinned code and draws nothing on the CPU path but its text: every
model is drawn by Tiny3D through the module (src/model/), whose per-object code
the engine pins itself (the phase "model").
"""

# No engine phase of the CPU path: no mesh, floor, shadow or particle
PHASES_USED = []

ROOTS = {}
VARIANTS = {}
CHAINS = {}

"""The terrain example's part of the cache-layout checks (tools/hot_text.py,
tools/hot_data.py with HOT_GAME_FILE=examples/terrain/hot_game.py; the format
is explained in tools/hot_game.py, the demo game's).

It has no pinned code and no drawing callback: the engine draws its terrain
tiles, pillars, slabs, walker and ball in its own pinned object loop
(scene_draw_objects). The height field, the walker and the physics run in the
scene's update, and the field's debug drawing in its post-draw: cold code,
never between two triangles of a phase.
"""

# The engine phases this game draws: the mesh alone (no floor, shadows or
# particles: the linker drops those functions, a note)
PHASES_USED = ["mesh"]

ROOTS = {}
VARIANTS = {}
CHAINS = {}

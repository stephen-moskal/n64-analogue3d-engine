"""The minimal example's part of the cache-layout checks (tools/hot_text.py,
tools/hot_data.py with HOT_GAME_FILE=examples/minimal/hot_game.py; the format
is explained in tools/hot_game.py, the demo game's).

It has no pinned code: the engine draws its objects and their shadows in its
own pinned loops (scene_draw_objects, scene_shadow_casters), so the engine's
roots are all there is to check. A game whose scenes add pinned per-object
loops of their own (ENGINE_HOT_LOOP, ENGINE_HOT_HEAD in src/engine/hot.h)
lists them here.
"""

# The engine phases this game draws: the mesh, the floor and the shadows,
# never particles (the linker drops those functions, a note). For a phase
# listed here a missing engine function fails the check, so a renamed one is
# caught for this game too
PHASES_USED = ["mesh", "floor", "shadow"]

ROOTS = {}
VARIANTS = {}
# The scene callback that draws the floor and calls the shadow pass: its stack
# frame lies above those phases' code
CHAINS = {"floor": [["minimal_draw"]], "shadow": [["minimal_draw"]]}

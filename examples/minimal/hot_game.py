"""The minimal example's part of the cache-layout checks (tools/hot_text.py,
tools/hot_data.py with HOT_GAME_FILE=examples/minimal/hot_game.py; the format
is explained in tools/hot_game.py, the demo game's).

It has no pinned code: a scene that draws a handful of objects through the
engine's own object loop needs none, so the engine's roots are all there is
to check. A game whose scenes add pinned per-object loops (ENGINE_HOT_LOOP,
ENGINE_HOT_HEAD in src/engine/hot.h) lists them here.
"""

# The engine phases this game draws: the mesh and the floor, never shadows or
# particles (the linker drops those functions, a note). For a phase listed
# here a missing engine function fails the check, so a renamed one is caught
# for this game too
PHASES_USED = ["mesh", "floor"]

ROOTS = {}
VARIANTS = {}
CHAINS = {}

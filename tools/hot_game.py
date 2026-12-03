"""The game's part of the cache-layout checks (tools/hot_text.py, hot_data.py;
docs/HARDWARE.md).

The engine's render phases (mesh, floor, shadow, particle) are checked from
the engine's own drawing functions. A game adds here what ITS scenes run
interleaved with them: pinned per-object loops (ENGINE_HOT_LOOP,
ENGINE_HOT_HEAD, ENGINE_HOT_LOOP_ALT in src/engine/hot.h) and the scene
callbacks whose stack frames lie under a phase. This file is the demo
game's; another game replaces the lists with its own, or empties them.

A game root listed here that is not in the ELF is a note, never a failure: a
ROM built without a scene (or a game that has none of these) passes the checks
on the engine's roots alone. A scene that needs no pinned code lists nothing.
"""

# The engine phases this game draws. For these a missing engine drawing function
# is a failure (a renamed function would otherwise pass unchecked); for a phase
# not listed, the linker having dropped its functions is a note, and the phase
# is skipped: a game without particles or shadows lists only what it uses, and
# a game that lists nothing is checked on whatever it links.
PHASES_USED = ["mesh", "floor", "shadow", "particle"]

# Pinned per-object loops of the game's scenes: extra roots of an engine phase
# (they run between two calls of that phase's draw function)
ROOTS = {
    "mesh":   ["bench_draw_objects", "object_draw"],          # the benchmark's table loop, the Legacy scene's callback
    "shadow": ["bench_draw_shadows", "demo_draw_shadows"],
}

# A scene whose loop sits on another scene's I-cache lines (ENGINE_HOT_LOOP_ALT:
# only one scene runs at a time) is checked as a phase of its own: the name,
# the engine phase it is a variant of, and its roots in place of ROOTS' ones
VARIANTS = {
    "mesh_show": ("mesh", ["showcase_draw_instances"]),
}

# Stack frames between scene_manager_draw and a phase's roots, one chain per
# scene (scene and object callbacks are function pointers, which the
# disassembly cannot follow)
CHAINS = {
    "mesh":      [["bench_draw"]],
    "mesh_show": [["showcase_draw"]],
    "floor":     [["bench_draw"], ["demo_draw"], ["showcase_draw"]],
    "shadow":    [["bench_draw"], ["demo_draw"], ["showcase_draw"]],
    "particle":  [["bench_post_draw"], ["demo_post_draw"], ["showcase_post_draw"]],
}

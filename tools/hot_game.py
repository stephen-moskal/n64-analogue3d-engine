"""The game's part of the cache-layout checks (tools/hot_text.py, hot_data.py;
docs/HARDWARE.md).

The engine's render phases (mesh, floor, shadow, particle) are checked from
the engine's own drawing functions and per-object loops: since Wave 5 WC8 the
engine owns the loops a scene draws many objects with (scene objects, the
instance tables of render/instance.h, the shadow passes), so a game rarely
has pinned code of its own. A game adds here what ITS scenes run interleaved
with the phases: pinned per-object loops of its own (ENGINE_HOT_LOOP,
ENGINE_HOT_HEAD, ENGINE_HOT_LOOP_ALT in src/engine/hot.h), if any, and the
scene callbacks whose stack frames lie under a phase. This file is the demo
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
# (they run between two calls of that phase's draw function). The demo has
# none since WC8: the benchmark and the Legacy scene draw through the
# engine's loops (instance_draw, scene_draw_objects and the shadow passes),
# the Showcase through instance_matrix_draw (the engine's "mesh_matrix" phase)
ROOTS = {}

# A scene loop of the game's on another scene's I-cache lines
# (ENGINE_HOT_LOOP_ALT: only one scene runs at a time), checked as a phase of
# its own: the name, the engine phase it is a variant of, and its roots
VARIANTS = {}

# Stack frames between scene_manager_draw and a phase's roots, one chain per
# scene: the scene callback that calls the engine's drawing function (scene
# and object callbacks are function pointers, which the disassembly cannot
# follow). The engine's own wrappers between the callback and its pinned loops
# (instance_draw_shadows, scene_draw_shadows) are counted by hot_data.py.
# The shrine valley (builds with Tiny3D; absent from T3D=0, a note), all from
# its post-draw: its shadows on the scenery (shadow_begin(), the relic's
# projection through shadow_draw_projected_at()), its lanterns' flames (its own
# loop around billboard_draw_at()), its fireflies (src/scenes/valley_fx.c)
CHAINS = {
    "mesh":        [["bench_draw"], ["valley_post_draw", "billboard_draw_at"]],
    "mesh_matrix": [["showcase_draw"]],
    "floor":       [["bench_draw"], ["demo_draw"], ["showcase_draw"]],
    "shadow":      [["bench_draw"], ["demo_draw"], ["showcase_draw"], ["valley_post_draw", "valley_fx_shadows"],
                    ["valley_post_draw", "valley_fx_shadows", "shadow_draw_projected_at"]],
    "particle":    [["bench_post_draw"], ["demo_post_draw"], ["showcase_post_draw"], ["valley_post_draw"]],
}

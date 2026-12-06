"""The Tiny3D example's part of the cache-layout checks (tools/hot_text.py,
tools/hot_data.py with HOT_GAME_FILE=examples/t3d/hot_game.py; the format is
explained in tools/hot_game.py, the demo game's).

It has no pinned code: the engine draws its pillar and its ball in its own
pinned object loop (scene_draw_objects), the Tiny3D pass (src/model/) is cold
code that runs once a frame, before the CPU path, never between two of its
triangles, and the shadows of its models (T5b) go through cold callers of the
engine's pinned shadow code (render/shadow_ground.c, example_world.c), one call
per caster.
"""

# The engine phases this game draws: the mesh (the pillar, the ball, the
# ramp), the floor and the shadows, never particles (the linker drops those
# functions, a note)
PHASES_USED = ["mesh", "floor", "shadow"]

ROOTS = {}
VARIANTS = {}
# The frames above each phase's code: the scene callback that draws the floor,
# the ramp (mesh_draw() through example_world_ground) and the shadows. The
# shadows' deepest chains end in the cold callers of shadow.c's pinned
# functions: the scene's casters on the ground (shadow_draw_projected_at()
# hands shadow_draw_projected() a plane at another height), the lantern's
# projected proxy, and the tour's cost measurement
CHAINS = {
    "mesh":   [["example_draw", "example_world_ground"]],
    "floor":  [["example_draw"]],
    "shadow": [["example_draw", "example_world_shadows", "shadow_ground_casters", "shadow_draw_grounded",
                "shadow_draw_projected_at"],
               ["example_draw", "example_world_shadows", "example_models_shadow"],
               ["example_draw", "example_check_shadows", "shadow_draw_projected_at"],
               ["example_draw", "example_check_shadows", "shadow_draw_grounded", "shadow_draw_projected_at"]],
}

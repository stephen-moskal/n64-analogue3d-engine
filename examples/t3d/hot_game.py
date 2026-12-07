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
# hands shadow_draw_projected() a plane at another height; both scene-level
# forms run one loop, shadow_ground_casters_loop), the same through the
# blended form (the Shadow Style option: ShadowBlend.casters, a call through a
# pointer the disassembly cannot follow), the lantern's projected proxy, and
# the tour's cost measurement. Since SH2: the faded style's loop
# (SHADOW_BLEND_FADED()'s .casters, shadow_ground_casters_fade(), which reaches
# casters_faded() by a jump; its per-caster fade jumps to the drawer), and the
# tour's clip stop (clip_stop_shadow(), reached from example_check_shadows()
# by a jump; the _auto calls jump to the pinned path's functions, so a chain
# through them is the chain through those), with the scene-level clipped form
CHAINS = {
    "mesh":   [["example_draw", "example_world_ground"]],
    "floor":  [["example_draw"]],
    "shadow": [["example_draw", "example_world_shadows", "shadow_ground_casters", "shadow_ground_casters_loop",
                "shadow_draw_grounded", "shadow_draw_projected_at"],
               ["example_draw", "example_world_shadows", "shadow_ground_casters", "shadow_ground_casters_blend",
                "shadow_ground_casters_loop", "shadow_draw_grounded", "shadow_draw_projected_at"],
               ["example_draw", "example_world_shadows", "shadow_ground_casters", "casters_faded",
                "shadow_ground_casters_loop", "shadow_draw_grounded", "shadow_draw_projected_at"],
               ["example_draw", "example_world_shadows", "example_models_shadow"],
               ["example_draw", "example_check_shadows", "shadow_draw_projected_at"],
               ["example_draw", "example_check_shadows", "shadow_draw_grounded", "shadow_draw_projected_at"],
               ["example_draw", "clip_stop_shadow"],
               ["example_draw", "clip_stop_shadow", "shadow_ground_casters_clip", "shadow_ground_casters_loop",
                "shadow_draw_grounded_clip", "shadow_draw_projected_at"]],
}

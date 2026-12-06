#ifndef MODEL_LIGHT_H
#define MODEL_LIGHT_H

// Light for one object at a time in a Tiny3D pass (Phase 4 L1; docs/LIGHTING.md,
// "Light probes"): a model that moves through scenery whose light is baked
// into its vertex colours, lit as the place it stands in is lit. Take a sample
// of the scene's probes at the object (render/light_probe.h), set it, draw,
// and give the pass its own light back after the last such object:
//
//   in the pass (draw code):
//     LightProbeSample s;
//     light_probe_sample(&probes, &figure_pos, &s);     // or the smoothed sample
//     model_light_set(&s);
//     model_draw(&figure, figure_matrix);
//     ... more objects, each with model_light_set() of its own sample
//     model_light_reset();
//
// What an object drawn after model_light_set() is lit with: the sample's
// ambient in place of the pass's, and the sample's directional term in place
// of the pass's sun; the pass's point lights (a lit pass with
// ModelPassOpts.point_lights) still reach it. In an unlit pass (a NULL light:
// baked scenery) the object is lit by the sample alone. Tiny3D lights per
// vertex, diffuse only, and takes colours as 8 bits: a sample's colour above 1
// per channel is drawn as 1 (the CPU path is not clamped; docs/MODELS.md,
// "The light bridge").
//
// Per-object code (MODEL_HOT, model_hot.h): a call writes three of Tiny3D's
// light commands (ambient, a directional light, their count when the pass has
// no sun) and runs on the CPU one matrix-vector product and a normalisation
// inside Tiny3D. Its cost on the console: the PROBE rows of
// examples/lighting (docs/LIGHTING.md, "Cost").

#include "../render/light_probe.h"

// In a pass: the light of the draws that follow, until model_light_reset() or
// the pass's end (the next pass sets its own light). A sample whose direction
// has no length, or holds a number that is not finite, is drawn with its
// ambient alone; a colour that is not finite counts as 0. Outside a pass it does
// nothing (logged once, as a draw outside a pass). Draw code
void model_light_set(const LightProbeSample *s);

// In a pass: the pass's own light again (its ambient, and its sun or its
// count of lights: two commands), after the objects lit with
// model_light_set(). Outside a pass it does nothing. Draw code
void model_light_reset(void);

#endif

#ifndef COURT_H
#define COURT_H

// What main.c, the courtyard scene and the self-check share (examples/lighting,
// docs/LIGHTING.md "Light probes"): the game's actions and options, its one
// scene, the switches the self-check drives, and the self-check.

#include "scene/scene.h"
#include "input/action.h"
#include "engine/engine_options.h"
#include "model/model.h"
#include "render/light_probe.h"

enum {
    ACT_MENU = ACTION_GAME_FIRST, ACT_PROBES, ACT_SHOW_PROBES,
    ACT_ORBIT_LEFT, ACT_ORBIT_RIGHT, ACT_ZOOM_IN, ACT_ZOOM_OUT,
};

// The Start menu: each id is a row of the table in main.c
enum { OPT_FRAME_RATE, OPT_PROBES, OPT_COUNT };
extern const EngineOptionIds court_engine_options;

Scene *court_scene_get(void);

#define COURT_ROOM_PATH   "rom:/models/room.t3dm"
#define COURT_FIGURE_PATH "rom:/models/figure.t3dm"
#define COURT_PROBES_PATH "rom:/probes/room.lpb"

// Figures the scene can walk at once (the measuring steps use 1, 8 and 32)
#define COURT_FIGURES_MAX 32

// How the movers get their light: the measuring steps compare the three
typedef enum {
    LIGHT_MODE_PROBES,      // each figure its own probe sample (smoothed), the orb the scene's light from its sample
    LIGHT_MODE_PLAIN,       // the scene's one plain light for both (model_light_set() of a constant sample)
    LIGHT_MODE_PASS,        // the figures as the unlit pass draws them: no light of their own (white)
    LIGHT_MODE_COUNT
} LightMode;
extern const char *const court_mode_names[LIGHT_MODE_COUNT];

// What the self-check drives (court_check.c) and reads
typedef struct {
    LightMode mode;
    int       figures;          // walking figures, 1 .. COURT_FIGURES_MAX
    bool      walking;          // false: the movers stand where court_scene_place() put them
    bool      show_probes;      // the probes drawn over the picture (light_probe_view_draw())
    // Measured by the scene in the last frame: the CPU time of the figures'
    // samples (light_probe_sample() and light_probe_smooth()) and of their
    // draw loop (matrices, model_light_set(), model_draw(), model_light_reset())
    uint32_t  sample_us, draw_us;
} CourtState;

extern CourtState    court;
extern LightProbeSet court_probes;              // the scene's set (empty when its load failed)
extern LightProbeSample court_figure_light;     // the first figure's light in the last frame
extern LightProbeSample court_orb_light;        // the orb's

// The movers to one of the courtyard's places, where they stand until
// court.walking is set again: the lamp's pool, the alcove's corner, the
// open court in the sun
enum { PLACE_LAMP, PLACE_CORNER, PLACE_OPEN, PLACE_COUNT };
extern const char *const court_place_names[PLACE_COUNT];
void court_scene_place(int place);
// The camera close on a place, from the side its light shows best; -1: the
// whole courtyard (the view the scene starts with)
void court_scene_frame(int place);

// Debug builds: a COURT row every 10 s; make TOUR=1 adds the unattended
// checks (court_check.c) and ends with LIGHTING,END
void court_check_frame(float dt);

#endif

#ifndef ENGINE_OPTIONS_H
#define ENGINE_OPTIONS_H

/*
 * The options most games offer for the engine's own settings: the frame rate
 * limit, the latency mode, rumble, the VI filter and gamma, and the sound
 * volumes. A game names which rows of its options table (ui/settings.h) are
 * these, once, and calls engine_options_apply() in every scene's update: each
 * option is handed to its engine setter when it changed (settings_take). An
 * option the game does not have is ENGINE_OPTION_NONE. Optional: a game may
 * apply any of them by hand instead (docs/MENU_SYSTEM.md, "System options").
 *
 *   static const EngineOptionIds ids = {
 *       .frame_rate = OPT_FPS, .latency = ENGINE_OPTION_NONE, ... };
 *   engine_options_apply(&ids);
 *
 * The UI style is not here: which styles a game offers is the game's choice
 * (the demo hands its option to menu_driver_set_style()).
 */

#include "../ui/settings.h"

#define ENGINE_OPTION_NONE (-1)

// The latency option's values (an int option): what input_set_sync() and
// engine_set_pacing() get
typedef enum {
    LATENCY_CLASSIC,            // newest completed read, render ahead: the engine before S9
    LATENCY_LOW,                // wait for the vblank's read while the frame has room, render ahead
    LATENCY_LOWEST,             // always wait for the read, no rendering ahead
} LatencyChoice;

// A SettingId per option, ENGINE_OPTION_NONE when the game has none. The
// value type each option must have (the typed accessors assert it):
typedef struct {
    SettingId frame_rate;       // int: FPS limit, 0 = the display's rate (engine_set_fps_limit); a cap the
                                // display refuses puts the option back on the cap that runs
    SettingId latency;          // int: LatencyChoice (input_set_sync, engine_set_pacing)
    SettingId rumble;           // bool (input_rumble_enable)
    SettingId vi_filter;        // int: DisplayFilter (engine_set_vi_filter)
    SettingId gamma;            // int: DisplayGamma (engine_set_gamma)
    SettingId sound;            // bool: master on/off, a 0.25 s fade (snd_set_volume SND_VOL_MASTER)
    SettingId sfx_volume;       // float 0..1 (SND_VOL_SFX)
    SettingId music_volume;     // float 0..1 (SND_VOL_MUSIC)
} EngineOptionIds;

// Every field ENGINE_OPTION_NONE: start an EngineOptionIds with it and name
// the options the game has (a zero-filled one would map every field to the
// table's option 0):
//   static const EngineOptionIds ids = { ENGINE_OPTION_IDS_NONE, .frame_rate = OPT_FPS };
// Overriding a field warns under -Wextra (-Woverride-init; not on in this build).
#define ENGINE_OPTION_IDS_NONE \
    .frame_rate = ENGINE_OPTION_NONE, .latency = ENGINE_OPTION_NONE, .rumble = ENGINE_OPTION_NONE, \
    .vi_filter = ENGINE_OPTION_NONE, .gamma = ENGINE_OPTION_NONE, .sound = ENGINE_OPTION_NONE, \
    .sfx_volume = ENGINE_OPTION_NONE, .music_volume = ENGINE_OPTION_NONE
#define ENGINE_OPTION_IDS_FIELDS 8      // the fields ENGINE_OPTION_IDS_NONE names
_Static_assert(sizeof(EngineOptionIds) == ENGINE_OPTION_IDS_FIELDS * sizeof(SettingId),
               "EngineOptionIds gained a field: add it to ENGINE_OPTION_IDS_NONE (else it defaults to the "
               "table's option 0) and to engine_options_apply(), then update ENGINE_OPTION_IDS_FIELDS");

// Applies the options that changed since they were last taken. The VI filter
// and gamma go to the display together when either changed, and so do the
// three sound options. Every option counts as changed after settings_init()
// and menu_driver_begin(), so the first call applies them all.
void engine_options_apply(const EngineOptionIds *ids);

#endif

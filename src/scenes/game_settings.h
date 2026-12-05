#ifndef GAME_SETTINGS_H
#define GAME_SETTINGS_H

/*
 * The demo's options: the Start menu tabs Settings, Sound, Lighting, Environ
 * and Controls (the Debug tab is the engine's, src/debug/debug_menu.h). Every
 * option is one row of game_settings_table (game_settings.c): its label, its
 * choices, its default, and the value each choice stands for, side by side.
 * The engine's settings module (ui/settings.h) builds the tabs from it and
 * reads the options by the ids below; scenes/game_menu.c passes it to
 * settings_init() at boot. A game of your own writes a file like this one
 * (docs/MENU_SYSTEM.md, "Your own options").
 */

#include "../ui/settings.h"
#include "../engine/engine_options.h"           // LatencyChoice, EngineOptionIds
#include "demo_controls.h"

// The demo's tabs, in menu order (SettingDef.tab)
typedef enum {
    SETTINGS_TAB_GENERAL,       // "Settings"
    SETTINGS_TAB_SOUND,
    SETTINGS_TAB_LIGHTING,
    SETTINGS_TAB_ENVIRON,
    SETTINGS_TAB_CONTROLS,
    SETTINGS_TAB_COUNT
} SettingsTab;

// Every option (a SettingId), tab by tab in menu order, with the type of its value
enum {
    // Settings tab
    SETTING_BG_COLOR,           // color: background without a preset or fog
    SETTING_DEBUG_TEXT,         // bool: the HUD
    SETTING_CAMERA_MODE,        // int: CameraMode
    SETTING_CAMERA_COLLIDE,     // bool
    SETTING_FRAME_RATE,         // int: FPS limit, 0 = the display's rate
    SETTING_RESET_SCENE,        // action: settings_trigger()
    SETTING_UI_STYLE,           // int: index into ui_styles[]
    SETTING_LATENCY,            // int: LatencyChoice (engine/engine_options.h)
    SETTING_RUMBLE,             // bool
    SETTING_LOD,                // int: 0 off, 1 on, 2 on with each level tinted (demo_lod.c)
    SETTING_VI_FILTER,          // int: DisplayFilter (engine/display_opts.h)
    SETTING_GAMMA,              // int: DisplayGamma
    // Sound tab
    SETTING_SOUND,              // bool: master on/off
    SETTING_SFX_VOLUME,         // float 0..1
    SETTING_MUSIC_VOLUME,       // float 0..1
    // Lighting tab
    SETTING_SUN_DIR,            // vec3: toward the sun
    SETTING_SUN_COLOR,          // vec3: RGB 0..1
    SETTING_BRIGHTNESS,         // float: sun intensity
    SETTING_AMBIENT,            // float
    SETTING_SHADOWS,            // int: ShadowMode
    SETTING_SHADOW_DARKNESS,    // float 0..1
    SETTING_SHADING,            // int: MeshShadingOverride (smooth materials as authored, or all flat)
    SETTING_POINT_LIGHTS,       // bool
    SETTING_POINT_COLOR,        // vec3: RGB
    SETTING_POINT_INTENSITY,    // float
    SETTING_POINT_RADIUS,       // float: world units
    SETTING_LIGHT_ANIM,         // bool: a flickering and a moving point light (demo_light_anim.c)
    // Environ tab
    SETTING_ATMOSPHERE,         // int: AtmospherePresetID, -1 = Custom
    SETTING_FOG,                // bool (Custom)
    SETTING_FOG_NEAR,           // float
    SETTING_FOG_FAR,            // float
    SETTING_FOG_COLOR,          // color
    SETTING_SKY,                // bool (Custom)
    SETTING_PANORAMA,           // bool: the sky's panorama band (demo_sky.c)
    SETTING_GRADE,              // int: GradeId, GRADE_AUTO = the atmosphere preset's
    SETTING_MATERIAL_FX,        // int: DemoWaterMode, the pond's and the path's effects (demo_water.c)
#if ENGINE_T3D
    // The valley's (valley_scene.c): rows of builds with Tiny3D only (make T3D=1)
    SETTING_VALLEY_LIGHT,       // bool: its scenery lit by the sun (off: its baked light)
    SETTING_MODEL_AA,           // bool: RDP anti-aliasing in its Tiny3D pass
    SETTING_MODEL_DITHER,       // bool: RDP dithering in its Tiny3D pass
#endif
    // Controls tab: one row per remappable demo action, in its order, built
    // by the engine from game_settings_table.controls; int: PadButton
    SETTING_BINDING_FIRST,
    SETTING_COUNT = SETTING_BINDING_FIRST + DEMO_REMAP_COUNT
};

// The Controls row of a remappable demo action (DEMO_REMAP_FIRST ...);
// settings_control_id() answers the same at run time
#define SETTING_BINDING(action) ((SettingId)(SETTING_BINDING_FIRST + (action) - DEMO_REMAP_FIRST))

// The options no scene owns: the frame rate limit, the latency mode, rumble,
// the UI style, the display's VI filter and gamma, and the Sound tab.
// game_menu_apply_system() (game_menu.h) applies them when they change, all
// but the UI style through engine_options_apply(); a scene's scope
// (menu_driver_begin) lists them with the options of its own.
#define GAME_MENU_SYSTEM_OPTIONS \
    SETTING_FRAME_RATE, SETTING_UI_STYLE, SETTING_LATENCY, SETTING_RUMBLE, \
    SETTING_VI_FILTER, SETTING_GAMMA, \
    SETTING_SOUND, SETTING_SFX_VOLUME, SETTING_MUSIC_VOLUME

// The demo's table: settings_init(menu, &game_settings_table) (game_menu_init())
extern const SettingsTable game_settings_table;

#endif

#include "demo_sky.h"
#include <libdragon.h>
#include "../render/atmosphere.h"
#include "../render/skybox.h"
#include "../render/postfx.h"
#include "game_settings.h"

#define DEMO_PANORAMA  "rom:/sky_panorama.sprite"

static bool want_panorama;          // the Panorama option
static bool load_failed;            // don't retry a bad file every frame
static int  sky_shown = -1;         // the sky's state the Panorama option was greyed out for
static int  graded_preset = -2;     // the atmosphere preset Auto was resolved for

void demo_sky_init(void) {
    // The scene's init (menu_driver_begin: settings_invalidate) has both options applied by the
    // first update. The demo draws particles in its post-draw: the grade
    // comes after them, not in scene_draw()
    grade_set_deferred(true);
    want_panorama = false;
    load_failed = false;
    sky_shown = -1;
    graded_preset = -2;
}

// The image is in memory only while the sky shows it (~40 KB): the default
// demo, without a sky, spends nothing on it
static void show_panorama(void) {
    bool sky = atmosphere_get_sky_enabled();
    bool show = want_panorama && sky && !load_failed;
    if (show && !skybox_active()) load_failed = !skybox_load(DEMO_PANORAMA);
    else if (!show && skybox_active()) skybox_unload();
    if (sky != sky_shown) {
        settings_set_disabled(SETTING_PANORAMA, !sky);
        sky_shown = sky;
    }
}

// Auto follows the atmosphere preset (Custom: no grade)
static void apply_grade(int preset) {
    int preset_grade = preset >= 0 ? atmosphere_get_preset((AtmospherePresetID)preset)->grade : GRADE_OFF;
    grade_set(grade_resolve(settings_int(SETTING_GRADE), preset_grade));
    graded_preset = preset;
}

void demo_sky_apply(void) {
    want_panorama = settings_bool(SETTING_PANORAMA);
    load_failed = false;
    show_panorama();
    apply_grade(settings_int(SETTING_ATMOSPHERE));
}

void demo_sky_update(void) {
    if (settings_take(SETTING_PANORAMA)) {
        want_panorama = settings_bool(SETTING_PANORAMA);
        load_failed = false;
    }
    show_panorama();
    bool grade_changed = settings_take(SETTING_GRADE);
    int preset = settings_int(SETTING_ATMOSPHERE);
    if (grade_changed || preset != graded_preset) apply_grade(preset);
}

void demo_sky_post_draw(void) {
    postfx_draw_grade();
}

// The image, the grade and who draws it are the engine's to reset: the scene
// manager unloads the panorama before the next scene's init (F23)
void demo_sky_cleanup(void) {
    want_panorama = false;
}

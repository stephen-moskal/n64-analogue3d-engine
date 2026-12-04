#include <string.h>
#include "test.h"
#include "scene/scene.h"
#include "render/postfx_grade.h"
#include "render/sky_band.h"
#include "render/floor.h"
#include "input/action.h"

// The engine state every scene starts from (Wave 5 WC7, F23; scene_reset.c):
// what scene_init() puts back before on_init, what Scene.inherit keeps. The
// grade, the haze range and the action names are the real modules
// (postfx_grade.c, sky_band.c, action.c); the fog and sky, the panorama, the
// shading override, the rumble motors and the floor's colours live in modules
// that need libdragon (atmosphere.c, skybox.c, mesh.c, input.c, floor.c), so
// these stand-ins take their place: scene_reset.c only calls them.

static FogConfig           fake_fog;
static SkyConfig           fake_sky;
static MeshShadingOverride fake_shading;
static int                 unloads, rumble_stops;
static color_t             fake_floor[2];

const FogConfig *atmosphere_get_fog(void) { return &fake_fog; }
const SkyConfig *atmosphere_get_sky(void) { return &fake_sky; }
void atmosphere_set_fog_enabled(bool enabled) { fake_fog.enabled = enabled; }
void atmosphere_set_fog_color(color_t color) { fake_fog.color = color; }
void atmosphere_set_fog_near(float near_dist) { fake_fog.near_distance = near_dist; }
void atmosphere_set_fog_far(float far_dist) { fake_fog.far_distance = far_dist; }
void atmosphere_set_sky_config(const SkyConfig *sky) { fake_sky = *sky; }
void skybox_unload(void) { unloads++; }
MeshShadingOverride mesh_get_shading_override(void) { return fake_shading; }
void mesh_set_shading_override(MeshShadingOverride mode) { fake_shading = mode; }
void input_rumble_stop_all(void) { rumble_stops++; }
void floor_set_colors(color_t light, color_t dark) { fake_floor[0] = light; fake_floor[1] = dark; }
void floor_get_colors(color_t *light, color_t *dark) {
    if (light) *light = fake_floor[0];
    if (dark) *dark = fake_floor[1];
}

static const char *const game_names[] = { "Jump", "Attack" };
static const char *const scene_names[] = { "Orbit X", "Orbit Y", "Zoom In" };

// The state a game sets up before its first scene: engine_init()'s fog and
// sky (atmosphere_init()), no grade, materials as authored, its action names
static void boot_state(void) {
    fake_fog = (FogConfig){ .enabled = false, .color = RGBA32(0x80, 0x80, 0x90, 0xFF),
                            .near_distance = 200.0f, .far_distance = 1200.0f };
    fake_sky = (SkyConfig){ .enabled = false, .band_count = 4 };
    fake_shading = MESH_SHADING_MATERIAL;
    grade_set(GRADE_OFF);
    grade_set_deferred(false);
    sky_haze_set_range(SKY_HAZE_CLEAR_FAR_DEFAULT, SKY_HAZE_HIDDEN_FAR_DEFAULT);
    const char *none[ACTION_MAX - ACTION_GAME_FIRST] = { 0 };
    action_set_names(ACTION_GAME_FIRST, none, ACTION_MAX - ACTION_GAME_FIRST);
    action_set_names(ACTION_GAME_FIRST, game_names, 2);
    floor_set_colors(RGBA32(FLOOR_LIGHT_R, FLOOR_LIGHT_G, FLOOR_LIGHT_B, 0xFF),
                     RGBA32(FLOOR_DARK_R, FLOOR_DARK_G, FLOOR_DARK_B, 0xFF));
}

// What a scene changes while it runs (the Showcase's time of day, the
// viewer's C-Right, a scene's own action names)
static void scene_changes(void) {
    fake_fog = (FogConfig){ .enabled = true, .color = RGBA32(0x30, 0x20, 0x40, 0xFF),
                            .near_distance = 100.0f, .far_distance = 700.0f };
    fake_sky = (SkyConfig){ .enabled = true, .band_count = 2,
                            .band_colors = { RGBA32(1, 2, 3, 255), RGBA32(4, 5, 6, 255) } };
    fake_shading = MESH_SHADING_FLAT;
    grade_set(GRADE_DUSK);
    grade_set_deferred(true);
    CHECK(sky_haze_set_range(900.0f, 100.0f));
    action_set_names(ACTION_GAME_FIRST, scene_names, 3);
    floor_set_colors(RGBA32(0x40, 0x80, 0x30, 0xFF), RGBA32(0x20, 0x40, 0x18, 0xFF));   // a lawn
}

static bool same_color(color_t a, color_t b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }
static bool floor_is_boot(void) {
    color_t l, d;
    floor_get_colors(&l, &d);
    return same_color(l, RGBA32(FLOOR_LIGHT_R, FLOOR_LIGHT_G, FLOOR_LIGHT_B, 0xFF)) &&
           same_color(d, RGBA32(FLOOR_DARK_R, FLOOR_DARK_G, FLOOR_DARK_B, 0xFF));
}

static bool fog_is_boot(void) {
    return !fake_fog.enabled && same_color(fake_fog.color, RGBA32(0x80, 0x80, 0x90, 0xFF)) &&
           fake_fog.near_distance == 200.0f && fake_fog.far_distance == 1200.0f &&
           !fake_sky.enabled && fake_sky.band_count == 4;
}
static bool haze_is_boot(void) {
    float c, h;
    sky_haze_get_range(&c, &h);
    return c == SKY_HAZE_CLEAR_FAR_DEFAULT && h == SKY_HAZE_HIDDEN_FAR_DEFAULT;
}
static bool grade_is_boot(void) { return !grade_active() && !grade_deferred(); }
static bool names_are_boot(void) {
    return strcmp(action_name(ACTION_GAME_FIRST), "Jump") == 0 &&
           strcmp(action_name(ACTION_GAME_FIRST + 1), "Attack") == 0 &&
           strcmp(action_name(ACTION_GAME_FIRST + 2), "?") == 0;      // none registered there at boot
}

// The run's first scene_init() records the defaults and changes nothing; every
// later one puts them back (this suite is the only caller of scene_reset.c)
static void test_first_scene_records(void) {
    boot_state();
    unloads = rumble_stops = 0;
    scene_reset_engine_state(0);
    CHECK(unloads == 0 && rumble_stops == 0);
    CHECK(fog_is_boot() && haze_is_boot() && grade_is_boot() && names_are_boot());
    CHECK(fake_shading == MESH_SHADING_MATERIAL && floor_is_boot());

    scene_changes();
    CHECK(!floor_is_boot());
    scene_reset_engine_state(0);                            // the next scene
    CHECK(fog_is_boot());
    CHECK(haze_is_boot());
    CHECK(grade_is_boot());
    CHECK(fake_shading == MESH_SHADING_MATERIAL);
    CHECK(names_are_boot());
    CHECK(floor_is_boot());
    CHECK(unloads == 1 && rumble_stops == 1);
}

// Each SCENE_INHERIT_* bit keeps its part and only that
static void test_inherit_bits(void) {
    static const unsigned bits[] = {
        SCENE_INHERIT_ATMOSPHERE, SCENE_INHERIT_GRADE, SCENE_INHERIT_PANORAMA,
        SCENE_INHERIT_SHADING, SCENE_INHERIT_ACTION_NAMES, SCENE_INHERIT_RUMBLE, SCENE_INHERIT_FLOOR,
    };
    unsigned all = 0;
    for (int b = 0; b < (int)(sizeof(bits) / sizeof(bits[0])); b++) {
        all |= bits[b];
        boot_state();
        scene_changes();
        unloads = rumble_stops = 0;
        scene_reset_engine_state(bits[b]);
        bool atm = bits[b] == SCENE_INHERIT_ATMOSPHERE;
        CHECK(fog_is_boot() == !atm && haze_is_boot() == !atm);
        CHECK(grade_is_boot() == (bits[b] != SCENE_INHERIT_GRADE));
        CHECK((unloads == 1) == (bits[b] != SCENE_INHERIT_PANORAMA));
        CHECK((fake_shading == MESH_SHADING_MATERIAL) == (bits[b] != SCENE_INHERIT_SHADING));
        CHECK(names_are_boot() == (bits[b] != SCENE_INHERIT_ACTION_NAMES));
        CHECK((rumble_stops == 1) == (bits[b] != SCENE_INHERIT_RUMBLE));
        CHECK(floor_is_boot() == (bits[b] != SCENE_INHERIT_FLOOR));
    }
    CHECK(all == SCENE_INHERIT_ALL);                        // the list above is the whole set

    // Everything inherited: nothing changes
    boot_state();
    scene_changes();
    unloads = rumble_stops = 0;
    scene_reset_engine_state(SCENE_INHERIT_ALL);
    CHECK(!fog_is_boot() && !haze_is_boot() && !grade_is_boot() && !names_are_boot() && !floor_is_boot());
    CHECK(fake_shading == MESH_SHADING_FLAT && unloads == 0 && rumble_stops == 0);
    CHECK(!grade_deferred());                               // who draws the grade is never inherited
}

// Scene A defers its grade (it draws it after its particles); scene B inherits
// the grade but has no postfx_draw_grade() of its own: B must get the colour
// and scene_draw() must draw it, so the deferral goes back to the default
static void test_grade_deferral_not_inherited(void) {
    boot_state();
    grade_set(GRADE_DUSK);                                  // scene A's grade ...
    grade_set_deferred(true);                               // ... drawn by A itself
    color_t dusk = grade_color();
    scene_reset_engine_state(SCENE_INHERIT_GRADE);          // scene B starts
    CHECK(grade_active() && same_color(grade_color(), dusk));
    CHECK(!grade_deferred());                               // postfx_scene_grade() draws it for B
}

// The panorama a scene leaves, released before the next init unless the next
// scene inherits it (the scene manager calls this before its queue release)
static void test_release_panorama(void) {
    unloads = 0;
    scene_release_engine_state(0);
    CHECK(unloads == 1);
    scene_release_engine_state(SCENE_INHERIT_PANORAMA);
    CHECK(unloads == 1);
    scene_release_engine_state(SCENE_INHERIT_ALL & ~SCENE_INHERIT_PANORAMA);
    CHECK(unloads == 2);
}

// The game makes the state as it is now the defaults (a loaded options file)
static void test_capture_defaults(void) {
    boot_state();
    atmosphere_set_fog_enabled(true);                       // the game's fog for every level
    atmosphere_set_fog_far(800.0f);
    scene_capture_engine_defaults();
    scene_changes();
    scene_reset_engine_state(0);
    CHECK(fake_fog.enabled && fake_fog.far_distance == 800.0f && fake_fog.near_distance == 200.0f);
    CHECK(names_are_boot() && grade_is_boot());

    // A state of one's own, applied with a part kept
    SceneEngineState s;
    scene_engine_state_capture(&s);
    CHECK(s.fog.enabled && s.shading == MESH_SHADING_MATERIAL && !s.grade_deferred);
    CHECK(s.action_names[0] == game_names[0] && s.action_names[2] == NULL);
    scene_changes();
    scene_engine_state_apply(&s, SCENE_INHERIT_GRADE);
    CHECK(fake_fog.far_distance == 800.0f && grade_active());   // the colour kept ...
    CHECK(!grade_deferred());                                   // ... who draws it not

    boot_state();
    scene_capture_engine_defaults();                        // the boot state again, for later suites
}

// action_get_names(): what action_set_names() registered, NULL elsewhere
static void test_action_get_names(void) {
    boot_state();
    const char *out[4];
    action_get_names(ACTION_GAME_FIRST, out, 4);
    CHECK(out[0] == game_names[0] && out[1] == game_names[1] && out[2] == NULL && out[3] == NULL);
    action_get_names((ActionId)(ACTION_MAX - 1), out, 3);   // past the last id: NULL
    CHECK(out[1] == NULL && out[2] == NULL);
}

void run_scene_reset_tests(void) {
    RUN_TEST(test_first_scene_records);
    RUN_TEST(test_inherit_bits);
    RUN_TEST(test_grade_deferral_not_inherited);
    RUN_TEST(test_release_panorama);
    RUN_TEST(test_capture_defaults);
    RUN_TEST(test_action_get_names);
}

#include "test.h"
#include "scenes/valley_calc.h"
#include "scenes/valley_fx.h"
#include "scenes/valley_rows.h"
#include "scenes/game_settings.h"
#include "render/atmosphere.h"
#include "render/lighting.h"
#include "render/sky_band.h"
#include <stdlib.h>
#include <string.h>

// The shrine valley's pure parts (Phase 4 E2): the fog stretched to the
// valley (valley_calc.h), the flame in front of the paper, the flames' own
// speeds and starts, the feature list of a VALLEY_FX mask; the Start menu
// rows it shares with the Legacy scene (valley_rows.h, with the real
// settings module and the demo's table); and the placement it copies from
// the art script, against the height field the same script wrote.

static void test_fog_scale(void) {
    // The valley's distances, engine units: the gate seen from the mouth's
    // view (15 Blender units), the far ridge (131), the camera's far plane
    const float gate = 15.0f * VALLEY_UNIT, far_ridge = 131.0f * VALLEY_UNIT, far_plane = 9000.0f;
    const FogConfig *dusk = &atmosphere_presets[ATMOSPHERE_DUSK].fog;
    // At Dusk, the valley's own time: the gate clear of fog, the far ridge in
    // the sky's colour, the whole range inside the far plane
    CHECK(valley_fog_scaled(dusk->near_distance) > gate);
    CHECK(valley_fog_scaled(dusk->far_distance) < far_ridge);
    CHECK(valley_fog_scaled(dusk->far_distance) < far_plane);
    CHECK_NEAR(valley_fog_scaled(dusk->far_distance), 7200.0f, 1e-2);
    // Every time of day: still a range, stretched by the same factor
    for (int p = 0; p < ATMOSPHERE_PRESET_COUNT; p++) {
        const FogConfig *f = &atmosphere_presets[p].fog;
        CHECK(valley_fog_scaled(f->near_distance) < valley_fog_scaled(f->far_distance));
        CHECK_NEAR(valley_fog_scaled(f->far_distance), VALLEY_FOG_SCALE * f->far_distance, 1e-2);
    }
    // The panorama's haze range stretched alike: at Dusk the band is 48 %
    // faded, as the courtyard's is at its own scale (docs/SKY.md)
    CHECK(sky_haze_set_range(valley_fog_scaled(SKY_HAZE_CLEAR_FAR_DEFAULT),
                             valley_fog_scaled(SKY_HAZE_HIDDEN_FAR_DEFAULT)));
    const int haze = sky_haze(true, valley_fog_scaled(dusk->far_distance));
    CHECK(haze >= 118 && haze <= 125);                   // 0.476 of 255
    CHECK(sky_haze(true, valley_fog_scaled(dusk->far_distance)) == sky_haze(true, 900.0f * 8.0f));
    sky_haze_set_range(SKY_HAZE_CLEAR_FAR_DEFAULT, SKY_HAZE_HIDDEN_FAR_DEFAULT);   // the engine's again
}

static void test_flame_at(void) {
    const vec3_t box = {100.0f, 80.0f, -200.0f};
    // In front of the box toward the eye, along the ground, `front` away
    vec3_t p = valley_flame_at(box, (vec3_t){100.0f, 300.0f, 200.0f}, 23.0f);
    CHECK_NEAR(p.x, 100.0f, 1e-4);
    CHECK_NEAR(p.y, 80.0f, 1e-4);                       // the height stays the box's
    CHECK_NEAR(p.z, -177.0f, 1e-3);
    // Seen corner-on: still `front` from the centre, on the line to the eye
    p = valley_flame_at(box, (vec3_t){400.0f, 0.0f, 100.0f}, 23.0f);
    const float dx = p.x - box.x, dz = p.z - box.z;
    CHECK_NEAR(sqrtf(dx * dx + dz * dz), 23.0f, 1e-3);
    CHECK_NEAR(dx, dz, 1e-3);                           // the eye lies on the diagonal
    CHECK(dx > 0.0f);
    // An eye straight above keeps the centre (no direction to move along)
    p = valley_flame_at(box, (vec3_t){100.0f, 500.0f, -200.0f}, 23.0f);
    CHECK_NEAR(p.x, box.x, 1e-6);
    CHECK_NEAR(p.z, box.z, 1e-6);
    // The fire box's half diagonal is 0.23 * sqrt(2) = 0.325 Blender units:
    // the scene's front (valley_fx.c, 0.36) lies outside every corner
    CHECK(0.36f > 0.23f * sqrtf(2.0f));
}

static void test_within(void) {
    const vec3_t a = {0.0f, 0.0f, 0.0f};
    CHECK(valley_within(a, (vec3_t){3.0f, 4.0f, 0.0f}, 5.0f));
    CHECK(!valley_within(a, (vec3_t){3.0f, 4.0f, 0.1f}, 5.0f));
    CHECK(valley_within(a, a, 0.0f));
}

static void test_flame_variety(void) {
    // The lanterns' flames: speeds within 0.85..1.15 and starts within 0..1 s,
    // no two neighbours alike, and spread over the range rather than bunched
    float lo = 2.0f, hi = 0.0f, tlo = 2.0f, thi = -1.0f;
    for (int i = 0; i < VALLEY_LANTERNS; i++) {
        const float s = valley_flame_speed(i), t = valley_flame_start(i);
        CHECK(s >= 0.85f && s <= 1.15f);
        CHECK(t >= 0.0f && t <= 1.0f);
        if (i > 0) CHECK(fabsf(s - valley_flame_speed(i - 1)) > 1e-3f || fabsf(t - valley_flame_start(i - 1)) > 1e-3f);
        lo = fminf(lo, s);
        hi = fmaxf(hi, s);
        tlo = fminf(tlo, t);
        thi = fmaxf(thi, t);
    }
    CHECK(lo < 0.95f && hi > 1.05f);
    CHECK(tlo < 0.25f && thi > 0.75f);
}

static void test_fx_names(void) {
    char buf[64];
    CHECK(strcmp(valley_fx_names(VALLEY_FX_ALL, buf, sizeof(buf)), "fog,pano,flames,flies,shadows,roof") == 0);
    CHECK(strcmp(valley_fx_names(0, buf, sizeof(buf)), "none") == 0);
    CHECK(strcmp(valley_fx_names(VALLEY_FX_FOG | VALLEY_FX_SHADOWS, buf, sizeof(buf)), "fog,shadows") == 0);
    // A short buffer ends at a whole name, never mid-word, and stays terminated
    char small[12];
    valley_fx_names(VALLEY_FX_ALL, small, sizeof(small));
    CHECK(strcmp(small, "fog,pano") == 0);
    // The bits are the six features: the mask of every one is VALLEY_FX_ALL
    CHECK((VALLEY_FX_FOG | VALLEY_FX_PANORAMA | VALLEY_FX_FLAMES | VALLEY_FX_FIREFLIES | VALLEY_FX_SHADOWS |
           VALLEY_FX_ROOF) == VALLEY_FX_ALL);
}

// --- The rows shared with the Legacy scene (valley_rows.h) ---

static Menu rows_menu;

static void test_shared_rows(void) {
    menu_init(&rows_menu, "Valley rows");
    settings_init(&rows_menu, &game_settings_table);
    // valley_scene.c's table
    ValleyRow rows[] = {
        {.id = SETTING_FOG,             .own = true,  .first = 1,                .mine = -1},
        {.id = SETTING_SHADOWS,         .own = true,  .first = SHADOW_PROJECTED, .mine = -1},
        {.id = SETTING_PANORAMA,        .own = false, .mine = -1},
        {.id = SETTING_SHADOW_DARKNESS, .own = false, .mine = -1},
        {.id = SETTING_SUN_DIR,         .own = false, .mine = -1},
    };
    const int n = (int)(sizeof(rows) / sizeof(rows[0]));
    // The Legacy scene as it leaves the rows at boot: Fog and Shadows at their
    // defaults (off), Panorama greyed (its sky is off), Fog greyed (a preset)
    CHECK(!settings_bool(SETTING_FOG));
    CHECK(settings_int(SETTING_SHADOWS) == SHADOW_OFF);
    settings_set_disabled(SETTING_PANORAMA, true);
    settings_set_disabled(SETTING_FOG, true);
    CHECK(!valley_row_shown(&rows_menu, SETTING_PANORAMA));
    CHECK(!valley_row_shown(&rows_menu, SETTING_FOG));
    // The first visit: the valley's own choices, every row shown
    valley_rows_enter(rows, n);
    CHECK(settings_bool(SETTING_FOG));
    CHECK(settings_int(SETTING_SHADOWS) == SHADOW_PROJECTED);
    for (int i = 0; i < n; i++) CHECK(valley_row_shown(&rows_menu, rows[i].id));
    // The player picks Blob in the valley; a Reset Scene (leave, enter) keeps
    // it, and the leave in between gives Legacy's choices back
    CHECK(settings_set_int(SETTING_SHADOWS, SHADOW_BLOB));
    valley_rows_leave(rows, n);
    CHECK(!settings_bool(SETTING_FOG));
    CHECK(settings_int(SETTING_SHADOWS) == SHADOW_OFF);
    valley_rows_enter(rows, n);
    CHECK(settings_bool(SETTING_FOG));
    CHECK(settings_int(SETTING_SHADOWS) == SHADOW_BLOB);
    // The valley ends; Legacy changes its rows (a preset turns its Fog on and
    // greys it; Projected shadows)
    valley_rows_leave(rows, n);
    settings_set_bool(SETTING_FOG, true);
    settings_set_disabled(SETTING_FOG, true);
    CHECK(settings_set_int(SETTING_SHADOWS, SHADOW_PROJECTED));
    // The second visit: the valley's own choices again, Fog shown
    valley_rows_enter(rows, n);
    CHECK(settings_bool(SETTING_FOG));
    CHECK(settings_int(SETTING_SHADOWS) == SHADOW_BLOB);
    CHECK(valley_row_shown(&rows_menu, SETTING_FOG));
    // Fog off in the valley; leaving restores what Legacy had: On, Projected
    settings_set_bool(SETTING_FOG, false);
    valley_rows_leave(rows, n);
    CHECK(settings_bool(SETTING_FOG));
    CHECK(settings_int(SETTING_SHADOWS) == SHADOW_PROJECTED);
    // ... and the valley's next visit starts with its Fog off, as left
    valley_rows_enter(rows, n);
    CHECK(!settings_bool(SETTING_FOG));
    // A row that is not the valley's own keeps one choice for both scenes
    settings_set_bool(SETTING_PANORAMA, false);
    valley_rows_leave(rows, n);
    CHECK(!settings_bool(SETTING_PANORAMA));
    // The valley greys Sun Dir while its light is baked (apply_time()); its
    // end shows the row again for the next scene, which never greys it
    valley_rows_enter(rows, n);
    settings_set_disabled(SETTING_SUN_DIR, true);
    CHECK(!valley_row_shown(&rows_menu, SETTING_SUN_DIR));
    valley_rows_leave(rows, n);
    CHECK(valley_row_shown(&rows_menu, SETTING_SUN_DIR));
    // A row outside the running scene's scope is not shown, whatever its flag
    const SettingId scope[] = {SETTING_FOG};
    settings_set_scope(scope, 1);
    CHECK(valley_row_shown(&rows_menu, SETTING_FOG));
    CHECK(!valley_row_shown(&rows_menu, SETTING_SHADOWS));
    settings_set_scope(NULL, 0);
}

// --- The placement copied from the art script, against its height field ---

#define VALLEY_TERRAIN "../../assets/terrain/valley.json"
#define GRID_STEP      (1.0f / 64.0f)     // the JSON's numbers are on the 1/64 grid (valley_art.py's _q)

static char *read_text(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)n + 1);
    if (buf && fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        buf = NULL;
    }
    if (buf) buf[n] = '\0';
    fclose(f);
    return buf;
}

// Every number of the JSON array that follows "key": its nested arrays
// flattened, at most `max`; the count, -1 without the key
static int json_numbers(const char *text, const char *key, float *out, int max) {
    char tag[64];
    snprintf(tag, sizeof(tag), "\"%s\":", key);
    const char *p = strstr(text, tag);
    if (!p) return -1;
    p = strchr(p, '[');
    if (!p) return -1;
    int depth = 0, n = 0;
    for (; *p; p++) {
        if (*p == '[') depth++;
        else if (*p == ']') {
            if (--depth == 0) break;
        } else if (*p == '-' || (*p >= '0' && *p <= '9')) {
            char *end;
            const float v = strtof(p, &end);
            if (n < max) out[n] = v;
            n++;
            p = end - 1;
        }
    }
    return n < max ? n : max;
}

typedef struct {
    float *heights;
    int    cols, rows;
    float  x0, y0;
    float  posts[512][5];
    int    post_count;
} Field;

static float field_height(const Field *f, float x, float y) {
    const int c = (int)(x - f->x0 + 0.5f), r = (int)(y - f->y0 + 0.5f);
    if (c < 0 || c >= f->cols || r < 0 || r >= f->rows) return -1000.0f;
    return f->heights[r * f->cols + c];
}

// The post standing at (x, y), or NULL
static const float *post_at(const Field *f, float x, float y) {
    for (int i = 0; i < f->post_count; i++)
        if (fabsf(f->posts[i][0] - x) <= GRID_STEP && fabsf(f->posts[i][1] - y) <= GRID_STEP) return f->posts[i];
    return NULL;
}

static void test_placement(void) {
    char *text = read_text(VALLEY_TERRAIN);
    CHECK(text != NULL);
    if (!text) return;
    static Field f;
    float v[2];
    CHECK(json_numbers(text, "origin", v, 2) == 2);
    f.x0 = v[0];
    f.y0 = v[1];
    const char *c = strstr(text, "\"cols\":"), *r = strstr(text, "\"rows\":");
    CHECK(c && r);
    f.cols = c ? atoi(c + 7) : 0;
    f.rows = r ? atoi(r + 7) : 0;
    f.heights = malloc(sizeof(float) * (size_t)(f.cols * f.rows + 1));
    CHECK(f.heights && json_numbers(text, "heights", f.heights, f.cols * f.rows) == f.cols * f.rows);
    f.post_count = json_numbers(text, "posts", &f.posts[0][0], 512 * 5) / 5;
    CHECK(f.post_count > VALLEY_LANTERNS);
    // Each lantern: a post at its foot as wide as the lantern's (0.55) and up
    // to its finial (2.0 above the foot), the ground under it at the foot
    int lanterns = 0;
    for (int i = 0; i < VALLEY_LANTERNS; i++) {
        const float *a = valley_lantern_at[i], *p = post_at(&f, a[0], a[1]);
        CHECK(p != NULL);
        if (!p) continue;
        lanterns += fabsf(p[2] - 0.55f) <= GRID_STEP && fabsf(p[4] - (a[2] + 2.0f)) <= GRID_STEP;
        CHECK_NEAR(field_height(&f, roundf(a[0]), a[1]), a[2], GRID_STEP);
    }
    CHECK(lanterns == VALLEY_LANTERNS);
    // The gate's posts: 0.6 wide, as high as their shadow's proxy
    for (int i = 0; i < VALLEY_GATE_POSTS; i++) {
        const float *a = valley_gate_post_at[i], *p = post_at(&f, a[0], a[1]);
        CHECK(p != NULL);
        if (p) CHECK(fabsf(p[2] - 0.6f) <= GRID_STEP && fabsf(p[4] - VALLEY_GATE_POST_TOP) <= GRID_STEP);
        if (p) CHECK(VALLEY_GATE_POST_HALF <= p[2]);        // the proxy inside the post's radius
    }
    // The lantern's proxy under the top the field gives a lantern's post (2
    // units above its foot) and inside its radius (0.55) but for the roof's
    // eaves, which the walker's circle leaves out as the model does
    for (int i = 0; i < VALLEY_LANTERNS; i++) {
        const float *a = valley_lantern_at[i], *p = post_at(&f, a[0], a[1]);
        if (!p) continue;
        CHECK(a[2] + VALLEY_LANTERN_TOP <= p[4]);
        CHECK(VALLEY_LANTERN_LAMP_HALF * 1.4142f <= p[2] + GRID_STEP);    // the lamp's corners
    }
    // The pedestal: a post at the shrine's centre whose top is the relic's
    // blob's ground; the plinth's upper step around it, the projection's plane
    const float *ped = post_at(&f, valley_shrine_at[0], valley_shrine_at[1]);
    CHECK(ped != NULL);
    if (ped) CHECK_NEAR(ped[4], VALLEY_PEDESTAL_TOP, GRID_STEP);
    CHECK_NEAR(field_height(&f, valley_shrine_at[0] + 3.0f, valley_shrine_at[1] + 2.0f), VALLEY_PLINTH_TOP, GRID_STEP);
    CHECK_NEAR(field_height(&f, valley_shrine_at[0] - 4.0f, valley_shrine_at[1] - 3.0f), VALLEY_PLINTH_TOP, GRID_STEP);
    // The fireflies' emitters: their height above the ground under them
    for (int i = 0; i < VALLEY_FLY_EMITTERS; i++) {
        const float *a = valley_fly_at[i];
        CHECK_NEAR(a[2] - field_height(&f, a[0], a[1]), VALLEY_FLY_HEIGHT, GRID_STEP);
    }
    free(f.heights);
    free(text);
}

// The projected shadows' sun (valley_calc.h): a sun above the minimum kept, a
// low one raised with its heading, straight down and no length straight up;
// the shadow's reach away from the sun, its length capped by the minimum
static void test_shadow_sun(void) {
    const float s30 = 0.5f, c30 = 0.8660254f;
    float out[3];
    // The bake's dusk sun (33 degrees): kept, made unit
    const float dusk[3] = {-0.7625f * 2.0f, 0.5447f * 2.0f, 0.3486f * 2.0f};
    valley_shadow_sun(dusk, s30, c30, out);
    CHECK_NEAR(out[0], -0.7625, 2e-3);
    CHECK_NEAR(out[1], 0.5447, 2e-3);
    CHECK_NEAR(out[2], 0.3486, 2e-3);
    // Sun Dir = Sunset (11.5 degrees): raised to 30, the heading kept
    const float sunset[3] = {0.866f, 0.200f, 0.458f};
    valley_shadow_sun(sunset, s30, c30, out);
    CHECK_NEAR(out[1], 0.5, 1e-5);
    CHECK_NEAR(out[0] * out[0] + out[1] * out[1] + out[2] * out[2], 1.0, 1e-4);
    CHECK_NEAR(out[2] / out[0], 0.458f / 0.866f, 1e-4);
    CHECK(out[0] > 0.0f && out[2] > 0.0f);
    // A sun under the horizon: raised as well, never a shadow cast upward
    const float under[3] = {1.0f, -0.3f, 0.0f};
    valley_shadow_sun(under, s30, c30, out);
    CHECK_NEAR(out[1], 0.5, 1e-5);
    CHECK_NEAR(out[0], c30, 1e-5);
    // Straight down, and no length: straight up
    const float down[3] = {0.0f, -1.0f, 0.0f}, none[3] = {0.0f, 0.0f, 0.0f};
    valley_shadow_sun(down, s30, c30, out);
    CHECK(out[0] == 0.0f && out[1] == 1.0f && out[2] == 0.0f);
    valley_shadow_sun(none, s30, c30, out);
    CHECK(out[0] == 0.0f && out[1] == 1.0f && out[2] == 0.0f);
    // The reach: away from the sun, height / tan(elevation) long; at the
    // minimum elevation 1.73 x the height, the longest a shadow gets
    valley_shadow_sun(sunset, s30, c30, out);
    float dx, dz;
    valley_shadow_reach(out, 2.0f, &dx, &dz);
    CHECK_NEAR(sqrtf(dx * dx + dz * dz), 2.0f * c30 / s30, 1e-3);
    CHECK(dx < 0.0f && dz < 0.0f);
    const float top[3] = {0.0f, 1.0f, 0.0f};
    valley_shadow_reach(top, 5.0f, &dx, &dz);
    CHECK(dx == 0.0f && dz == 0.0f);
}

// Valley Light = Sun (valley_calc.h): the time of day's colours as tints, and
// a light that keeps a dusk bake about as bright as it is, not dark twice
static void test_sun_light(void) {
    float t[3];
    // Dusk's sun (0.5, 0.3, 0.5): its brightest channel 1, half-way to white
    const float dusk_sun[3] = {0.50f, 0.30f, 0.50f};
    valley_light_tint(dusk_sun, t);
    CHECK_NEAR(t[0], 1.0, 1e-6);
    CHECK_NEAR(t[1], 0.8, 1e-6);
    CHECK_NEAR(t[2], 1.0, 1e-6);
    // Black (a preset with no light) and negative channels: white, no negative tint
    const float black[3] = {0.0f, 0.0f, 0.0f}, odd[3] = {-1.0f, 0.5f, 0.25f};
    valley_light_tint(black, t);
    CHECK(t[0] == 1.0f && t[1] == 1.0f && t[2] == 1.0f);
    valley_light_tint(odd, t);
    CHECK_NEAR(t[0], 0.5, 1e-6);
    CHECK_NEAR(t[1], 1.0, 1e-6);
    CHECK_NEAR(t[2], 0.75, 1e-6);
    // Every preset: a face turned from the sun keeps at least about half its
    // bake, a level face under a 35-degree sun about 0.8 to 1 of it (the
    // preset's own light gave Dusk 0.23 at most)
    for (int p = 0; p < ATMOSPHERE_PRESET_COUNT; p++) {
        float amb[3], sun[3];
        valley_light_tint(atmosphere_presets[p].lighting.ambient, amb);
        valley_light_tint(atmosphere_presets[p].lighting.sun_color, sun);
        for (int c = 0; c < 3; c++) {
            const float away = VALLEY_SUN_AMBIENT * amb[c];
            const float level = away + VALLEY_SUN_DIRECT * sun[c] * 0.574f;
            CHECK(away >= 0.27f && away <= 0.56f);
            CHECK(level >= 0.6f && level <= 1.3f);
        }
    }
}

void run_valley_tests(void) {
    RUN_TEST(test_sun_light);
    RUN_TEST(test_shadow_sun);
    RUN_TEST(test_fog_scale);
    RUN_TEST(test_flame_at);
    RUN_TEST(test_within);
    RUN_TEST(test_flame_variety);
    RUN_TEST(test_fx_names);
    RUN_TEST(test_shared_rows);
    RUN_TEST(test_placement);
}

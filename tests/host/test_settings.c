#include "test.h"
#include "ui/settings.h"
#include "scenes/game_settings.h"
#include "render/camera.h"
#include "render/lighting.h"
#include "render/atmosphere.h"
#include "engine/display_opts.h"
#include <string.h>

// Options in a menu (src/ui/settings.c): first the engine's mechanism with a
// small table of this test's own (no demo data needed), then the demo's real
// table (src/scenes/game_settings.c): the menu built from it, the typed
// values and the change tracking (ROADMAP_v2 S8, D10, D27; Wave 5 WC5).

static Menu menu;

// ============================================================
// A game of the test's own: two tabs, one option of each type, two
// remappable actions
// ============================================================

enum { T_TAB_GAME, T_TAB_KEYS, T_TAB_COUNT };
enum { T_MUSIC, T_SPEED, T_TINT, T_DIR, T_RESTART, T_VOLUME, T_OPTION_COUNT };
enum { TA_JUMP = ACTION_GAME_FIRST, TA_FIRE, TA_PAUSE };

static const char *const t_off_on[] = {"Off", "On"};
static const bool        t_off_on_v[] = {false, true};
static const char *const t_speed[] = {"Slow", "Fast", "Turbo"};
static const int         t_speed_v[] = {1, 2, 4};
static const char *const t_tint[] = {"Red", "Blue"};
static const color_t     t_tint_v[] = {{0xFF, 0, 0, 0xFF}, {0, 0, 0xFF, 0xFF}};
static const char *const t_dir[] = {"Up", "Down"};
static const float       t_dir_v[][3] = {{0, 1, 0}, {0, -1, 0}};
static const char *const t_go[] = {"---", "Go!"};
static const char *const t_volume[] = {"Low", "High"};
static const float       t_volume_v[] = {0.25f, 1.0f};

static const SettingDef t_defs[T_OPTION_COUNT] = {
    [T_MUSIC]   = { T_TAB_GAME, "Music",   t_off_on, 2, 1, SETTING_TYPE_BOOL,   t_off_on_v, 2, 0 },
    [T_SPEED]   = { T_TAB_GAME, "Speed",   t_speed,  3, 1, SETTING_TYPE_INT,    t_speed_v,  3, 0 },
    [T_TINT]    = { T_TAB_GAME, "Tint",    t_tint,   2, 0, SETTING_TYPE_COLOR,  t_tint_v,   2, 0 },
    [T_DIR]     = { T_TAB_GAME, "Dir",     t_dir,    2, 0, SETTING_TYPE_VEC3,   t_dir_v,    2, 0 },
    [T_RESTART] = { T_TAB_GAME, "Restart", t_go,     2, 0, SETTING_TYPE_ACTION, NULL,       0, 0 },
    [T_VOLUME]  = { T_TAB_KEYS, "Volume",  t_volume, 2, 1, SETTING_TYPE_FLOAT,  t_volume_v, 2, SETTING_NO_SWEEP },
};
static const ActionBinding t_bindings[] = {
    BIND(TA_JUMP, BTN_A), BIND(TA_FIRE, BTN_B), BIND(TA_PAUSE, BTN_START),
};
static const char *const t_action_names[] = {"Jump", "Fire"};
static const int t_buttons[] = {BTN_A, BTN_B, BTN_Z};
static const SettingsControls t_controls = {
    .tab = T_TAB_KEYS, .first_action = TA_JUMP, .count = 2, .names = t_action_names,
    .defaults = t_bindings, .default_count = 3, .buttons = t_buttons, .button_count = 3,
};
static const char *const t_tabs[T_TAB_COUNT] = {"Game", "Keys"};
static const SettingsTable t_table = {
    .options = t_defs, .count = T_OPTION_COUNT, .tabs = t_tabs, .tab_count = T_TAB_COUNT,
    .controls = &t_controls,
};
#define T_JUMP_ROW T_OPTION_COUNT                   // the Controls rows follow the options
#define T_FIRE_ROW (T_OPTION_COUNT + 1)

static void fresh_own(void) {
    menu_init(&menu, "Own");
    settings_init(&menu, &t_table);
}

// The tabs and rows come from the table alone; the Controls rows are built
// from the actions' names, default bindings and the bindable buttons
static void test_own_menu_built(void) {
    fresh_own();
    CHECK(menu.tab_count == 2);
    CHECK(strcmp(menu.tabs[0].label, "Game") == 0 && strcmp(menu.tabs[1].label, "Keys") == 0);
    CHECK(menu.tabs[0].item_count == 5);
    CHECK(menu.tabs[1].item_count == 3);                       // Volume, then Jump and Fire
    CHECK(settings_count() == T_OPTION_COUNT + 2);
    CHECK(strcmp(menu.tabs[0].items[1].label, "Speed") == 0 && menu.tabs[0].items[1].selected == 1);
    CHECK(strcmp(menu.tabs[1].items[1].label, "Jump") == 0);
    CHECK(strcmp(menu.tabs[1].items[2].label, "Fire") == 0);
    CHECK(strcmp(menu.tabs[1].items[2].options[2], "Z") == 0);  // pad_button_name()
    CHECK(settings_def(T_FIRE_ROW)->tab == T_TAB_KEYS);
    CHECK(settings_control_id(TA_JUMP) == T_JUMP_ROW);
    CHECK(settings_control_id(TA_FIRE) == T_FIRE_ROW);
    CHECK(settings_control_id(TA_PAUSE) == -1);                // not remappable
    CHECK(settings_int(T_JUMP_ROW) == BTN_A && settings_int(T_FIRE_ROW) == BTN_B);
}

// Every type through its accessor
static void test_own_values(void) {
    fresh_own();
    CHECK(settings_bool(T_MUSIC) == true);
    CHECK(settings_int(T_SPEED) == 2);
    color_t c = settings_color(T_TINT);
    CHECK(c.r == 0xFF && c.b == 0);
    CHECK_NEAR(settings_vec3(T_DIR)[1], 1.0, 1e-6);
    CHECK_NEAR(settings_float(T_VOLUME), 1.0, 1e-6);
    CHECK(strcmp(settings_choice_name(T_SPEED), "Fast") == 0);
    settings_step_choice(T_SPEED, 1);
    settings_step_choice(T_SPEED, 1);                          // wraps
    CHECK(settings_int(T_SPEED) == 1);
    settings_set_bool(T_MUSIC, false);
    CHECK(settings_set_int(T_SPEED, 4) && settings_choice(T_SPEED) == 2);   // by value
    CHECK(!settings_set_int(T_SPEED, 3) && settings_int(T_SPEED) == 4);       // no such value: unchanged
    CHECK(settings_choice(T_MUSIC) == 0);
    settings_set_choice(T_DIR, 1);
    CHECK_NEAR(settings_vec3(T_DIR)[1], -1.0, 1e-6);
    CHECK(!settings_trigger(T_RESTART));
    settings_set_choice(T_RESTART, 1);
    CHECK(settings_trigger(T_RESTART) && !settings_trigger(T_RESTART));
}

// Changes, ranges, scope and greys work on any table
static void test_own_changes_and_scope(void) {
    fresh_own();
    CHECK(settings_take_range(0, settings_count() - 1));
    CHECK(!settings_take(T_SPEED));
    settings_set_choice(T_SPEED, 0);
    CHECK(settings_take(T_SPEED) && !settings_take(T_SPEED));
    settings_invalidate();
    CHECK(settings_take(T_TINT));

    static const SettingId offered[] = { T_MUSIC, T_FIRE_ROW };
    settings_set_scope(offered, 2);
    CHECK(!menu.tabs[0].items[0].disabled && menu.tabs[0].items[1].disabled);
    CHECK(menu.tabs[1].items[0].disabled && menu.tabs[1].items[1].disabled && !menu.tabs[1].items[2].disabled);
    settings_set_disabled(T_MUSIC, true);
    CHECK(menu.tabs[0].items[0].disabled);
    settings_set_scope(NULL, 0);
    CHECK(menu.tabs[0].items[0].disabled && !menu.tabs[0].items[1].disabled);   // the game's grey stays
}

// Controls: a change taken once, written into any context the game names
static void test_own_controls(void) {
    fresh_own();
    ActionContext p1, p2;
    action_context_init(&p1, "P1", 0, CTX_CONSUME, t_bindings, 3);
    action_context_init(&p2, "P2", 0, CTX_CONSUME, t_bindings, 3);
    CHECK(settings_take_controls());                           // everything counts as changed after init
    CHECK(!settings_take_controls());
    settings_set_choice(T_FIRE_ROW, 2);                        // Fire -> Z
    CHECK(settings_take(T_SPEED));                             // the options' changes are their own: pending since init
    CHECK(settings_take_controls());
    settings_apply_controls(&p1);
    settings_apply_controls(&p2);                              // a second player, the same mapping
    CHECK(action_context_button(&p1, TA_FIRE, 0) == BTN_Z);
    CHECK(action_context_button(&p2, TA_FIRE, 0) == BTN_Z);
    CHECK(action_context_button(&p1, TA_JUMP, 0) == BTN_A);
    CHECK(action_context_button(&p1, TA_PAUSE, 0) == BTN_START);   // not remappable: untouched
    CHECK(!settings_take_controls());
    settings_apply_controls(NULL);                             // ignored

    // A context that binds only some of the actions (Fire on the stick here,
    // Jump not at all) gets no button bindings added: a consuming context
    // would otherwise take those buttons from the contexts below it
    static const ActionBinding partial[] = { BIND_STICK(TA_FIRE, STICK_UP), BIND(TA_PAUSE, BTN_START) };
    ActionContext p3;
    action_context_init(&p3, "P3", 0, CTX_CONSUME, partial, 2);
    settings_apply_controls(&p3);
    CHECK(p3.count == 2);
    CHECK(action_context_button(&p3, TA_JUMP, 0) == BTN_NONE);
    CHECK(action_context_button(&p3, TA_FIRE, 0) == BTN_NONE);
    CHECK(action_context_button(&p3, TA_PAUSE, 0) == BTN_START);
}

// settings_init() again, on the same menu after menu_init(): starts over
static void test_own_again(void) {
    fresh_own();
    settings_set_disabled(T_TINT, true);
    settings_set_choice(T_SPEED, 2);
    menu_init(&menu, "Own");
    settings_init(&menu, &t_table);
    CHECK(menu.tab_count == 2 && menu.tabs[0].item_count == 5);
    CHECK(settings_choice(T_SPEED) == 1 && settings_int(T_SPEED) == 2);     // the default again
    CHECK(!menu.tabs[0].items[2].disabled);
    CHECK(settings_menu_tab(T_TAB_KEYS) == 1);
}

// Menu Sweep: action options, flagged options and Controls rows are left alone
static void test_own_no_sweep(void) {
    fresh_own();
    CHECK(menu_item_sweepable(&menu, 0, 0));                   // Music
    CHECK(!menu_item_sweepable(&menu, 0, 4));                  // Restart: an action
    CHECK(!menu_item_sweepable(&menu, 1, 0));                  // Volume: SETTING_NO_SWEEP
    CHECK(!menu_item_sweepable(&menu, 1, 1) && !menu_item_sweepable(&menu, 1, 2));   // Controls rows
}

// The table's tabs go after the menu's existing ones
static void test_own_after_other_tabs(void) {
    menu_init(&menu, "Own");
    static const char *const opts[] = {"A", "B"};
    int first = menu_add_tab(&menu, "Mine");
    menu_add_item(&menu, first, "Before", opts, 2, 1);
    settings_init(&menu, &t_table);
    CHECK(menu.tab_count == 3);
    CHECK(settings_menu_tab(T_TAB_GAME) == 1 && settings_menu_tab(T_TAB_KEYS) == 2);
    CHECK(strcmp(menu.tabs[2].items[0].label, "Volume") == 0);
    settings_set_choice(T_SPEED, 2);
    CHECK(menu.tabs[1].items[1].selected == 2 && settings_int(T_SPEED) == 4);
    CHECK(menu_get_value(&menu, 0, 0) == 1);                   // the game's own tab untouched
    settings_set_disabled(T_TINT, true);
    CHECK(menu.tabs[1].items[2].disabled && !menu.tabs[0].items[0].disabled);
}

// A table without Controls rows
static void test_own_no_controls(void) {
    static const SettingsTable bare = { .options = t_defs, .count = 4, .tabs = t_tabs, .tab_count = 1 };
    menu_init(&menu, "Bare");
    settings_init(&menu, &bare);
    CHECK(settings_count() == 4 && menu.tab_count == 1 && menu.tabs[0].item_count == 4);
    CHECK(!settings_take_controls());
    CHECK(settings_control_id(TA_JUMP) == -1);
    ActionContext p1;
    action_context_init(&p1, "P1", 0, CTX_CONSUME, t_bindings, 3);
    settings_apply_controls(&p1);
    CHECK(action_context_button(&p1, TA_JUMP, 0) == BTN_A);
}

// ============================================================
// The demo's table (src/scenes/game_settings.c)
// ============================================================

static void fresh(void) {
    menu_init(&menu, "Test");
    settings_init(&menu, &game_settings_table);
}

// Every option's choices and values line up, and the tabs are in menu order
// (the Controls rows are generated by settings_init)
static void test_table(void) {
    fresh();
    CHECK(settings_count() == SETTING_COUNT);
    int last_tab = 0;
    for (int id = 0; id < SETTING_COUNT; id++) {
        const SettingDef *d = settings_def((SettingId)id);
        CHECK(d->label != NULL && d->label[0] != '\0');
        CHECK(d->choices != NULL);
        CHECK(d->count >= 1 && d->count <= MENU_MAX_OPTIONS);
        CHECK(d->default_choice >= 0 && d->default_choice < d->count);
        for (int c = 0; c < d->count; c++)
            CHECK(d->choices[c] != NULL && d->choices[c][0] != '\0');
        if (d->type == SETTING_TYPE_ACTION) {
            CHECK(d->values == NULL && d->count == 2 && d->default_choice == 0);
        } else {
            CHECK(d->values != NULL);
            CHECK(d->value_count == d->count);          // one value per choice
        }
        CHECK(d->tab >= last_tab && d->tab < SETTINGS_TAB_COUNT);   // grouped by tab
        last_tab = d->tab;
    }
    CHECK(settings_def(SETTING_BINDING_FIRST)->tab == SETTINGS_TAB_CONTROLS);
}

// settings_init builds the five tabs from the table
static void test_menu_built(void) {
    fresh();
    CHECK(menu.tab_count == SETTINGS_TAB_COUNT);
    int item_in_tab[SETTINGS_TAB_COUNT] = {0};
    for (int id = 0; id < SETTING_COUNT; id++) {
        const SettingDef *d = settings_def((SettingId)id);
        const MenuItem *it = &menu.tabs[d->tab].items[item_in_tab[d->tab]++];
        CHECK(strcmp(it->label, d->label) == 0);
        CHECK(it->option_count == d->count);
        CHECK(it->selected == d->default_choice);
        CHECK(it->options[d->count - 1] == d->choices[d->count - 1]);
    }
    for (int t = 0; t < SETTINGS_TAB_COUNT; t++) {
        CHECK(strcmp(menu.tabs[t].label, game_settings_table.tabs[t]) == 0);
        CHECK(menu.tabs[t].item_count == item_in_tab[t]);
    }
    // Menu Sweep leaves Reset Scene and the Controls rows alone by their
    // flags (src/debug/testbed.c), not their labels; the rest is swept
    CHECK(!menu_item_sweepable(&menu, SETTINGS_TAB_GENERAL, SETTING_RESET_SCENE - SETTING_BG_COLOR));
    for (int i = 0; i < menu.tabs[SETTINGS_TAB_CONTROLS].item_count; i++)
        CHECK(!menu_item_sweepable(&menu, SETTINGS_TAB_CONTROLS, i));
    CHECK(menu_item_sweepable(&menu, SETTINGS_TAB_GENERAL, SETTING_BG_COLOR - SETTING_BG_COLOR));
    for (int i = 0; i < menu.tabs[SETTINGS_TAB_ENVIRON].item_count; i++)
        CHECK(menu_item_sweepable(&menu, SETTINGS_TAB_ENVIRON, i));

    // Controls: one option per remappable demo action, named and defaulted by
    // demo_controls.c; the choices are the bindable buttons, Start not among them
    CHECK(menu.tabs[SETTINGS_TAB_CONTROLS].item_count == DEMO_REMAP_COUNT);
    for (int a = DEMO_REMAP_FIRST; a < DEMO_REMAP_FIRST + DEMO_REMAP_COUNT; a++) {
        const SettingDef *d = settings_def(SETTING_BINDING(a));
        CHECK(settings_control_id((ActionId)a) == SETTING_BINDING(a));
        CHECK(strcmp(d->label, demo_action_names[a - ACTION_GAME_FIRST]) == 0);
        CHECK(settings_int(SETTING_BINDING(a)) == demo_default_button((ActionId)a));
    }
    CHECK(settings_control_id(ACT_MENU) == -1);
    const SettingDef *c0 = settings_def(SETTING_BINDING(DEMO_REMAP_FIRST));
    for (int c = 0; c < c0->count; c++) {
        int btn = ((const int *)c0->values)[c];
        CHECK(strcmp(c0->choices[c], pad_button_name((PadButton)btn)) == 0);
        CHECK(btn != BTN_START);
    }
}

// The typed accessors return the value of the selected choice
static void test_values(void) {
    fresh();
    CHECK(settings_bool(SETTING_DEBUG_TEXT) == true);          // "On" is choice 0
    CHECK(settings_bool(SETTING_SOUND) == false);              // default Off
    CHECK(settings_int(SETTING_FRAME_RATE) == 0);              // 60: the display's rate
    CHECK(settings_int(SETTING_ATMOSPHERE) == -1);             // Custom
    CHECK(settings_int(SETTING_CAMERA_MODE) == CAMERA_MODE_ORBITAL);
    CHECK(settings_int(SETTING_LATENCY) == LATENCY_LOW);
    CHECK(settings_bool(SETTING_RUMBLE));
    CHECK(settings_int(SETTING_VI_FILTER) == DISPLAY_FILTER_DEFAULT);   // the engine's boot display
    CHECK(settings_int(SETTING_GAMMA) == DISPLAY_GAMMA_DEFAULT);
    CHECK(settings_def(SETTING_GAMMA)->tab == SETTINGS_TAB_GENERAL);
    CHECK_NEAR(settings_float(SETTING_SFX_VOLUME), 0.8, 1e-6);
    CHECK_NEAR(settings_float(SETTING_AMBIENT), 0.20, 1e-6);    // D27: the menu's 20 %
    CHECK_NEAR(settings_float(SETTING_POINT_RADIUS), 300.0, 1e-6);
    color_t bg = settings_color(SETTING_BG_COLOR);
    CHECK(bg.r == 0x60 && bg.g == 0x80 && bg.b == 0xD0 && bg.a == 0xFF);   // Light Blue
    CHECK(strcmp(settings_choice_name(SETTING_BG_COLOR), "Light Blue") == 0);

    settings_set_choice(SETTING_SUN_DIR, 3);                   // Sunset
    const float *dir = settings_vec3(SETTING_SUN_DIR);
    CHECK_NEAR(dir[0], 0.866, 1e-6);
    CHECK_NEAR(dir[1], 0.200, 1e-6);
    CHECK_NEAR(dir[2], 0.458, 1e-6);
    settings_set_choice(SETTING_ATMOSPHERE, 5);
    CHECK(settings_int(SETTING_ATMOSPHERE) == ATMOSPHERE_SUNSET);
    settings_set_choice(SETTING_SHADOWS, 2);
    CHECK(settings_int(SETTING_SHADOWS) == SHADOW_PROJECTED);
    settings_set_choice(SETTING_SHADOWS, 7);                   // out of range: ignored
    CHECK(settings_int(SETTING_SHADOWS) == SHADOW_PROJECTED);

    settings_step_choice(SETTING_CAMERA_MODE, -1);             // wraps: Orbital -> Follow
    CHECK(settings_int(SETTING_CAMERA_MODE) == CAMERA_MODE_FOLLOW);
    settings_step_choice(SETTING_CAMERA_MODE, 1);
    CHECK(settings_int(SETTING_CAMERA_MODE) == CAMERA_MODE_ORBITAL);

    settings_set_bool(SETTING_SOUND, true);                    // finds "On" (choice 0)
    CHECK(settings_choice(SETTING_SOUND) == 0 && settings_bool(SETTING_SOUND));
    settings_set_bool(SETTING_FOG, true);                      // finds "On" (choice 1)
    CHECK(settings_choice(SETTING_FOG) == 1);

    settings_set_disabled(SETTING_FOG_NEAR, true);
    CHECK(menu.tabs[SETTINGS_TAB_ENVIRON].items[2].disabled);
    settings_set_disabled(SETTING_FOG_NEAR, false);
    CHECK(!menu.tabs[SETTINGS_TAB_ENVIRON].items[2].disabled);
}

// A scene's scope greys out every option it does not offer, on top of what
// the game greyed out, and both come back as they were
static void test_scope(void) {
    fresh();
    const MenuItem *env = menu.tabs[SETTINGS_TAB_ENVIRON].items;
    const MenuItem *snd = menu.tabs[SETTINGS_TAB_SOUND].items;
    const MenuItem *gen = menu.tabs[SETTINGS_TAB_GENERAL].items;
    settings_set_disabled(SETTING_SFX_VOLUME, true);           // the game's own grey
    CHECK(settings_offered(SETTING_FOG_NEAR));

    static const SettingId offered[] = { SETTING_FRAME_RATE, SETTING_SOUND, SETTING_SFX_VOLUME };
    settings_set_scope(offered, 3);
    CHECK(settings_offered(SETTING_FRAME_RATE) && !settings_offered(SETTING_FOG_NEAR));
    CHECK(!gen[SETTING_FRAME_RATE - SETTING_BG_COLOR].disabled);
    CHECK(gen[SETTING_CAMERA_MODE - SETTING_BG_COLOR].disabled);
    CHECK(!snd[0].disabled);                                   // Sound: offered
    CHECK(snd[1].disabled);                                    // SFX volume: offered, greyed by the game
    CHECK(snd[2].disabled);                                    // Music volume: not offered
    for (int i = 0; i < menu.tabs[SETTINGS_TAB_ENVIRON].item_count; i++) CHECK(env[i].disabled);
    for (int i = 0; i < menu.tabs[SETTINGS_TAB_CONTROLS].item_count; i++)
        CHECK(menu.tabs[SETTINGS_TAB_CONTROLS].items[i].disabled);

    // Greying inside a scope is remembered, not shown twice
    settings_set_disabled(SETTING_FOG_NEAR, true);
    settings_set_disabled(SETTING_SFX_VOLUME, false);
    CHECK(env[2].disabled && !snd[1].disabled);

    // A value still reads and changes from code while it is not offered
    settings_set_choice(SETTING_SHADOWS, 2);
    CHECK(settings_int(SETTING_SHADOWS) == SHADOW_PROJECTED);

    settings_set_scope(NULL, 0);
    CHECK(settings_offered(SETTING_FOG_NEAR));
    CHECK(env[2].disabled);                                    // the game's grey shows again
    CHECK(!env[1].disabled && !snd[2].disabled && !gen[SETTING_CAMERA_MODE - SETTING_BG_COLOR].disabled);
    for (int i = 0; i < menu.tabs[SETTINGS_TAB_CONTROLS].item_count; i++)
        CHECK(!menu.tabs[SETTINGS_TAB_CONTROLS].items[i].disabled);

    // settings_init starts without a scope and without greys
    settings_set_scope(offered, 3);
    fresh();
    CHECK(settings_offered(SETTING_FOG_NEAR) && !env[2].disabled);
}

// An action option fires once and puts itself back
static void test_trigger(void) {
    fresh();
    CHECK(!settings_trigger(SETTING_RESET_SCENE));
    settings_set_choice(SETTING_RESET_SCENE, 1);               // "Reset!"
    CHECK(settings_trigger(SETTING_RESET_SCENE));
    CHECK(settings_choice(SETTING_RESET_SCENE) == 0);
    CHECK(!settings_trigger(SETTING_RESET_SCENE));
}

// Change tracking: everything counts as changed after init and after
// settings_invalidate (D27); a take is per option; Cancel's revert counts
static void test_changes(void) {
    fresh();
    for (int id = 0; id < SETTING_COUNT; id++)
        CHECK(settings_take((SettingId)id));
    for (int id = 0; id < SETTING_COUNT; id++)
        CHECK(!settings_take((SettingId)id));

    settings_set_choice(SETTING_BRIGHTNESS, 0);
    CHECK(settings_take_range(SETTING_SUN_DIR, SETTING_SHADOW_DARKNESS));
    CHECK(!settings_take(SETTING_BRIGHTNESS));                 // the range took it
    CHECK(!settings_take_range(SETTING_SUN_DIR, SETTING_SHADOW_DARKNESS));

    settings_set_choice(SETTING_SUN_DIR, 1);                   // first of the range...
    settings_set_choice(SETTING_SHADOW_DARKNESS, 0);           // ...and last: both taken
    CHECK(settings_take_range(SETTING_SUN_DIR, SETTING_SHADOW_DARKNESS));
    CHECK(!settings_take(SETTING_SHADOW_DARKNESS));

    settings_set_choice(SETTING_FOG_COLOR, 1);                 // back and forth between
    settings_set_choice(SETTING_FOG_COLOR, 0);                 // takes: not a change
    CHECK(!settings_take(SETTING_FOG_COLOR));

    settings_invalidate();
    CHECK(settings_take(SETTING_FOG_COLOR) &&
          settings_take(SETTING_BINDING(DEMO_REMAP_FIRST + DEMO_REMAP_COUNT - 1)));

    // The menu edits the live value; Cancel puts the old one back, which
    // counts as a change again (the demo re-applies it)
    settings_take_range(SETTING_BG_COLOR, (SettingId)(SETTING_COUNT - 1));
    menu_open(&menu);
    menu.active_tab = SETTINGS_TAB_LIGHTING;
    menu.tabs[SETTINGS_TAB_LIGHTING].cursor = 0;               // Sun Dir
    menu_change_value(&menu, 1);
    CHECK(settings_take(SETTING_SUN_DIR));
    menu_close(&menu, false);
    CHECK(settings_take(SETTING_SUN_DIR));
    CHECK(!settings_take(SETTING_SUN_DIR));

    // The demo's remapping: a changed Controls row reaches player 1's context
    ActionContext ctx;
    action_context_init(&ctx, "Demo", 0, CTX_CONSUME, demo_bindings, demo_binding_count);
    settings_set_choice(SETTING_BINDING(ACT_ZOOM_IN), 0);      // C-Up -> A
    CHECK(settings_take_controls());
    settings_apply_controls(&ctx);
    CHECK(action_context_button(&ctx, ACT_ZOOM_IN, 0) == BTN_A);
    CHECK(action_context_button(&ctx, ACT_CANCEL, 0) == BTN_B);
    CHECK(action_context_button(&ctx, ACT_MENU, 0) == BTN_START);
}

void run_settings_tests(void) {
    RUN_TEST(test_own_menu_built);
    RUN_TEST(test_own_values);
    RUN_TEST(test_own_changes_and_scope);
    RUN_TEST(test_own_controls);
    RUN_TEST(test_own_again);
    RUN_TEST(test_own_no_sweep);
    RUN_TEST(test_own_after_other_tabs);
    RUN_TEST(test_own_no_controls);
    RUN_TEST(test_table);
    RUN_TEST(test_menu_built);
    RUN_TEST(test_values);
    RUN_TEST(test_scope);
    RUN_TEST(test_trigger);
    RUN_TEST(test_changes);
}

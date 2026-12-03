#include "menu_driver.h"
#include "menu_view.h"
#include "../debug/profiler.h"

// The menu's view: its style and text slots are kept for the whole session,
// its text cache (a ~98 KB surface) only while the menu is open. The first
// draw after the menu opens creates the cache and renders the tab's text; the
// first draw after it closes, or the scene's cleanup, releases it
// (ROADMAP_v2 §6.3)
static Menu          *menu;
static MenuEventFn    on_event;
static MenuView       view;
static bool           view_ready;           // menu_view_init done
static bool           view_drawn;           // drawn since its cache was last released
static int            driver = -1;          // who drives the open menu (the UI context is on their stack)
static const UiStyle *style = &ui_style_debug;

static void emit(MenuEvent event) {
    if (on_event) on_event(event);
}

static void view_release(void) {
    if (!view_drawn) return;
    menu_view_free(&view);                  // freed once the RDP is past this frame
    view_drawn = false;
}

void menu_driver_setup(Menu *m, MenuEventFn fn) {
    menu = m;
    on_event = fn;
    driver = -1;
}

void menu_driver_begin(const SettingId *scope, int count) {
    driver = -1;
    settings_set_scope(scope, count);
    settings_invalidate();
}

bool menu_driver_update(ActionId open_action, bool may_open) {
    assertf(menu, "menu_driver_update: call menu_driver_setup() first");
    if (!menu) return false;
    int opener;
    MenuState before = menu_state(menu);
    MenuEvent event;
    if (menu->is_open) {
        UiInput ui = action_ui(driver);
        if (ui.start) menu_close(menu, true);
        else          menu_update(menu, &ui);
        MenuState after = menu_state(menu);
        if (menu_event(&before, &after, &ui, &event)) emit(event);
        if (!menu->is_open) {
            action_pop_context(driver, &action_ctx_ui);
            driver = -1;
        }
    } else if (may_open && action_any_pressed(open_action, &opener)) {
        menu_open(menu);
        driver = opener;
        action_push_context(opener, &action_ctx_ui);
        MenuState after = menu_state(menu);
        if (menu_event(&before, &after, NULL, &event)) emit(event);
    }
    return menu->is_open;
}

void menu_driver_draw(void) {
    // Checked here rather than where the menu closes, so every way of closing
    // it (the player, a scripted tour) releases the cache
    assertf(menu, "menu_driver_draw: call menu_driver_setup() first");
    if (!menu || !menu->is_open) {
        view_release();
        return;
    }
    PROF_BEGIN(PROF_MENU);
    if (!view_ready) {
        menu_view_init(&view, style, true);
        view_ready = true;
    }
    menu_draw(menu, &view);
    view_drawn = true;
    PROF_END(PROF_MENU);
}

void menu_driver_end(void) {
    // A menu still open here (Start pressed during a Reset Soak or the
    // fade-out of a scene switch) would stay open with nobody to drive it.
    // Closed as Cancel: the next scene's menu_driver_begin() makes every
    // option count as changed, so the reverted ones are applied again and the
    // scene and the menu agree
    if (menu && menu->is_open) menu_close(menu, false);
    for (int p = 0; p < ACTION_PLAYERS; p++) action_pop_context(p, &action_ctx_ui);
    driver = -1;
    // The text cache when no draw with the menu closed came after the close
    view_release();
    settings_set_scope(NULL, 0);
}

void menu_driver_set_style(const UiStyle *s) {
    style = s ? s : &ui_style_debug;
    if (view_ready) menu_view_set_style(&view, style);
}

const UiStyle *menu_driver_style(void) { return style; }

Menu *menu_driver_menu(void) { return menu; }

bool menu_driver_is_open(void) { return menu && menu->is_open; }

#ifndef VALLEY_ROWS_H
#define VALLEY_ROWS_H

/*
 * The Start menu rows the shrine valley shares with the demo's other scenes
 * (valley_scene.c; docs/SHOWCASE2.md, "The last art pass"). Pure: the
 * settings module only (ui/settings.h), checked by tests/host/test_valley.c.
 *
 * Two things go wrong with a row two scenes apply, and both are handled here:
 *   - a default that is not this scene's: Environ > Fog and Lighting > Shadows
 *     start Off for the Legacy scene, the valley wants them On and Projected.
 *     Such a row is the valley's own while it runs: the valley sets its own
 *     choice when it starts (its first value on the first visit, the player's
 *     last choice in the valley after that) and gives the row back as the
 *     other scene had it when it ends;
 *   - a row the other scene greyed out (settings_set_disabled()): Legacy greys
 *     Fog whenever a preset other than Custom is chosen and Panorama whenever
 *     its sky is off, and a scene's scope offers a row without clearing that.
 *     Every row listed here is shown again when the valley starts (the other
 *     scene greys it again when it applies its own options), and when it
 *     ends (the valley greys Sun Dir while its light is the bake's).
 * A row that is not the valley's own (Panorama, Shadow Dark, Sun Dir) keeps
 * one choice for both scenes.
 */

#include <stdbool.h>
#include <string.h>
#include "../ui/menu.h"
#include "../ui/settings.h"

typedef struct {
    SettingId id;
    bool      own;          // the valley keeps a choice of its own in this row
    int       first;        // an own row's choice on the valley's first visit, as its value:
                            //   0 or 1 for a bool row, the int for an int row
    int       mine;         // an own row's choice index in the valley, -1 before its first visit
    int       theirs;       // an own row's choice index when the valley started
} ValleyRow;

// The valley starts: its own choices in, every listed row shown
static inline void valley_rows_enter(ValleyRow *rows, int n) {
    for (int i = 0; i < n; i++) {
        ValleyRow *r = &rows[i];
        if (r->own) {
            r->theirs = settings_choice(r->id);
            if (r->mine >= 0) settings_set_choice(r->id, r->mine);
            else if (settings_def(r->id)->type == SETTING_TYPE_BOOL) settings_set_bool(r->id, r->first != 0);
            else settings_set_int(r->id, r->first);
        }
        settings_set_disabled(r->id, false);
    }
}

// The valley ends (or resets): its own choices kept, the rows given back, and
// every listed row shown (the valley greys some by its own state, Sun Dir with
// the baked light; the next scene greys again what it greys)
static inline void valley_rows_leave(ValleyRow *rows, int n) {
    for (int i = 0; i < n; i++) {
        ValleyRow *r = &rows[i];
        settings_set_disabled(r->id, false);
        if (!r->own) continue;
        r->mine = settings_choice(r->id);
        settings_set_choice(r->id, r->theirs);
    }
}

// Whether the menu shows a row enabled (neither greyed by a scene nor outside
// the running scene's scope): what a player can change. The menu the settings
// were built on (settings_init()); false for a row it does not hold
static inline bool valley_row_shown(const Menu *menu, SettingId id) {
    const SettingDef *d = settings_def(id);
    const int tab = settings_menu_tab(d->tab);
    if (!menu || tab < 0 || tab >= menu->tab_count) return false;
    const MenuTab *t = &menu->tabs[tab];
    for (int k = 0; k < t->item_count; k++)
        if (t->items[k].label && strcmp(t->items[k].label, d->label) == 0) return !t->items[k].disabled;
    return false;
}

#endif

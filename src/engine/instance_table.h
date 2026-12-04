#ifndef ENGINE_INSTANCE_TABLE_H
#define ENGINE_INSTANCE_TABLE_H

/*
 * The running scene's per-object draw table, at a fixed D-cache colour.
 *
 * A scene that draws many objects from one table with one pinned loop reads
 * an entry per object between two mesh_draw() calls. Wherever a static table
 * happens to land, those reads evict something: stack lines, the vertex
 * cache, the rdpq state the triangle loop writes. This block sits at colour
 * 0x0920 (src/engine/hot_data.ld), inside the mesh geometry's colours on
 * purpose: there a read evicts clean geometry lines and nothing else.
 *
 * Games use it through render/instance.h (Wave 5 WC8): its two entry
 * layouts, their fill helpers and the engine's pinned loops over them. One
 * block for every scene, since only one scene runs at a time; scene_init()
 * empties it before every on_init (nothing in it survives a scene switch).
 * Only the first ENGINE_INSTANCE_TABLE_HOT bytes are clear of the projected
 * shadows' state at 0x0F20: what a shadow loop reads stays inside them.
 */

#include <stdint.h>

#define ENGINE_INSTANCE_TABLE_BYTES 2048
#define ENGINE_INSTANCE_TABLE_HOT   1536

extern uint8_t engine_instance_table[ENGINE_INSTANCE_TABLE_BYTES];

#endif

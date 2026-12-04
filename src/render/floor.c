#include "floor.h"
#include "texture.h"
#include "../debug/stats.h"
#include "atmosphere.h"
#include "../engine/hot.h"
#include "../engine/engine_config.h"
#include <math.h>

// The size, tiles and colours are floor.h's (FLOOR_*)
#define TILE_COUNT       FLOOR_TILES
#define TILE_SIZE        (FLOOR_HALF_SIZE * 2.0f / TILE_COUNT)
#define VERT_COUNT       (TILE_COUNT + 1)

// Z bias (FLOOR_Z_BIAS, floor.h): push floor depth slightly farther to
// prevent Z-fighting with objects standing on it. At far orbital distances an
// object's foot and the floor map to nearly identical Z-buffer values (N64's
// 16-bit Z has very coarse quantization past ~0.96). A small additive bias
// gives several extra Z-buffer steps of clearance without visible artifacts.
// The RDP's decal Z mode cannot replace it: an object's foot meets the floor
// along a line, it is not coplanar with it. Shadows, which are, add the same
// bias and draw as decals (shadow.c).

// Checkered tile colours before lighting, light then dark (floor_set_colors,
// F16). floor_draw() reads them once per call; the per-tile path (point
// lights) takes the components from its own stack frame. Small data, pinned
// after the per-triangle constants above the render stack (engine/hot_data.ld,
// the colour 0x1E40 part)
static color_t floor_colors[2] = {
    {FLOOR_LIGHT_R, FLOOR_LIGHT_G, FLOOR_LIGHT_B, 0xFF},
    {FLOOR_DARK_R, FLOOR_DARK_G, FLOOR_DARK_B, 0xFF},
};

void floor_set_colors(color_t light, color_t dark) {
    floor_colors[0] = (color_t){light.r, light.g, light.b, 0xFF};
    floor_colors[1] = (color_t){dark.r, dark.g, dark.b, 0xFF};
}

void floor_get_colors(color_t *light, color_t *dark) {
    if (light) *light = floor_colors[0];
    if (dark) *dark = floor_colors[1];
}

// Compute additive point light contribution for a floor tile.
// Returns 0-255 intensity per channel (modulate with tile base color before adding).
// Floor normal = (0,1,0) so ndotl simplifies to just the Y component.
static ENGINE_HOT color_t floor_point_light_add(const LightConfig *light, float wx, float wz) {
    float r = 0, g = 0, b = 0;
    float pos_y = FLOOR_Y;

    for (int i = 0; i < light->point_light_count; i++) {
        const PointLight *pl = &light->point_lights[i];
        if (!pl->active) continue;

        float lx = pl->position.x - wx;
        float ly = pl->position.y - pos_y;
        float lz = pl->position.z - wz;

        float dist_sq = lx * lx + ly * ly + lz * lz;
        float radius_sq = pl->radius * pl->radius;
        if (dist_sq >= radius_sq) continue;

        float dist = sqrtf(dist_sq);
        if (dist < 0.001f) continue;

        // ndotl for floor normal (0,1,0) = ly / dist
        float ndotl = ly / dist;
        if (ndotl <= 0) continue;

        // Quadratic falloff: (1 - (d/r)^2)^2
        float t = dist / pl->radius;
        float atten = (1.0f - t * t);
        atten *= atten;
        atten *= pl->intensity;

        r += pl->color[0] * ndotl * atten;
        g += pl->color[1] * ndotl * atten;
        b += pl->color[2] * ndotl * atten;
    }

    if (r > 1.0f) r = 1.0f;
    if (g > 1.0f) g = 1.0f;
    if (b > 1.0f) b = 1.0f;

    return RGBA32((uint8_t)(r * 255), (uint8_t)(g * 255), (uint8_t)(b * 255), 0);
}

// Static to avoid stack usage on N64.
// TRIFMT_ZBUF format: {X, Y, Z} — 3 floats per vertex (no texture coords)
static float grid[VERT_COUNT][VERT_COUNT][3];
static float grid_depth[VERT_COUNT][VERT_COUNT];  // clip.w for CPU fog
static bool  grid_valid[VERT_COUNT][VERT_COUNT];

ENGINE_HOT void floor_draw(const Camera *cam, const LightConfig *light) {
    // Compute lighting for floor (normal faces up)
    float normal[3] = {0.0f, 1.0f, 0.0f};
    float view_dir[3] = {cam->view_dir.x, cam->view_dir.y, cam->view_dir.z};
    color_t lit = lighting_calculate(light, normal, view_dir, NULL);

    // Pre-compute lit tile colors
    const color_t base_light = floor_colors[0], base_dark = floor_colors[1];
    color_t col_light = RGBA32(
        (base_light.r * lit.r) / 255,
        (base_light.g * lit.g) / 255,
        (base_light.b * lit.b) / 255, 255);
    color_t col_dark = RGBA32(
        (base_dark.r * lit.r) / 255,
        (base_dark.g * lit.g) / 255,
        (base_dark.b * lit.b) / 255, 255);

    // Project all grid vertices once — shared edges eliminate sub-pixel gaps
    // between adjacent tiles that cause horizontal line artifacts.
    // Uses TRIFMT_ZBUF: only {X, Y, Z} needed (no texture on floor).
    for (int row = 0; row <= TILE_COUNT; row++) {
        for (int col = 0; col <= TILE_COUNT; col++) {
            float x = -FLOOR_HALF_SIZE + col * TILE_SIZE;
            float z = -FLOOR_HALF_SIZE + row * TILE_SIZE;

            vec3_t world_pos = {x, FLOOR_Y, z};
            vec4_t clip;
            mat4_mul_vec3(&clip, &cam->vp, &world_pos);

            // Reject vertices behind or very close to camera (prevents
            // extreme perspective divide and degenerate triangles)
            if (clip.w < 1.0f) {
                grid_valid[row][col] = false;
                continue;
            }

            float inv_w = 1.0f / clip.w;
            float sx = (clip.x * inv_w * 0.5f + 0.5f) * (float)ENGINE_SCREEN_W;
            float sy = (1.0f - (clip.y * inv_w * 0.5f + 0.5f)) * (float)ENGINE_SCREEN_H;

            // Guard band: reject vertices that would overflow RDP fixed-point
            if (sx < ENGINE_GUARD_X_MIN || sx > ENGINE_GUARD_X_MAX ||
                sy < ENGINE_GUARD_Y_MIN || sy > ENGINE_GUARD_Y_MAX) {
                grid_valid[row][col] = false;
                continue;
            }

            grid_valid[row][col] = true;
            grid_depth[row][col] = clip.w;
            grid[row][col][0] = sx;
            grid[row][col][1] = sy;
            float depth = clip.z * inv_w * 0.5f + 0.5f + FLOOR_Z_BIAS;
            if (depth > 1.0f) depth = 1.0f;
            grid[row][col][2] = depth;
        }
    }

    // Flat-colored rendering with Z-buffer
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_zbuf(true, true);

    const FogConfig *fog = atmosphere_get_fog();
    int tri_count = 0;
    bool has_pt = (light->point_light_count > 0);

    if (has_pt || fog->enabled) {
        // Per-tile rendering: point lights and/or fog need per-tile color
        color_t last_color = RGBA32(0, 0, 0, 0);

        for (int row = 0; row < TILE_COUNT; row++) {
            for (int col = 0; col < TILE_COUNT; col++) {
                if (!grid_valid[row][col]     || !grid_valid[row][col+1] ||
                    !grid_valid[row+1][col+1] || !grid_valid[row+1][col])
                    continue;

                int is_light = (row + col) & 1;
                color_t tile = is_light ? col_light : col_dark;

                // Add point light contribution per tile
                if (has_pt) {
                    float cx = -FLOOR_HALF_SIZE + (col + 0.5f) * TILE_SIZE;
                    float cz = -FLOOR_HALF_SIZE + (row + 0.5f) * TILE_SIZE;
                    color_t pt = floor_point_light_add(light, cx, cz);
                    const color_t base = is_light ? base_light : base_dark;
                    int fr = tile.r + (base.r * pt.r) / 255;
                    int fg = tile.g + (base.g * pt.g) / 255;
                    int fb = tile.b + (base.b * pt.b) / 255;
                    if (fr > 255) fr = 255;
                    if (fg > 255) fg = 255;
                    if (fb > 255) fb = 255;
                    tile = RGBA32(fr, fg, fb, 255);
                }

                // Apply fog blend
                if (fog->enabled) {
                    float avg_depth = (grid_depth[row][col] + grid_depth[row][col+1] +
                                       grid_depth[row+1][col+1] + grid_depth[row+1][col]) * 0.25f;
                    tile = fog_blend_color(tile, avg_depth);
                }

                if (tile.r != last_color.r || tile.g != last_color.g ||
                    tile.b != last_color.b) {
                    rdpq_set_prim_color(tile);
                    last_color = tile;
                }

                rdpq_triangle(&TRIFMT_ZBUF,
                    grid[row][col], grid[row][col+1], grid[row+1][col+1]);
                rdpq_triangle(&TRIFMT_ZBUF,
                    grid[row][col], grid[row+1][col+1], grid[row+1][col]);
                tri_count += 2;
            }
        }
    } else {
        // Fast batched path: no point lights, no fog (2 prim_color calls total)
        for (int pass = 0; pass < 2; pass++) {
            rdpq_set_prim_color(pass == 0 ? col_light : col_dark);

            for (int row = 0; row < TILE_COUNT; row++) {
                for (int col = 0; col < TILE_COUNT; col++) {
                    int is_light = (row + col) & 1;
                    if ((pass == 0) != is_light) continue;

                    if (!grid_valid[row][col]     || !grid_valid[row][col+1] ||
                        !grid_valid[row+1][col+1] || !grid_valid[row+1][col])
                        continue;

                    rdpq_triangle(&TRIFMT_ZBUF,
                        grid[row][col], grid[row][col+1], grid[row+1][col+1]);
                    rdpq_triangle(&TRIFMT_ZBUF,
                        grid[row][col], grid[row+1][col+1], grid[row+1][col]);
                    tri_count += 2;
                }
            }
        }
    }

    STATS_ADD(tris_floor, tri_count);
}

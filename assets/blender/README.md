# Blender sources

`.blend` files that author the engine's meshes and textures ([docs/BLENDER_MCP.md](../../docs/BLENDER_MCP.md)). Nothing in this folder is built into the ROM:

- meshes are exported with `tools/blender_mesh_export.py` to `assets/meshes/*.json`, which the build turns into ROM files (or to C builder code);
- textures and sprites are rendered or saved to top-level `assets/*.png`.

`.blend` files are committed as binary (`.gitattributes`), saved compressed. Blender's `*.blend1` backups are git-ignored.

## engine_template.blend

Start a new asset file from this one (File ▸ Open, then Save As). Scene `Engine`:

| | Setting | Engine counterpart |
|---|---|---|
| Axes | Blender's Z-up; no unit system | The exporter maps (x, y, z) → (x, z, −y) into the engine's Y-up |
| Size | Model around the origin inside `UnitBounds` (±1) | The object's `scale` sizes it (the demo's cube: 80) |
| Collection `Meshes` | What gets exported | |
| Collection `Guides` | Camera, sun and the bounds box: never exported | |
| `EngineCamera` | 60° vertical, 4:3, at azimuth 0, elevation 0.3 rad, distance 3.75; clip 0.25–25 | `CAMERA_DEFAULT` (distance 300, near 20, far 2000) for a model drawn at scale 80 |
| `EngineSun` | From Blender (1, −1, 1), strength π, the linear value of colour 0.85 / 0.80 / 0.70 | `lighting_init()`: direction (1, 1, 1), sun colour |
| World | The linear value of 0.15 / 0.15 / 0.20 | `lighting_init()`: ambient |
| Render | 320 × 240, EEVEE, view transform Standard | The engine's screen; colours as authored |

A render through `EngineCamera` shows what the mesh viewer shows from its start position: use it to check shape, proportions and colours. Brightness will not match pixel for pixel: the engine lights display (sRGB) values per face, Blender lights linear values per pixel.

## props.blend

The test meshes of Phase 3 S4, built from the template (objects in `Meshes`, side by side; the exporter ignores an object's location):

| Object | Triangles | Exported vertices | What it exercises |
|---|---|---|---|
| `Crate` | 12 | 24 | A textured material (`assets/crate.png`, saved from this file), six planar groups |
| `Barrel` | 60 | 48 | Smooth-shaded sides: one group of exactly 32 vertices (the group limit), flat caps |
| `Rock` | 80 | 240 | 80 flat faces: more planes than groups, so curved groups, split at 32 vertices; a geometry block near 8 KB |
| `Arch` | 56 | 90 | 16 planes exactly (the group limit), two materials; a geometry block over 3 KB |

        /* ---- Engine hot text (src/engine/hot_text.ld, ROADMAP_v2 D25) ------
         * Inserted into libdragon's n64.ld after the boot code by the Makefile.
         * The per-triangle render path is linked contiguously so that code that
         * runs interleaved never shares a line of the 16 KB direct-mapped
         * I-cache. Sections are selected by object file or function name:
         * renaming or splitting a render .c file means updating this list.
         *
         * Order matters because the block is over 16 KB: its last ~8.9 KB
         * wrap onto its first. The middle holds what several phases share:
         * the triangle, mode and buffer-switch paths, then fog, camera math
         * and lighting. After it, the tail: mesh_draw and the per-object loops
         * around it. Before it, the head: particle, shadow and floor code,
         * which never runs with mesh_draw, so the tail may wrap onto it. Each
         * phase's code, from its first function to its last, must fit in
         * 16 KB: the mesh phase from the middle to the end (~600 bytes spare
         * at Wave 5 WC8, debug build), and each
         * head phase from its own code to the last shared function it uses,
         * which sets the head's order: particles (up to mat4_mul_vec3, the
         * first of the camera math; 176 bytes spare since Phase 3 S7b's
         * textured particles), shadows (camera
         * math), the floor (lighting).
         * tools/hot_text.py verifies every render phase after each build.
         *
         * Texture loads (texture_bind -> libdragon's texture upload, ~7 KB)
         * are deliberately NOT here: with them the mesh phase needs ~17 KB and
         * would collide with rdpq_triangle_rsp. mesh_draw minimises uploads
         * instead (a texture already in TMEM is not uploaded again). */
        . = ALIGN(32);
        __engine_hot_start = .;
        /* The head, which the tail wraps onto (none of it runs with
         * mesh_draw), ordered by how far into the shared code each phase
         * reaches: particles (fog and mat4_mul_vec3) first, then the per-object
         * loops around the shadow code (ENGINE_HOT_HEAD, D35: the engine's
         * instance_shadow_casters and scene_shadow_casters since WC8) and the
         * shadow code (camera math), then the floor (lighting) with
         * fog_blend_color (ENGINE_HOT_FLOOR) */
        *render/particle_draw.o(.text.engine_hot)
        *(.text.engine_hot_head)
        *render/shadow.o(.text.engine_hot)
        *render/floor.o(.text.engine_hot)
        /* per-object loops around mesh_draw kept out of the tail, whose room is
         * the mesh code's (ENGINE_HOT_LOOP_ALT: the matrix table's,
         * instance_matrix_draw). The tail wraps onto the head: each such loop is
         * checked as a mesh phase of its own ("mesh_matrix", tools/hot_text.py),
         * which guarantees it shares no line with the mesh code */
        *(.text.engine_hot_loop_alt)
        *(.text.engine_hot_floor)
        /* libdragon triangle path: every rdpq_triangle() runs through these */
        *(.text.rdpq_triangle_rsp)
        *(.text.rdpq_triangle)
        *libm.a:libm_a-sf_floor.o(.text .text.*)
        *libm.a:libm_a-s_floor.o(.text .text.*)
        /* libdragon per group / per draw: prim colour, fog colour, mode changes, autosync */
        *(.text.__rdpq_write8_syncchange)
        *(.text.__rdpq_write8_syncchangeuse)
        *(.text.__rdpq_fixup_write8_syncchange)
        *(.text.__rdpq_write8)
        *(.text.__rdpq_autosync_change)
        *(.text.__rdpq_fixup_mode)
        *(.text.__rdpq_fixup_mode3)
        *(.text.__rdpq_fixup_mode4)
        *(.text.__rdpq_reset_render_mode)
        *(.text.rdpq_set_mode_standard)
        /* libdragon command-buffer switch. Without the frame queue the buffers
         * are 2 KB, so every drawing loop runs it every ~20-30 triangles, and
         * each switch clears the next buffer with memset. Unpinned, it landed
         * on one phase or another with each build: 40 lines of the shadow code
         * in S6.3, of the particle code in S7 (+3-4 %, D35). With the frame
         * queue (Phase 3 S2) it only moves on to the queue's next chunk */
        __engine_hot_rare = .;          /* the "rare zone" the warm block is placed on (below) */
        *(.text.rspq_next_buffer)
        *(.text.__rspq_deferred_poll)
        *(.text.rspq_flush_internal)
        *libc.a:libc_a-memset.o(.text .text.*)
        /* fog (mesh, particles and the floor) and camera math: shared */
        *render/atmosphere.o(.text.engine_hot)
        *render/camera.o(.text.engine_hot)
        *render/lighting.o(.text.engine_hot)
        *render/mesh.o(.text.engine_hot)
        /* the engine's per-object loops around mesh_draw (ENGINE_HOT_LOOP,
         * Wave 5 WC8), listed by object file so their order does not follow
         * the link order: the scene objects' loop, then the instance table's */
        *scene/scene.o(.text.engine_hot)
        *render/instance.o(.text.engine_hot)
        /* anything else marked ENGINE_HOT, last: a game's own loops around
         * mesh_draw (ENGINE_HOT_LOOP) wrap onto the head's shadow code */
        *(.text.engine_hot)
        __engine_hot_end = .;
        /* ---- Warm code (Wave 5 WC8, docs/HARDWARE.md "Warm code") ----------
         * Cold functions that run once per draw or per material change, in the
         * middle of the mesh phase: the smooth-shading light setup, the
         * translucent mode helper, the texture bind. They cannot join the hot
         * block (the mesh phase has no 4.5 KB to give), and left to the linker
         * they land on a different part of it with every build: on the lines
         * of fill_records and mesh_draw the light setup cost the Showcase 2 %
         * (WC5), the bind path 5 % of the texture steps (WC7).
         *
         * Here each gets a fixed I-cache colour, relative to the hot block:
         * the light setup starts on the first line of the "rare zone", the
         * ~1.6 KB of libdragon's buffer-switch code (__engine_hot_rare: with
         * the frame queue it hardly ever runs, yet the mesh phase holds its
         * lines), the bind path follows it (over the zone's rest, fog and the
         * matrix helpers), and the two helpers whose bodies mostly do not run
         * per draw end where the zone starts (over the mode-change code).
         * Five layouts were measured on the console (BENCHMARKS.md, WC7).
         *
         * The two offsets are slots counted back from the zone: 0xD40 - 0x800
         * bytes for set_mode_special, 0x800 for shade_records_cold. A function
         * that outgrows its slot makes the next padding wrap by 16 KB, which
         * tools/hot_text.py reports: raise both offsets by what it needs. */
        . += (0x4000 - ((. - __engine_hot_rare + 0xd40) & 0x3fff)) & 0x3fff;
        __engine_warm_start = .;
        *render/mesh.o(.text.set_mode_special .text.set_mode_special.*)
        . += (0x4000 - ((. - __engine_hot_rare + 0x800) & 0x3fff)) & 0x3fff;
        *render/mesh.o(.text.shade_records_cold .text.shade_records_cold.*)
        . += (0x4000 - ((. - __engine_hot_rare) & 0x3fff)) & 0x3fff;
        *render/lighting.o(.text.lighting_vertex_setup)
        *render/tmem.o(.text.tmem_bind)
        *render/texture.o(.text.texture_bind)
        /* Material effects (Phase 3 S11b): what the bind of a material with
         * effects runs at every draw, reached from texture_bind(): its tiles
         * are set once per material and frame (texture_fx.c keeps them while
         * nothing else binds), so every later draw runs only the check and
         * the mode bits mesh_draw()'s mode reset cleared. On the colours after
         * the bind path, about 1.7 KB of the matrix and light helpers, which
         * run before a group's bind, not between it and its triangles. The
         * tile setup (once per material and frame), loads, logs and the plain
         * materials' mip chain bind stay cold. */
        *render/texture.o(.text.bind_fx .text.bind_fx.* .text.texture_slot_entry)
        *render/texture_fx.o(.text.texture_fx_bind)
        *render/material_fx.o(.text.material_fx_time .text.material_fx_generation)
        *render/texture_fx.o(.text.fx_set_modes .text.fx_set_modes.* .text.fx_set_combiner .text.fx_set_combiner.*)
        __engine_warm_end = .;
        /* ---- The model path's fixed part (Phase 4 T5a, docs/HARDWARE.md) ----
         * A loop over Tiny3D objects runs, for every object, the module's
         * code, Tiny3D's matrix and state calls, libdragon's block call and
         * mode push and pop, and for an object that turns libm's sine and
         * cosine (through the engine's mat4_from_srt, which the module's
         * model_matrix_srt builds with; Tiny3D's own Euler builder and the
         * fmath sines it calls are left out: the block has no room for two
         * matrix paths, and a game builds its matrices through the module).
         * Left to the linker these landed on each other in one build and not
         * in the next: 3 to 8 us per object (BENCHMARKS.md, "Phase 4 · T4").
         *
         * What libdragon and libm contribute is linked here, in every build,
         * so that it has one place whether Tiny3D is switched on or not (a
         * build with Tiny3D keeps its twin's layout: tail.ld). Tiny3D's own
         * functions and the code marked MODEL_HOT (src/model/model_hot.h)
         * follow it in cache colour, not in address: tail.ld pads the tail
         * to the colour this part ends on. Together they are the model
         * block, one run of colours with no function on another's lines;
         * tools/hot_text.py checks it as the phase "model", with the pinned
         * functions above that the path also runs (__rdpq_write8,
         * __rdpq_autosync_change, mat4_from_srt, camera_sphere_visible).
         *
         * The colours it takes are the mesh code's, which a Tiny3D pass does
         * not run. sinf and cosf were on those colours before as well. */
        __engine_model_fixed_start = .;
        *(.text.rspq_block_run)
        *(.text.__rdpq_block_run_maybe_rdp .text.__rdpq_block_run_with_rdp .text.__rdpq_block_run_no_rdp)
        *(.text.rdpq_mode_push .text.rdpq_mode_pop)
        *libm.a:libm_a-sf_sin.o(.text .text.*)
        *libm.a:libm_a-sf_cos.o(.text .text.*)
        *libm.a:libm_a-kf_sin.o(.text .text.*)
        *libm.a:libm_a-kf_cos.o(.text .text.*)
        *libm.a:libm_a-ef_rem_pio2.o(.text .text.*)
        /* One size in every game, so that the part ends on one colour and
         * the code behind it does not move with it. Today's 3,096 bytes
         * leave 104. The linker
         * refuses to move the location counter backwards when the functions
         * outgrow it (a libdragon upgrade): raise the size then, and check
         * the model phase's room in tools/hot_text.py's output */
        . = __engine_model_fixed_start + 0xc80;
        __engine_model_fixed_end = .;
        /* make LAYOUT_PAD=N: N bytes here move all other code (layout_pad.c) */
        KEEP(*(.text.engine_layout_pad))
        /* ---- end of engine hot text --------------------------------------- */

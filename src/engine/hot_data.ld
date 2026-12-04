/* ---- Engine hot data (src/engine/hot_data.ld, ROADMAP_v2 D34) ----------
 * The VR4300 data cache is 8 KB, direct-mapped, 16-byte lines: addresses equal
 * modulo 8 KB ("the same colour") share a line. The stack sits at the top of
 * RDRAM, so the colours its render frames use are fixed (about 0x17F0-0x1DFF,
 * tools/hot_data.py computes them); static data follows the code, so without
 * this file its colours move whenever code changes size, and a variable a
 * drawing loop touches can land on the loop's own stack lines (D34: libdragon's
 * rspq_cur_pointer on mesh_draw's frame cost the triangle loop 14 %).
 *
 * src/engine/engine_ld.awk inserts each part below into libdragon's n64.ld
 * (build/<variant>/engine.ld, with hot_text.ld). Every variable has its own
 * input section (-fdata-sections), so groups are placed by name. The "_pad"
 * parts go between output sections, where "." is an absolute address, and
 * advance it to the group's colour; the other parts go first inside the
 * output section that would otherwise take those sections (a section goes to
 * the first rule that matches it in script order). Colours:
 *   0x0000  common, first in .sbss: libdragon's command queue and rdpq state,
 *           the engine's stats and profiler counters, the scene's draw list
 *           and the instance tables' counts (every drawing loop; several are
 *           $gp-relative, so this group must stay in small data)
 *   0x0200  triangle formats and the fog config (per triangle), then the
 *           camera and lighting copies every scene draws with (per vertex,
 *           object and face group; scene_draw() fills them, D35), first in
 *           .rodata; 0x0200-0x051B
 *   0x0700  floor grid                     (own NOLOAD section)
 *   0x0F20  projected shadows: state, then screen positions; indexed by
 *           vertex, only the first vertex_count entries are hot (the first
 *           128 vertices reach 0x171F)      (own NOLOAD section)
 *   0x0920  the running scene's per-object table (engine/instance_table.h:
 *           2 KB, to 0x111F; the benchmark's 32-byte entries, the showcase's
 *           80-byte ones, read once per object by the pinned object and
 *           shadow loops). It lies in the mesh geometry's colours
 *           on purpose: there it evicts two clean geometry lines per object.
 *           It fills what was the pad between the shadow scratch and the
 *           vertex cache, so it costs no RAM   (own NOLOAD section)
 *   0x1120  mesh vertex cache: records, then flags (1.5 KB, to 0x173F),
 *           above the colours a mesh geometry block may reach
 *           (ENGINE_GEOMETRY_COLOUR_MAX, engine/hot.h); the shadow scratch's
 *           colours, but another phase (own NOLOAD section; it sits in what
 *           was the pad before the particle pool)
 *   0x0300  particle pool, first in .bss (5.5 KB, to 0x18FF)
 *   0x1E00  unnamed constants (D37), first in .sdata. The compiler keeps the
 *           float constants of each source file in that file's .sdata block
 *           and loads them $gp-relative; they have no symbols. Unpinned,
 *           libdragon's triangle routine read nine of them from wherever
 *           the link put them: on the triangle formats' lines (0x0200) a
 *           drawn triangle cost 10.1 us, clear of them 9.0 (Phase 3 Wave 2
 *           sweep). Two parts, both above every render stack frame (they
 *           move with the frames above the scene's draw call, and
 *           hot_data.py checks the gap; the frames there, the frame loop's,
 *           are touched once a frame): from 0x1E00 the files whose pinned
 *           code runs once per object; from 0x1E40 to 0x1FFF, below the
 *           common group, the files with per-triangle and per-vertex code,
 *           then the floor's tile colours (Wave 5 WC8). A whole file's block
 *           is pinned, cold constants included (they cannot be told apart);
 *           the link fails when the first part outgrows 64 bytes, and
 *           hot_data.py when the second outgrows 448 or when pinned code
 *           reads an unnamed constant outside both.
 * The floor and shadow colours follow the end of small data (~0x0700) and of
 * each other, so their pads stay small; a group that grows past the next
 * colour costs a larger pad but keeps its colour.
 * make LAYOUT_PAD=N puts N bytes after each pinned group (and after the hot
 * text), so every static variable that is not pinned changes colour: the
 * benchmark must not move (src/engine/layout_pad.c, D35).
 * Everything between __bss_start and __bss_end, pads included, is zeroed at
 * boot. Each pad costs up to 8 KB of RAM (the one before .rodata also ROM);
 * about 10–20 KB in total (19.6 KB at S7.1). tools/hot_data.py (CI) checks
 * the colours, the contents, and that nothing pinned shares a line with the
 * stack of a loop using it.
 * Renaming a variable listed here means updating this file and PINNED there.
 */

/* ==== rodata_pad ==== */
    . = . + ((0x0200 - (. & 0x1FFF)) & 0x1FFF);   /* engine hot data (hot_data.ld) */

/* ==== rodata ==== */
        __engine_hot_rodata_start = .;
        *(.rodata.TRIFMT_ZBUF) *(.rodata.TRIFMT_ZBUF_TEX)
        *(.rodata.TRIFMT_ZBUF_SHADE) *(.rodata.TRIFMT_ZBUF_SHADE_TEX)
        *render/atmosphere.o(.data.g_fog)
        *scene/scene.o(.bss.view_camera .bss.view_light)
        __engine_hot_rodata_end = .;
        KEEP(*(.rodata.engine_layout_pad))

/* ==== sdata_pad ==== */
    . = . + ((0x1E00 - (. & 0x1FFF)) & 0x1FFF);   /* engine hot data (hot_data.ld) */

/* ==== sdata ==== */
        __engine_hot_sdata_pre = .;
        /* The files whose pinned code runs once per object: their unnamed
         * float constants (camera.o: mat4_from_srt's, 36 bytes), from colour
         * 0x1E00, above the render stack frames like the part below
         * (tools/hot_data.py: up to two lines on the top of the scene
         * callback's frame are a note). A game's own scene file with a pinned
         * per-object loop adds its .sdata here, after camera.o: 28 bytes are
         * left. Past 64 bytes the link fails with "cannot move location
         * counter backwards" at the line below */
        *render/camera.o(.sdata)
        __engine_hot_sdata_pre_end = .;
        . = 0x40;       /* relative to .sdata, which starts at colour 0x1E00: colour 0x1E40 */
        __engine_hot_sdata_start = .;
        *libdragon.a:rdpq_tri.o(.sdata)
        *libm.a:libm_a-sf_floor.o(.sdata)
        *libm.a:libm_a-s_floor.o(.sdata)
        *render/mesh.o(.sdata)
        *render/lighting.o(.sdata)
        *render/atmosphere.o(.sdata)
        *render/particle_draw.o(.sdata)
        *render/floor.o(.sdata)
        *render/shadow.o(.sdata)
        /* the floor's tile colours (floor_set_colors, Wave 5 WC8): last, so the
         * constants above keep their colours */
        *render/floor.o(.sdata.floor_colors)
        __engine_hot_sdata_end = .;

/* ==== sbss_pad ==== */
    . = . + ((0x0000 - (. & 0x1FFF)) & 0x1FFF);   /* engine hot data (hot_data.ld) */

/* ==== sbss ==== */
        __engine_hot_bss_start = .;
        *(.sbss.rspq_cur_pointer) *(.sbss.rspq_cur_sentinel) *(.sbss.rspq_block) *(.sbss.rspq_ctx)
        *(.sbss.rdpq_tracking) *(.sbss.rdpq_config) *(.sbss.__rdpq_inited) *(.bss.rdpq_block_state)
        *debug/profiler.o(.sbss.g_prof_on .bss.g_prof_calls .bss.g_prof_ticks)
        *debug/stats.o(.bss.g_stats_cur)
        *render/particle.o(.sbss.particle_initialized .sbss.particle_pool_allocated)
        /* the scene's draw order: scene_draw_objects() reads an index per object (Phase 3 S8) */
        *scene/scene.o(.bss.scene_draw_list .sbss.scene_draw_list)
        /* the instance tables' counts: instance_draw() reads its count after every object (Wave 5 WC8) */
        *render/instance.o(.sbss.instance_n .sbss.instance_matrix_n .bss.instance_n .bss.instance_matrix_n)
        __engine_hot_bss_common_end = .;
        KEEP(*(.sbss.engine_layout_pad))

/* ==== bss_pre ==== */
    /* engine hot data (hot_data.ld): floor grid */
    . = . + ((0x0700 - (. & 0x1FFF)) & 0x1FFF);
    .engine_hot_floor (NOLOAD) : {
        __engine_hot_bss_floor = .;
        *render/floor.o(.bss.grid_valid .bss.grid_depth .bss.grid)
    }
    /* projected shadows */
    . = . + ((0x0F20 - (. & 0x1FFF)) & 0x1FFF);
    .engine_hot_shadow (NOLOAD) : {
        __engine_hot_bss_shadow = .;
        *render/shadow.o(.bss.shadow_state .bss.shadow_scr)
    }
    /* the running scene's per-object table (engine/instance_table.h; the benchmark's since Phase 3
     * S12a, shared with the showcase since Wave 2) */
    . = . + ((0x0920 - (. & 0x1FFF)) & 0x1FFF);
    .engine_hot_bench (NOLOAD) : {
        __engine_hot_bss_bench = .;
        *engine/instance_table.o(.bss.engine_instance_table)
    }
    /* mesh vertex cache (Phase 3 S3): records, then flags (one pattern per
     * line, so the order is the script's, not the object file's) */
    . = . + ((0x1120 - (. & 0x1FFF)) & 0x1FFF);
    .engine_hot_vcache (NOLOAD) : {
        __engine_hot_bss_vcache = .;
        *render/mesh.o(.bss.mesh_vcache)
        *render/mesh.o(.bss.mesh_vflag)
    }
    /* particles: first in .bss */
    . = . + ((0x0300 - (. & 0x1FFF)) & 0x1FFF);

/* ==== bss ==== */
        __engine_hot_bss_particle = .;
        *render/particle.o(.bss.particle_pool)
        __engine_hot_bss_end = .;
        KEEP(*(.bss.engine_layout_pad))

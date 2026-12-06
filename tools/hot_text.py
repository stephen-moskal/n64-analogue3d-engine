#!/usr/bin/env python3
"""Check the hot-text layout of an engine ELF (ROADMAP_v2 D25).

The VR4300 instruction cache is 16 KB, direct-mapped, with 32-byte lines: two
code addresses that are equal modulo 16 KB share a cache line and evict each
other. Code that runs interleaved, such as a triangle loop and
rdpq_triangle_rsp, must therefore occupy disjoint line indexes, or every
triangle pays for refetching both (~1,100 cycles measured on the A3D).

src/engine/hot_text.ld links the render path contiguously at the start of
.text. This tool checks, for each render phase (the code that runs interleaved
while one kind of geometry is drawn):

  * every phase function exists and lies inside the hot block;
  * no two functions of the phase share an I-cache line;

Callees are followed transitively through the block, so code a phase reaches
indirectly (mesh_draw -> texture_bind -> libdragon's texture loads) is
checked too. Callees outside the block are listed: each can evict hot code
while the loop runs, unless it only runs on a rare path (COLD_OK).

Usage:
    python3 tools/hot_text.py build/debug/engine-debug.elf [--verbose]

Needs mips64-elf-nm / mips64-elf-objdump ($N64_INST/bin or PATH). Exits 1 on a
violation.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys

ICACHE_BYTES = 16 * 1024
LINE_BYTES = 32

# Every rdpq_triangle() runs through these (rdpq_triangle_rsp calls floorf and floor)
TRI_PATH = ["rdpq_triangle", "rdpq_triangle_rsp", "floorf", "floor"]
# Per group / per draw inside a phase: prim colour and mode changes
GROUP_PATH = ["__rdpq_write8_syncchange", "__rdpq_fixup_write8_syncchange",
              "__rdpq_fixup_mode", "__rdpq_fixup_mode3", "__rdpq_fixup_mode4",
              "rdpq_set_mode_standard"]
# libdragon's command-buffer switch. Without the frame queue the buffers are
# 2 KB: every ~20-30 triangles a full one is switched and the next cleared
# (D35: unpinned, this path took 40 lines of whichever phase it landed on,
# +3-4 %). With the frame queue (Phase 3 S2) it only moves on to the queue's
# next chunk, far less often; it stays pinned for the queue-off path
SWITCH_PATH = ["rspq_next_buffer", "__rspq_deferred_poll", "rspq_flush_internal", "memset"]

# Phase roots. Their direct callees inside the hot block join the phase
# automatically. A trailing '?' marks an optional root (skipped when absent).
# The per-object loops that call a phase's draw function for every object run
# interleaved with it too (D35: the benchmark's object loop took 36 of the
# mesh phase's lines), so they are roots of the phases they drive:
# ENGINE_HOT_LOOP / ENGINE_HOT_HEAD in src/engine/hot.h.
# The mesh phase is checked per scene where a scene has its own object loop
# on another scene's lines (ENGINE_HOT_LOOP_ALT: only one scene runs at a time).
#
# The engine's roots are listed here and must exist, except those marked '?':
# the engine's own per-object loops a game links only when it calls them
# (Wave 5 WC8: the instance tables, render/instance.h; the scene objects'
# shadow pass). The game's (its scenes' pinned loops, rarely needed since WC8)
# are in tools/hot_game.py: optional, a missing one is a note (ROADMAP_v2
# §7.8 F5: the checks pass without the demo's scenes).
ENGINE_DRAW = {                     # the phase's drawing functions: every variant of the phase has them
    "mesh":        ["mesh_draw"],
    "floor":       ["floor_draw"],
    "shadow":      ["shadow_begin", "shadow_draw_blob", "shadow_draw_projected"],
    "particle":    ["particle_draw"],
}
ENGINE_LOOPS = {                    # the engine's own per-object loops (not part of a variant phase)
    "mesh":        ["scene_draw_objects", "instance_draw?"],
    "shadow":      ["scene_shadow_casters?", "instance_shadow_casters?"],
}
# The engine's loops around mesh_draw() kept out of the tail (ENGINE_HOT_LOOP_ALT:
# the matrix table's, in the head, whose lines the tail wraps onto; a scene
# draws with one layout of the table at a time), each checked as a phase of its
# own, which guarantees it shares no line with the mesh code: the name, the
# engine phase it is a variant of, and its roots
ENGINE_VARIANTS = {
    "mesh_matrix": ("mesh", ["instance_matrix_draw"]),
}


def load_game():
    """tools/hot_game.py, or the file named by HOT_GAME_FILE; no file: no game roots."""
    path = os.environ.get("HOT_GAME_FILE") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "hot_game.py")
    game = {"ROOTS": {}, "VARIANTS": {}, "CHAINS": {}, "PHASES_USED": []}
    if os.path.exists(path):
        scope = {}
        with open(path, encoding="utf-8") as f:
            exec(compile(f.read(), path, "exec"), scope)
        for key in game:
            game[key] = scope.get(key, game[key])
    return game


GAME = load_game()
GAME_ROOTS = set()                  # names from hot_game.py: absent ones are noted, not failed
# Engine drawing functions that are not in the ELF. The linker drops what a
# game never calls (a game without particles has no particle_draw), so this is
# a note, unless the game's file names the phase in PHASES_USED: then the game
# says it draws that phase, and a missing root means a renamed function
ENGINE_ABSENT = []
# The engine's optional loops ('?') and variant loops: absent when a game does
# not call them, a note
ENGINE_OPTIONAL = {r.rstrip("?") for roots in ENGINE_LOOPS.values() for r in roots if r.endswith("?")}
ENGINE_OPTIONAL.update(r for _base, roots in ENGINE_VARIANTS.values() for r in roots)
# Every variant phase: the engine's, then the game's (a game's name wins)
VARIANTS = dict(ENGINE_VARIANTS)
VARIANTS.update(GAME["VARIANTS"])


def build_phases():
    phases = {}
    for phase, draw in ENGINE_DRAW.items():
        game = list(GAME["ROOTS"].get(phase, []))
        GAME_ROOTS.update(game)
        phases[phase] = draw + ENGINE_LOOPS.get(phase, []) + [g + "?" for g in game]
    for name, (base, roots) in VARIANTS.items():
        if name in GAME["VARIANTS"]:
            GAME_ROOTS.update(roots)
        phases[name] = ENGINE_DRAW[base] + [g + "?" for g in roots]
    return phases


PHASES = build_phases()
VARIANT_OF = {name: base for name, (base, _roots) in VARIANTS.items()}

# Callees allowed outside the block. Rare paths: block recording, palettes,
# asserts and logging; in the buffer switch, the wait for a busy RSP (time
# accounting), deferred calls that are due, and crash reports. And
# texture_bind (Phase 3 S6): it runs at every texture switch, but libdragon's
# load path (~7 KB) does not fit in the mesh phase's 16 KB window, so the TMEM
# owner (render/tmem.c) keeps loads to textures that are not resident; a hit
# runs texture_bind and tmem_bind only (cold, a few hundred bytes).
COLD_OK = {"shade_records_cold", "shade_records_cold.constprop.0",   # once per smooth draw: the light setup (S5)
           # once per translucent or decal material change, and once per shadow pass (S8)
           "set_mode_special", "set_mode_special.isra.0", "shadow_begin_depth", "shadow_begin_depth.isra.0",
           "texture_bind", "__rdpq_block_next_buffer", "__rdpq_block_reserve",
           "__rdpq_block_update", "rdpq_tex_upload_tlut", "rdpq_tex_reuse_sub",
           "rdpq_tex_reuse", "sprite_get_palette", "sprite_get_palette_used_colors",
           "tex_format_name", "acct_switch", "free", "__rsp_check_assert", "__rsp_crash",
           "rspq_chain_next", "rspq_chain_next.isra.0",   # buffer switch while recording a block
           "__assert_func", "__inspector_assertion", "debug_assert_func_f",
           "debugf", "debugfv", "assertf", "abort", "raise", "_exit",
           "disable_interrupts", "__rdpq_debug_log",
           # mat4_from_srt calls these only for a rotated axis: unrotated
           # objects (every benchmark pillar) make no calls
           "sinf", "cosf",
           # particle_draw groups the emitters by blend mode once, before its loops
           "particle_batches",
           # once per emitter slice, never per particle: a textured emitter's mode
           # and sheet bind, the flat mode back after one (Phase 3 S7b)
           "particle_slice_mode"}

# Warm code: cold functions that run once per draw or per material change, in
# the middle of the mesh phase (COLD_OK lets the phases call them). hot_text.ld
# links them in a block of their own after the hot block, each at a fixed
# I-cache colour (docs/HARDWARE.md "Warm code"). The anchor starts on the first
# line of the rare zone (__engine_hot_rare: libdragon's buffer-switch code,
# RARE below) and must share lines with no other code of the mesh phase.
WARM = ["set_mode_special", "shade_records_cold", "lighting_vertex_setup", "tmem_bind", "texture_bind",
        # Material effects (Phase 3 S11b): what an effect material's bind runs at every draw
        "bind_fx", "texture_slot_entry", "texture_fx_bind", "material_fx_time", "material_fx_generation",
        "fx_set_modes", "fx_set_combiner"]
WARM_ANCHOR = "lighting_vertex_setup"
RARE = {"rspq_next_buffer", "__rspq_deferred_poll", "rspq_flush_internal", "memset"}
WARM_SPAN_MAX = 0x3000              # hot end to warm end: a wrapped padding adds 16 KB

# Functions placed in the hot block that no phase reaches, each with the reason
# it is there anyway (check_orphans: anything else in the block without a phase
# is an error, so a renamed loop cannot pass unchecked)
ORPHAN_OK = {
    # Pinned with the per-draw rdpq helpers (hot_text.ld) for the texture
    # upload path: texload_*() and rdpq_tex_upload_tlut() call it for every
    # texture TMEM does not hold. That path is reached through texture_bind(),
    # which is outside the block, so the phases' scan never follows it there
    "__rdpq_write8_syncchangeuse": "the texture upload path's (through texture_bind, outside the block)",
    # The particle phase's. atmosphere.o's ENGINE_HOT functions are one input
    # section, linked whole for the fog code the mesh phase uses, so a game
    # without particles carries it unreached
    "atmosphere_get_fog_enabled": "the particle phase's, linked with atmosphere.o's other hot code",
}

# The model block (Phase 4 T5a; hot_text.ld "the model path's fixed part",
# tail.ld, src/model/model_hot.h): what a loop over Tiny3D objects runs for
# every object. Its two parts are one run of I-cache colours: libdragon's and
# libm's functions after the warm block, in every build, then Tiny3D's
# per-object functions and the code marked MODEL_HOT in the tail, in builds
# that link the module. check_model() takes every function in the two parts,
# adds the pinned functions they call (the mode and write paths, the engine's
# matrix builder), and fails when two of them share a cache line or when the
# marked part calls anything else that is not listed here as rare.
MODEL_COLD_OK = {
    # the module's cold side: the first call of a scene, refusals (logged
    # once), a model object drawn in a pass of its own (the slow way, logged)
    "start", "model_refuse", "model_pass_begin_ex", "model_pass_end", "tmem_invalidate",
    # libdragon's block call, when the block holds RDP commands of its own
    # (Tiny3D's blocks do not) or the queue is in a state it asserts on
    "__rdpq_block_run", "rspq_block_run_rsp",
    # huge arguments only: sinf and cosf reduce an angle under 2^7 pi/2 themselves
    "__kernel_rem_pio2f", "fabsf",
    # the benchmark's immediate-mode pillars (Bench = T3D, one variant)
    "pillar_emit",
    # a batch's material that scrolls, or is unshaded in a fogged pass: once
    # per material change of a batch (model_draw_batch), not per copy
    "batch_material_extra",
}
MODEL_MARKS = ("__engine_model_fixed_start", "__engine_model_fixed_end",
               "__engine_model_hot_start", "__engine_model_hot_end")
# The choosing loops (MODEL_HOT_SELECT: culling, levels of detail), in the tail
# before the marked part and on the fixed part's colours: a phase of their own
# ("model_select"), which may share lines with the rest of the block because
# it never runs in turn with it. Marks of a later tail.ld: absent in older ELFs
MODEL_SELECT_MARKS = ("__engine_model_select_start", "__engine_model_select_end")
# The whole block and the pinned code it reaches fit in the 16 KB cache with
# this much to spare, or the check fails before a collision does: room for the
# next function, so a stage finds out at its own build
MODEL_SPARE_MIN = 256

# Calls made through function pointers, which the disassembly scan cannot
# follow: caller -> the targets this engine's data actually reaches (the
# RGBA16 texture path loads with LOAD_BLOCK). Only matters for code in the block.
INDIRECT = {"tex_loader_load": ["texload_block"]}


def tool(name):
    path = os.path.join(os.environ.get("N64_INST", ""), "bin", name)
    if os.path.exists(path):
        return path
    return shutil.which(name) or ""


def read_symbols(elf):
    nm = tool("mips64-elf-nm")
    if not nm:
        raise RuntimeError("mips64-elf-nm not found (set N64_INST or run inside the libdragon container)")
    out = subprocess.run([nm, "-n", "-S", elf], check=True, capture_output=True, text=True).stdout
    funcs, marks = {}, {}
    DUPLICATES.clear()
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 4 and parts[2] in ("T", "t"):
            entry = (int(parts[0], 16), int(parts[1], 16))
            if parts[3] in funcs and entry[1]:
                DUPLICATES.setdefault(parts[3], [funcs[parts[3]]]).append(entry)
            funcs.setdefault(parts[3], entry)
        elif len(parts) == 3 and parts[2] in ("__engine_hot_start", "__engine_hot_end", "__engine_hot_rare",
                                              "__engine_warm_start", "__engine_warm_end") + MODEL_MARKS + \
                MODEL_SELECT_MARKS:
            marks[parts[2]] = int(parts[0], 16)
    return funcs, marks


# Names two functions share (statics of different files), filled by
# read_symbols(): the checks go by name, and of two such functions they see
# the first. check_model() refuses one inside the model block
DUPLICATES = {}

CALL_RE = re.compile(r"\bj(?:al)?\s+[0-9a-f]+ <([^>+]+)>")


def direct_callees(elf, start, size):
    objdump = tool("mips64-elf-objdump")
    out = subprocess.run([objdump, "-d", "--no-show-raw-insn",
                          f"--start-address={start:#x}", f"--stop-address={start + size:#x}", elf],
                         check=True, capture_output=True, text=True).stdout
    return {m.group(1) for m in CALL_RE.finditer(out)}


N_LINES = ICACHE_BYTES // LINE_BYTES


def lines_of(addr, size):
    """I-cache index -> memory line number, for the lines a function occupies."""
    first = addr // LINE_BYTES
    last = (addr + size - 1) // LINE_BYTES
    return {line % N_LINES: line for line in range(first, last + 1)}


def collide(a, b):
    """Number of cache indexes where the two functions need different lines
    (adjacent functions sharing one line is not a collision)."""
    return sum(1 for idx, line in b.items() if idx in a and a[idx] != line)


def phase_members(elf, funcs, marks):
    """Each render phase's functions: its roots, the triangle and group paths,
    and every callee reached through them inside the hot block. Returns
    {phase: (members, callees outside the block, errors)}."""
    hot_lo, hot_hi = marks["__engine_hot_start"], marks["__engine_hot_end"]

    def inside(name):
        a, s = funcs[name]
        return hot_lo <= a and a + s <= hot_hi

    result = {}
    for phase, roots in PHASES.items():
        errors = []
        present = []
        for r in roots:
            name = r.rstrip("?")
            if name in funcs:
                present.append(name)
            elif not r.endswith("?"):
                if VARIANT_OF.get(phase, phase) in GAME["PHASES_USED"]:
                    errors.append(f"{phase}: root {name} not found")
                elif name not in ENGINE_ABSENT:
                    ENGINE_ABSENT.append(name)
        # None of the phase's drawing functions linked: this game never draws it
        if not any(d in funcs for d in ENGINE_DRAW[VARIANT_OF.get(phase, phase)]):
            present = []
        # A variant of a phase without any of its own roots in this ELF is the
        # engine's phase again: nothing to check twice
        if phase in VARIANT_OF and not any(g in funcs for g in VARIANTS[phase][1]):
            present = []
        if not present:
            result[phase] = (set(), set(), errors)
            continue

        members = set(present) | set(TRI_PATH) | set(GROUP_PATH) | set(SWITCH_PATH)
        outside = set()
        queue, visited = sorted(members), set()
        while queue:                                   # callees, transitively
            f = queue.pop()
            if f in visited or f not in funcs or not inside(f):
                continue
            visited.add(f)
            a, s = funcs[f]
            for c in sorted(direct_callees(elf, a, s)) + INDIRECT.get(f, []):
                if c not in funcs:
                    continue
                if inside(c):
                    if c not in members:
                        members.add(c)
                        queue.append(c)
                elif c not in COLD_OK:
                    outside.add(c)
        for m in sorted(members):
            if m not in funcs:
                errors.append(f"{phase}: {m} not found")
            elif not inside(m):
                errors.append(f"{phase}: {m} at {funcs[m][0]:#x} is outside the hot block")
        result[phase] = (members, outside, errors)
    return result


def check_orphans(funcs, hot_lo, hot_hi, phases, errors):
    """Every function in the hot block is a member of some phase. One that is
    not sits at a pinned place that nothing checks: a loop renamed (its
    object file's section still puts it in the block, but no root names it any
    more) or a new loop that was never given a root."""
    members = set()
    for m, _outside, _errs in phases.values():
        members |= m
    for name, (a, s) in sorted(funcs.items(), key=lambda kv: kv[1][0]):
        if hot_lo <= a < hot_hi and name not in members and name not in ORPHAN_OK:
            errors.append(f"{name} at {a:#x} ({s} bytes) is in the hot block but reached from no phase's roots: "
                          "renamed, or a new loop that needs an entry in ENGINE_LOOPS (tools/hot_text.py) or in "
                          "the game's hot_game.py (ROOTS)")


def check_warm(funcs, marks, phases, errors, notes, verbose):
    """The warm block: its functions are in it, the anchor is on the rare zone
    alone, no padding wrapped. Returns the summary text (lines each warm
    function shares with the mesh phase's other code), or None without a block."""
    if not all(m in marks for m in ("__engine_hot_rare", "__engine_warm_start", "__engine_warm_end")):
        notes.append("no warm block in this ELF (hot_text.ld older than WC8)")
        return None
    rare, lo, hi = marks["__engine_hot_rare"], marks["__engine_warm_start"], marks["__engine_warm_end"]
    span = hi - marks["__engine_hot_end"]
    if span > WARM_SPAN_MAX:
        errors.append(f"warm: the block ends {span} bytes after the hot block (limit {WARM_SPAN_MAX}): a function "
                      "outgrew its slot, so the padding after it wrapped by 16 KB; raise the offsets in hot_text.ld")
    members = {m: funcs[m] for m in phases.get("mesh", (set(), set(), []))[0] if m in funcs}
    parts, absent = [], []
    for w in WARM:
        name = next((f for f in sorted(funcs) if f == w or f.startswith(w + ".")), None)
        if name is None:
            absent.append(w)
            continue
        a, s = funcs[name]
        if not (lo <= a and a + s <= hi):
            errors.append(f"warm: {name} at {a:#x} is outside the warm block (hot_text.ld selects it by object "
                          "file and function name: renamed, moved or inlined?)")
            continue
        mine = lines_of(a, s)
        shared = {m: collide(mine, lines_of(*r)) for m, r in members.items() if m not in RARE}
        shared = {m: n for m, n in shared.items() if n}
        total = sum(shared.values())
        if w == WARM_ANCHOR:
            if (a - rare) % (N_LINES * LINE_BYTES):
                errors.append(f"warm: {name} does not start on the rare zone's first line "
                              f"({a:#x}, zone colour {rare % (N_LINES * LINE_BYTES):#06x})")
            if total:
                errors.append(f"warm: {name} shares {total} lines with the mesh phase outside the rare zone: "
                              + ", ".join(f"{m} ({n})" for m, n in sorted(shared.items())))
        parts.append(f"{w} {total}")
        if verbose:
            print(f"  warm         {a:#010x} {s:6d}  {name}: " +
                  (", ".join(f"{m} ({n})" for m, n in sorted(shared.items())) or "rare zone or free lines only"))
    if absent:
        notes.append("warm functions not in this ELF (not linked by this game): " + ", ".join(absent))
    return f"warm {(hi - lo) / 1024:.1f} KB, lines shared with mesh code: " + ", ".join(parts)


def check_model(elf, funcs, marks, errors, notes, verbose):
    """The model block: its two parts follow each other in cache colour, no two
    functions of it and of the pinned code it calls share a line, and its
    marked part calls nothing unpinned that is not listed as rare. Returns the
    summary text, or None when the ELF has no block."""
    if not all(m in marks for m in MODEL_MARKS):
        notes.append("no model block in this ELF (hot_text.ld older than T5a)")
        return None
    flo, fhi, hlo, hhi = (marks[m] for m in MODEL_MARKS)
    pin_lo, pin_hi = marks["__engine_hot_start"], marks.get("__engine_warm_end", marks["__engine_hot_end"])
    cache = N_LINES * LINE_BYTES

    def within(name, lo, hi):
        a, s = funcs[name]
        return lo <= a and a + s <= hi

    for name, places in sorted(DUPLICATES.items()):
        inside = [a for a, s in places if flo <= a < fhi or hlo <= a < hhi]
        if inside:
            errors.append(f"model: {len(places)} functions are named {name} (statics of different files), one of "
                          f"them in the model block at {inside[0]:#x}: this check goes by name and would see only "
                          "the first; give the one in the block a name of its own")
    fixed = {n for n in funcs if funcs[n][1] and within(n, flo, fhi)}
    marked = {n for n in funcs if funcs[n][1] and within(n, hlo, hhi)}
    select_text = check_model_select(elf, funcs, marks, fixed, marked, errors, notes, verbose)
    if not fixed:
        errors.append("model: the fixed part is empty (hot_text.ld selects libdragon's and libm's functions by "
                      "section and member name: a libdragon upgrade renamed them?)")
        return None
    if marked and (hlo - fhi) % cache:
        errors.append(f"model: the marked part starts at colour {hlo % cache:#06x}, the fixed part ends at "
                      f"{fhi % cache:#06x}: tail.ld's padding did not bring it there")
    if not marked and hhi != hlo:
        errors.append("model: the tail's part has no function but is not empty")

    # The pinned code the block calls, followed through the pinned blocks; and
    # what it calls outside them
    members, outside = set(fixed) | set(marked), {}
    queue, visited = sorted(members), set()
    while queue:
        f = queue.pop()
        if f in visited:
            continue
        visited.add(f)
        a, s = funcs[f]
        for c in sorted(direct_callees(elf, a, s)):
            if c not in funcs or c == f:
                continue
            if c in members:
                continue
            if within(c, pin_lo, pin_hi) and not within(c, flo, fhi):
                members.add(c)
                queue.append(c)
            elif c not in COLD_OK and c not in MODEL_COLD_OK:
                outside.setdefault(c, []).append(f)
    for c, callers in sorted(outside.items()):
        text = f"model: {c} is called from the block ({', '.join(sorted(callers)[:3])}) and is neither in it nor " \
               "listed as rare (MODEL_COLD_OK, tools/hot_text.py): mark it MODEL_HOT, or keep the call off the " \
               "per-object path"
        # Only code of the tail's part is the engine's or a game's to fix; the
        # fixed part alone (a build without the module) is listed
        if any(caller in marked for caller in callers):
            errors.append(text)
        else:
            notes.append(text)

    ranges = [(m, funcs[m]) for m in sorted(members)]
    collisions = []
    for i in range(len(ranges)):
        li = lines_of(*ranges[i][1])
        for j in range(i + 1, len(ranges)):
            # two functions of the rare zone are the CPU path's to keep apart
            if ranges[i][0] in RARE and ranges[j][0] in RARE:
                continue
            shared = collide(li, lines_of(*ranges[j][1]))
            if not shared:
                continue
            # Two functions pinned by the CPU path's blocks, both called from
            # the model block: where they lie is the hot and warm blocks'
            # layout (the warm block's slots share lines with the hot block
            # by design), not this block's to change. Listed, not failed
            if not ({ranges[i][0], ranges[j][0]} & (fixed | marked)):
                notes.append(f"model: {ranges[i][0]} and {ranges[j][0]}, both pinned by the CPU path's blocks and "
                             f"both called from the model block, share {shared} line(s)")
                continue
            collisions.append(f"{ranges[i][0]} x {ranges[j][0]} ({shared} lines)")
    for c in collisions:
        errors.append(f"model: I-cache collision {c}")

    # Room behind the block: from its end to the first pinned function it
    # calls, going up in colour
    end = (hhi if marked else fhi) % cache
    spare = min(((funcs[m][0] - end) % cache for m in members if m not in fixed and m not in marked), default=cache)
    if spare < MODEL_SPARE_MIN and not collisions:
        errors.append(f"model: {spare} bytes between the block's end and the pinned code it calls (limit "
                      f"{MODEL_SPARE_MIN}): the block is full, take code out of the marked part")
    if verbose:
        for m, (a, s) in ranges:
            kind = "fixed" if m in fixed else "marked" if m in marked else "pinned"
            print(f"  model        {a:#010x} {s:6d}  {m} ({kind}, colour {a % cache:#06x})")
    size = (fhi - flo) + (hhi - hlo)
    return (f"model {size / 1024:.1f} KB ({(fhi - flo) / 1024:.1f} fixed" +
            (f" + {(hhi - hlo) / 1024:.1f} marked, {spare} bytes spare" if marked else ", no marked code linked") +
            f") {'OK' if not collisions else 'COLLIDES'}" + select_text)


def check_model_select(elf, funcs, marks, fixed, marked, errors, notes, verbose):
    """The choosing loops of the model path (MODEL_HOT_SELECT): a phase of their
    own on the fixed part's colours. They fit in the fixed part's size, share
    no line with each other or with the pinned code they call, and call
    nothing of the block's other parts (a loop that draws or builds matrices is
    not a choosing loop) and nothing unpinned that is not listed as rare.
    Returns text for the summary ("" without the group)."""
    if not all(m in marks for m in MODEL_SELECT_MARKS):
        return ""
    slo, shi = (marks[m] for m in MODEL_SELECT_MARKS)
    flo, fhi = marks["__engine_model_fixed_start"], marks["__engine_model_fixed_end"]
    pin_lo, pin_hi = marks["__engine_hot_start"], marks.get("__engine_warm_end", marks["__engine_hot_end"])
    cache = N_LINES * LINE_BYTES
    chosen = {n for n in funcs if funcs[n][1] and slo <= funcs[n][0] and funcs[n][0] + funcs[n][1] <= shi}
    if not chosen:
        if shi != slo:
            errors.append("model_select: the group has no function but is not empty")
        return ""
    for name, places in sorted(DUPLICATES.items()):
        if any(slo <= a < shi for a, _s in places):
            errors.append(f"model_select: {len(places)} functions are named {name}, one of them a choosing loop: "
                          "give it a name of its own")
    if (slo - flo) % cache:
        errors.append(f"model_select: the group starts at colour {slo % cache:#06x}, the fixed part at "
                      f"{flo % cache:#06x}: tail.ld's padding did not bring it there")
    if shi - slo > fhi - flo:
        errors.append(f"model_select: {shi - slo} bytes of choosing loops, the fixed part they lie on is "
                      f"{fhi - flo}: past it they would share lines with the marked part; move a loop's cold "
                      "parts out of it")
    members, queue, visited = set(chosen), sorted(chosen), set()
    while queue:
        f = queue.pop()
        if f in visited:
            continue
        visited.add(f)
        a, s = funcs[f]
        for c in sorted(direct_callees(elf, a, s)):
            if c not in funcs or c == f or c in members:
                continue
            if c in fixed or c in marked:
                errors.append(f"model_select: {f} calls {c}, which is in the block's drawing part: a choosing "
                              "loop draws nothing and builds no matrix (mark it MODEL_HOT_LOOP instead, or keep "
                              "the call out of it)")
            elif pin_lo <= funcs[c][0] and funcs[c][0] + funcs[c][1] <= pin_hi:
                members.add(c)
                queue.append(c)
            elif c not in COLD_OK and c not in MODEL_COLD_OK:
                errors.append(f"model_select: {c} is called from {f} and is neither pinned nor listed as rare "
                              "(MODEL_COLD_OK, tools/hot_text.py)")
    ranges = [(m, funcs[m]) for m in sorted(members)]
    for i in range(len(ranges)):
        li = lines_of(*ranges[i][1])
        for j in range(i + 1, len(ranges)):
            if not ({ranges[i][0], ranges[j][0]} & chosen):
                continue
            shared = collide(li, lines_of(*ranges[j][1]))
            if shared:
                errors.append(f"model_select: I-cache collision {ranges[i][0]} x {ranges[j][0]} ({shared} lines)")
    if verbose:
        for m, (a, s) in ranges:
            print(f"  model_select {a:#010x} {s:6d}  {m} (colour {a % cache:#06x})")
    return f"; choosing loops {(shi - slo) / 1024:.1f} KB on the fixed part's colours"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("elf")
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args()

    try:
        funcs, marks = read_symbols(args.elf)
    except (OSError, RuntimeError, subprocess.CalledProcessError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
    if "__engine_hot_start" not in marks or "__engine_hot_end" not in marks:
        print("hot text: FAIL, no __engine_hot_start/__engine_hot_end (engine.ld not used?)")
        return 1
    hot_lo, hot_hi = marks["__engine_hot_start"], marks["__engine_hot_end"]

    errors, notes, summary = [], [], []
    absent = sorted(g for g in GAME_ROOTS if g not in funcs)
    if absent:
        notes.append("game roots not in this ELF (tools/hot_game.py): " + ", ".join(absent))
    absent = sorted(g for g in ENGINE_OPTIONAL if g not in funcs)
    if absent:
        notes.append("engine loops not in this ELF (not called by this game): " + ", ".join(absent))
    phases = phase_members(args.elf, funcs, marks)
    if ENGINE_ABSENT:
        notes.append("engine drawing functions not in this ELF (not called by this game; its hot_game.py does not "
                     "list their phase in PHASES_USED): " + ", ".join(sorted(ENGINE_ABSENT)))
    for phase, (members, outside, phase_errors) in phases.items():
        errors.extend(phase_errors)
        if not members:
            continue

        # Pairwise I-cache line collisions within the phase
        ranges = [(m, funcs[m]) for m in sorted(members) if m in funcs]
        collisions = []
        for i in range(len(ranges)):
            li = lines_of(*ranges[i][1])
            for j in range(i + 1, len(ranges)):
                shared = collide(li, lines_of(*ranges[j][1]))
                if shared:
                    collisions.append(f"{ranges[i][0]} x {ranges[j][0]} ({shared} lines)")
        for c in collisions:
            errors.append(f"{phase}: I-cache collision {c}")
        if outside:
            notes.append(f"{phase}: callees outside the block: {', '.join(sorted(outside))}")
        size = sum(s for _, (_, s) in ranges)
        summary.append(f"{phase} {size / 1024:.1f} KB {'OK' if not collisions else 'COLLIDES'}")
        if args.verbose:
            for m, (a, s) in ranges:
                print(f"  {phase:12s} {a:#010x} {s:6d}  {m}")

    check_orphans(funcs, hot_lo, hot_hi, phases, errors)

    warm = check_warm(funcs, marks, phases, errors, notes, args.verbose)
    if warm:
        summary.append(warm)
    model = check_model(args.elf, funcs, marks, errors, notes, args.verbose)
    if model:
        summary.append(model)

    block = hot_hi - hot_lo
    print(f"hot text {block / 1024:.1f} KB at {hot_lo:#x} | " + " | ".join(summary))
    for n in notes:
        print(f"  note: {n}")
    for e in errors:
        print(f"  FAIL: {e}")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Check the D-cache placement of the render path's static data (ROADMAP_v2 D34).

The VR4300 data cache is 8 KB, direct-mapped, with 16-byte lines: two
addresses that are equal modulo 8 KB ("the same colour") share a line and
evict each other. The stack sits at the top of RDRAM, so its colours are
fixed; static data follows the code, so its colours move whenever code
changes size. When a variable the triangle loop touches lands on a colour the
loop's own stack frames use, every triangle refetches both (D34: libdragon's
rspq_cur_pointer on mesh_draw's frame cost mesh_tris 14 %).

For each render phase of tools/hot_text.py (the functions a drawing loop runs
through), this tool:
  * decodes every static-data access of the phase's functions ($gp-relative,
    and lui + offset pairs) and maps it to a data symbol;
  * computes the phase's stack range from the frame sizes along its call chain
    (the scene callbacks are reached through function pointers, so their
    chains are declared in CHAINS below);
  * checks the pinned groups of src/engine/hot_data.ld: each sits at its
    colour and holds its symbols, no pinned symbol shares a line with the stack
    range of a phase that uses it, and no two pinned symbols a phase uses share
    a set on different lines;
  * notes any other static data a phase touches that shares the stack's lines.

Usage:
    python3 tools/hot_data.py build/debug/engine-debug.elf [--verbose]

--verbose lists every data symbol each phase touches, with its colours.
Exits 1 on a violation. Needs mips64-elf-nm / mips64-elf-objdump.
"""
import argparse
import bisect
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hot_text  # noqa: E402  (phases, symbol reading)

DCACHE_BYTES = 8 * 1024
DLINE = 16
N_SETS = DCACHE_BYTES // DLINE

# Stack model. The stack grows down from the top of RDRAM (0x80800000 with the
# Expansion Pak, 0x80400000 without: the same colours). ENTRY_BYTES is what
# libdragon's entry code uses above main's frame, calibrated on the A3D from a
# BENCH_LAYOUT row: bench_draw's frame at 0x807ffc80 with main 144 +
# engine_run 264 + scene_manager_draw 88 + bench_draw 280 bytes of frames.
STACK_TOP = 0x80800000
ENTRY_BYTES = 120
UPPER = ["main", "engine_run", "scene_manager_draw"]
# Frames between scene_manager_draw and each phase root, one list per scene
# (scene callbacks and object callbacks are function pointers)
# The engine's chain is here; the game's scenes' are in tools/hot_game.py
# (a chain whose functions are not in the ELF is skipped with a note). A phase
# with no chain at all is modelled from scene_manager_draw's frame directly.
ENGINE_CHAINS = {
    "mesh":     [["scene_draw_objects"]],
}
# The engine's cold wrappers around its pinned loops (Wave 5 WC8): a scene
# callback calls the wrapper, the wrapper the loop, so the wrapper's frame
# lies between the chain and the root
ENGINE_ENTRY = {
    "instance_shadow_casters": "instance_draw_shadows",
    "scene_shadow_casters":    "scene_draw_shadows",
}
CHAINS = {}
for _phase in hot_text.PHASES:
    _chains = [list(c) for c in hot_text.GAME["CHAINS"].get(_phase, [])] + ENGINE_CHAINS.get(_phase, [])
    if _chains:
        CHAINS[_phase] = _chains

# Static data the phases reach through pointers, which the disassembly scan
# cannot attribute (D35): every renderer gets the frame's camera and lighting
# from scene_view_camera() / scene_view_light(). The particle renderer is left
# out: it copies the matrix to its stack once per call, because the copies
# share colours with the particle pool.
REACHED = {
    "mesh":   ["view_camera", "view_light"],
    "floor":  ["view_camera", "view_light"],
    "shadow": ["view_camera", "view_light"],
}
for _name, _base in hot_text.VARIANT_OF.items():      # a game's variant of a phase reaches what the phase does
    if _base in REACHED:
        REACHED[_name] = REACHED[_base]

# Static data the scan must find in a phase's code, the data the phase's loop
# reads per element: were the scan to lose one (S7b review: a spilled %hi hid
# the particle pool, so its stack check silently stopped), the check would pass
# without looking. A miss fails; teach data_refs() what the compiler did, or
# list the symbol in REACHED with the reason. Checked when the phase's root
# function is in the ELF.
MUST_SCAN = {
    "particle": [("particle_draw", "particle_pool")],
}

# Where the per-triangle part of the pinned constants starts (below, D37)
SDATA_COLOUR = 0x1E40

# Pinned groups of src/engine/hot_data.ld: (start symbol, end symbol, colour,
# the data symbols the group must hold)
GROUPS = [
    ("__engine_hot_bss_start", "__engine_hot_bss_common_end", 0x0000,
     ["rspq_cur_pointer", "rspq_cur_sentinel", "rspq_block", "rspq_ctx", "rdpq_tracking",
      "rdpq_config", "__rdpq_inited", "rdpq_block_state", "g_prof_on", "g_prof_calls",
      "g_prof_ticks", "g_stats_cur", "particle_initialized", "particle_pool_allocated",
      "scene_draw_list", "instance_n", "instance_matrix_n"]),
    ("__engine_hot_rodata_start", "__engine_hot_rodata_end", 0x0200,
     ["TRIFMT_ZBUF", "TRIFMT_ZBUF_TEX", "TRIFMT_ZBUF_SHADE", "TRIFMT_ZBUF_SHADE_TEX", "g_fog",
      "view_camera", "view_light"]),
    ("__engine_hot_bss_floor", "__engine_hot_bss_shadow", 0x0700, ["grid_valid", "grid_depth", "grid"]),
    ("__engine_hot_bss_shadow", "__engine_hot_bss_bench", 0x0F20, ["shadow_state", "shadow_scr"]),
    ("__engine_hot_bss_bench", "__engine_hot_bss_vcache", 0x0920, ["engine_instance_table"]),
    ("__engine_hot_bss_vcache", "__engine_hot_bss_particle", 0x1120, ["mesh_vcache", "mesh_vflag"]),
    ("__engine_hot_bss_particle", "__engine_hot_bss_end", 0x0300, ["particle_pool"]),
    # Unnamed constants of the files with per-object code (Wave 5 WC8: at 0x1E00)
    ("__engine_hot_sdata_pre", "__engine_hot_sdata_pre_end", 0x1E00, []),
    # Unnamed constants of the files with per-triangle and per-vertex code (D37),
    # then the floor's tile colours (Wave 5 WC8)
    ("__engine_hot_sdata_start", "__engine_hot_sdata_end", SDATA_COLOUR, ["floor_colors"]),
]
# The unnamed constants (D37): the compiler keeps each source file's float
# constants in that file's .sdata block and loads them $gp-relative; they have
# no symbols, so the scan below cannot name them. hot_data.ld pins the blocks
# of the files with pinned code: from SDATA_PRE (colour 0x1E00, Wave 5 WC8;
# 0x1C00 before) the files whose code runs once per object, from the group
# above (SDATA_COLOUR) to the top of the cache colours the per-triangle ones.
# Pinned code must read no unnamed small-data word outside the two, the second
# part must end at 0x2000, where the common group's colours begin, and both
# must lie above every phase's stack.
SDATA_PRE, SDATA_PRE_END = "__engine_hot_sdata_pre", "__engine_hot_sdata_pre_end"
SDATA_START, SDATA_END = "__engine_hot_sdata_start", "__engine_hot_sdata_end"
GP_REF_RE = re.compile(r"^\s*[0-9a-f]+:\s+\S+\s+[^,]+,(-?\d+)\(gp\)\s*$")
MARKS = {g[0] for g in GROUPS} | {g[1] for g in GROUPS} | {SDATA_PRE, SDATA_PRE_END}
# Phase functions whose static data is not scanned: libdragon's command-buffer
# switch runs once per ~20-30 triangles and touches a few words of queue state
# then (the queue pointers themselves are pinned in the common group). Its
# branchy code also defeats the linear scan: a lui on its assert path made its
# stores into the command buffer look like accesses to whatever static symbol
# sat at that address (S8: libdragon's font data, "on the stack" in every phase).
NO_DATA_SCAN = {"rspq_next_buffer", "__rspq_deferred_poll", "rspq_flush_internal", "memset"}

# Mesh geometry (S9.1, D26): mesh_finalize() places each block (since Phase 3
# S3b the draw header, face groups and materials, then the vertices and
# indices) at colours in [LO, HI), or from LO up to MAX for a block too big for
# that window (src/engine/hot.h). The phases that read mesh geometry, and how
# far their blocks may reach clear of everything else the phase reads: the
# mesh phase up to its vertex cache at 0x1120 (MAX), the projected shadows up
# to their scratch at 0x0F20 (HI).
GEOMETRY_PHASES = {"mesh": "MAX", "shadow": "HI"}
for _name, _base in hot_text.VARIANT_OF.items():
    if _base in GEOMETRY_PHASES:
        GEOMETRY_PHASES[_name] = GEOMETRY_PHASES[_base]


def geometry_window():
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "engine", "hot.h")
    text = open(path, encoding="utf-8").read()
    vals = {}
    for key in ("LO", "HI", "MAX"):
        m = re.search(r"#define\s+ENGINE_GEOMETRY_COLOUR_%s\s+(0x[0-9A-Fa-f]+|\d+)" % key, text)
        if not m:
            raise RuntimeError(f"ENGINE_GEOMETRY_COLOUR_{key} not found in {path}")
        vals[key] = int(m.group(1), 0)
    return vals


# Arrays of which only a prefix is hot: the shadow scratch is indexed by vertex,
# so a caster touches its first vertex_count entries (the demo's largest caster,
# the 6x6 sphere, has fewer than 64; 128 leaves room)
# The scenes' instance table (engine/instance_table.h, render/instance.h) holds
# up to 64 entries of 32 bytes; the engine's shadow pass over it reads the
# first INSTANCE_SHADOW_HOT (48), which end where the shadow scratch starts
# (the benchmark casts at most 16 shadows, Bench = Shadows).
HOT_PREFIX = {"shadow_scr": 128 * 12, "shadow_state": 128, "engine_instance_table": 48 * 32}

# Pinned per-object tables placed inside the mesh geometry window on purpose
# (Phase 3 S12a): read once per object, they evict clean geometry lines there
# instead of stack lines or the rdpq state the triangle loop writes.
IN_GEOMETRY_WINDOW = {"engine_instance_table"}

DATA_TYPES = set("bBdDrRsSgGvV")
INSN_RE = re.compile(r"^\s*([0-9a-f]+):\s+(\S+)\s*(.*)$")
MEM_RE = re.compile(r"^(-?\d+)\((\w+)\)$")
CLOBBERED_BY_CALL = {"at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3",
                     "t4", "t5", "t6", "t7", "t8", "t9", "ra"}
LOADS = {"lb", "lbu", "lh", "lhu", "lw", "lwu", "ld", "ll", "lwl", "lwr"}
# Stores and the bytes each writes, and the stack slots a called function may
# write (the outgoing argument area at the bottom of the caller's frame)
STORES = {"sb": 1, "sh": 2, "sw": 4, "swl": 4, "swr": 4, "sc": 4, "swc1": 4,
          "sd": 8, "sdl": 8, "sdr": 8, "scd": 8, "sdc1": 8}
ARG_AREA = 32


def colour(addr):
    return addr & (DCACHE_BYTES - 1) & ~(DLINE - 1)


def sets_of(lo, hi):
    """D-cache set indexes of the lines covering [lo, hi)."""
    return {(line % N_SETS) for line in range(lo // DLINE, (hi - 1) // DLINE + 1)} if hi > lo else set()


# Anchored data (hot_data.ld, D47): the libraries' .data and .bss and the
# heap's start at fixed colours, so a game's size does not move them. Each:
# (mark, colour). The text data must also stay off the colours of the frame
# loop's stack, where the HUD's text code runs: ANCHOR_CLEAR lists what is read
# per glyph or per character, STACK_COLOURS the stack's part of the cache.
ANCHORS = [("__engine_anchor_data", 0x0070), ("__engine_anchor_bss", 0x06A0), ("__bss_end", 0x1400)]
ANCHOR_RANGES = {"data": ("__engine_anchor_data", "__engine_anchor_data_end"),
                 "bss": ("__engine_anchor_bss", "__engine_anchor_bss_end")}
ANCHOR_CLEAR = [("__fontdb_monogram", "data"), ("__fontdb_at01", "data"), ("fonts", "bss"), ("builder", "bss")]
STACK_COLOURS = (0x1A00, 0x2000)        # main, engine_run and the text code's frames (a draw phase's reach is checked per phase)


def check_anchors(marks, by_name, errors, notes):
    """The anchors' colours, and the text data inside them and off the stack's colours."""
    missing = [m for m, _ in ANCHORS if m not in marks]
    if missing:
        errors.append("anchored data: " + ", ".join(missing) + " missing (hot_data.ld older than D47?)")
        return None
    for mark, want in ANCHORS:
        if colour(marks[mark]) != want:
            errors.append(f"{mark} at {marks[mark]:#x}: colour {colour(marks[mark]):#06x}, expected {want:#06x}")
    stack = {c // DLINE for c in range(STACK_COLOURS[0], STACK_COLOURS[1], DLINE)}
    for name, where in ANCHOR_CLEAR:
        s = by_name.get(name)
        if s is None:
            notes.append(f"{name} not in this ELF")
            continue
        lo, hi = (marks.get(m) for m in ANCHOR_RANGES[where])
        if lo is None or hi is None or not (lo <= s[0] and s[0] + s[1] <= hi):
            errors.append(f"{name} at {s[0]:#x} is outside the anchored {where} "
                          "(libdragon renamed it or moved it to another object?)")
        elif sets_of(s[0], s[0] + s[1]) & stack:
            errors.append(f"{name} at colours {colour(s[0]):#06x}..{colour(s[0] + s[1] - 1):#06x} shares lines with "
                          f"the frame loop's stack ({STACK_COLOURS[0]:#06x}..{STACK_COLOURS[1] - 1:#06x}): text "
                          "drawing would evict it per glyph (D47); choose other anchor colours in hot_data.ld")
    return "anchors " + ", ".join(f"{colour(marks[m]):#06x}" for m, _ in ANCHORS)


def read_data_symbols(elf):
    nm = hot_text.tool("mips64-elf-nm")
    out = subprocess.run([nm, "-n", "-S", elf], check=True, capture_output=True, text=True).stdout
    syms, marks = [], {}
    for line in out.splitlines():
        p = line.split()
        if len(p) == 4 and p[2] in DATA_TYPES:
            syms.append((int(p[0], 16), int(p[1], 16), p[3]))
        elif len(p) >= 3 and p[-1] in ("_gp", "__bss_end", "__engine_anchor_data", "__engine_anchor_data_end",
                                       "__engine_anchor_bss", "__engine_anchor_bss_end", *MARKS):
            marks[p[-1]] = int(p[0], 16)
    syms.sort()
    return syms, marks


def disasm(elf, start, size):
    objdump = hot_text.tool("mips64-elf-objdump")
    return subprocess.run([objdump, "-d", "--no-show-raw-insn",
                           f"--start-address={start:#x}", f"--stop-address={start + size:#x}", elf],
                          check=True, capture_output=True, text=True).stdout


def frame_size(text):
    """Bytes the function's prologue reserves (addiu sp,sp,-N), 0 for a leaf."""
    for n, line in enumerate(text.splitlines()):
        m = INSN_RE.match(line)
        if not m:
            continue
        if m.group(2) in ("addiu", "daddiu") and m.group(3).startswith("sp,sp,-"):
            return int(m.group(3).split(",")[2].lstrip("-"))
        if n > 40:
            break
    return 0


def data_refs(text, gp):
    """Absolute addresses the code reads, writes or takes the address of."""
    val, refs = {}, set()
    slots = {}      # stack slot -> the address a register held when it was spilled there, so a
                    # reload carries it on (S7b review: particle_draw() spills the particle pool's
                    # %hi before its slices and reloads it at each slice's loop, which hid the pool)
    forget = 0      # after an unconditional jump's delay slot the next instruction is reached from
                    # elsewhere: what the registers held on the way to the jump says nothing about it
                    # (S5: a lui before a `b` made a later load look like an access to the vertex cache)
    for line in text.splitlines():
        m = INSN_RE.match(line)
        if not m:
            continue
        if forget:
            forget -= 1
            if not forget:
                val.clear()
                slots.clear()
        op, args = m.group(2), [a.strip() for a in m.group(3).split(",")] if m.group(3) else []
        if op in ("b", "j", "jr"):
            forget = 2      # the delay slot still runs with the old values
            continue
        if op in ("jal", "jalr", "bal"):
            for r in CLOBBERED_BY_CALL:
                val.pop(r, None)
            for off in [o for o in slots if o < ARG_AREA]:
                del slots[off]
            continue
        if op == "lui" and len(args) == 2:
            val[args[0]] = (int(args[1], 16) << 16) & 0xFFFFFFFF
            continue
        if args and args[0] == "sp":
            slots.clear()            # sp itself moved: the offsets mean other slots
        if op in ("addiu", "daddiu") and len(args) == 3:
            base = gp if args[1] == "gp" else val.get(args[1])
            if base is not None:
                addr = (base + int(args[2])) & 0xFFFFFFFF
                refs.add(addr)
                val[args[0]] = addr
            else:
                val.pop(args[0], None)
            continue
        if op == "move" and len(args) == 2:
            if args[1] in val:
                val[args[0]] = val[args[1]]
            else:
                val.pop(args[0], None)
            continue
        if len(args) == 2:
            mm = MEM_RE.match(args[1])
            if mm:
                base = gp if mm.group(2) == "gp" else val.get(mm.group(2))
                if base is not None:
                    refs.add((base + int(mm.group(1))) & 0xFFFFFFFF)
                off = int(mm.group(1))
                if mm.group(2) == "sp" and op in STORES:
                    width = STORES[op]
                    for o in [o for o, (_, w) in slots.items() if off < o + w and o < off + width]:
                        del slots[o]            # a store over the slot's bytes ends it
                    if op in ("sw", "sd") and args[0] in val:
                        slots[off] = (val[args[0]], width)
                if op in LOADS:
                    if mm.group(2) == "sp" and op in ("lw", "ld") and off in slots:
                        val[args[0]] = slots[off][0]
                    else:
                        val.pop(args[0], None)
                continue
        if args and not args[0].startswith("$f"):
            val.pop(args[0], None)   # any other write to a GPR
    return refs


def symbol_at(syms, starts, addr):
    i = bisect.bisect_right(starts, addr) - 1
    if i >= 0:
        a, s, name = syms[i]
        if a <= addr < a + max(s, 1):
            return syms[i]
    return None


# The per-object constants (camera.o's, colour 0x1E00) are read once per
# object. Lines of the stack range they share are the top of the range: the
# scene callback's frame, which the frame touches once (its saved registers),
# so up to this many lines cost at most a line reload per object and are a
# note. More means the frames above the scene's draw call (main, engine_run,
# scene_manager_draw) grew or shrank a lot: an error that says what to do.
PER_OBJECT_STACK_LINES_OK = 2


def per_object_check(phase, const_lo, const_hi, stack_sets, stack_hi):
    """(None | "note" | "error", message) for the per-object constants"""
    shared = sorted(sets_of(const_lo, const_hi) & stack_sets)
    if not shared:
        return None, ""
    where = ", ".join(f"{s * DLINE:#06x}" for s in shared)
    if len(shared) <= PER_OBJECT_STACK_LINES_OK:
        return "note", (f"{phase}: the per-object constants share {len(shared)} D-cache line(s) with the top of the "
                         f"stack ({where}): the scene callback's frame, touched once a frame, while the constants "
                         f"are read once per object: at most one line reload per object, nothing to do")
    return "error", (f"{phase}: the per-object constants share {len(shared)} D-cache lines with the stack ({where}; "
                      f"stack to {colour(stack_hi - 1):#06x}): the frames above the scene's draw call (main, "
                      f"engine_run, scene_manager_draw) changed size. Move camera.o's constants: the sdata part "
                      f"of src/engine/hot_data.ld, after the per-triangle ones if they fit (docs/HARDWARE.md, "
                      f"\"Unnamed constants\")")


def selftest_spill():
    """data_refs() follows an address spilled to the stack and reloaded (the
    particle pool's %hi in particle_draw()), and drops it when a store covers
    the slot, sp moves or an unconditional jump intervenes"""
    def code(*ins):
        return "\n".join(f"80000{i * 4:03x}:\t{op}\t{a}" for i, (op, a) in enumerate(ins))
    pool = 0x800D0300
    head = [("lui", "v0,0x800d"), ("sw", "v0,272(sp)"), ("sw", "v1,268(sp)"),      # a neighbour's store
            ("jal", "80001000"), ("li", "v0,1")]
    tail = [("lw", "v0,272(sp)"), ("addiu", "v0,v0,768"), ("lbu", "a0,40(v0)")]
    cases = [(head + tail, True),
             (head + [("sw", "a1,272(sp)")] + tail, False),             # the slot overwritten
             (head + [("sb", "a1,275(sp)")] + tail, False),             # one byte of it
             (head + [("addiu", "sp,sp,-16")] + tail, False),           # another frame
             (head + [("b", "80000100"), ("nop", "")] + tail, False)]   # reached from elsewhere
    ok = True
    for n, (ins, want) in enumerate(cases):
        got = pool in data_refs(code(*ins), 0x80008000)
        if got != want:
            print(f"selftest FAIL: spill case {n}: found the pool {got}, wanted {want}")
            ok = False
    return ok


def selftest():
    """The per-object rule on made-up ranges: constants from colour 0x1E00, the
    stack's top line moving up over them; the spill tracking of data_refs()"""
    base = 0x80001E00
    cases = [(0x1E00, None), (0x1E10, "note"), (0x1E20, "note"), (0x1E30, "error")]
    ok = True
    for top, want in cases:
        stack = sets_of(0x80001800, 0x80000000 + top)
        kind, msg = per_object_check("mesh", base, base + 0x34, stack, 0x80000000 + top)
        if kind != want or (kind == "error" and "Move camera.o" not in msg) or \
                (kind == "note" and "nothing to do" not in msg):
            print(f"selftest FAIL: stack to {top:#06x}: {kind!r}, wanted {want!r}: {msg}")
            ok = False
    ok &= selftest_spill()
    print("hot_data selftest " + ("OK" if ok else "FAILED"))
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("elf", nargs="?")
    ap.add_argument("--verbose", action="store_true")
    ap.add_argument("--report", action="store_true", help="report only, never fail")
    ap.add_argument("--selftest", action="store_true", help="check the per-object constants rule and exit")
    args = ap.parse_args()
    if args.selftest:
        return selftest()
    if not args.elf:
        ap.error("an ELF is needed")

    try:
        funcs, tmarks = hot_text.read_symbols(args.elf)
        syms, marks = read_data_symbols(args.elf)
    except (OSError, RuntimeError, subprocess.CalledProcessError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
    if "_gp" not in marks:
        print("hot data: FAIL, no _gp symbol")
        return 1
    gp = marks["_gp"]
    starts = [s[0] for s in syms]
    by_name = {s[2]: s for s in syms}
    # Two statics of different files may share a name (a game's `grid` beside
    # the floor's): the linker places each by its object file, so for a pinned
    # name the symbol that lies in its group is the engine's
    same_name = {}
    for sym in syms:
        same_name.setdefault(sym[2], []).append(sym)
    phases = hot_text.phase_members(args.elf, funcs, tmarks)

    texts = {}

    def text_of(f):
        if f not in texts:
            a, s = funcs[f]
            texts[f] = disasm(args.elf, a, s)
        return texts[f]

    errors, notes, summary = [], [], []
    try:
        geo = geometry_window()
    except (OSError, RuntimeError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 2

    # Pinned groups: colour and contents
    pinned_where = {}
    for start, end, want, names in GROUPS:
        if start not in marks or end not in marks:
            errors.append(f"group {start} missing (hot_data.ld not linked?)")
            continue
        lo, hi = marks[start], marks[end]
        if colour(lo) != want:
            errors.append(f"{start} at {lo:#x}: colour {colour(lo):#06x}, expected {want:#06x}")
        for name in names:
            inside = [c for c in same_name.get(name, []) if lo <= c[0] and c[0] + c[1] <= hi]
            if len(same_name.get(name, [])) > 1 and len(inside) == 1:
                by_name[name] = inside[0]
                others = ", ".join(f"{c[0]:#x}" for c in same_name[name] if c is not inside[0])
                notes.append(f"{len(same_name[name])} symbols are named {name}: the one in {start} is checked "
                             f"(the other at {others} is another file's static)")
            s = by_name.get(name)
            if s is None:
                notes.append(f"{name} not in this ELF")
                continue
            if not (lo <= s[0] and s[0] + s[1] <= hi):
                errors.append(f"{name} at {s[0]:#x} is outside its group {start} ({lo:#x}..{hi:#x})")
            pinned_where[name] = s

    anchors = check_anchors(marks, by_name, errors, notes)

    # The pinned constants: the per-triangle part must fit below colour 0x2000
    sdata_lo, sdata_hi = marks.get(SDATA_PRE), marks.get(SDATA_END)
    if SDATA_START in marks and sdata_hi is not None:
        size = sdata_hi - marks[SDATA_START]
        room = DCACHE_BYTES - SDATA_COLOUR
        if size > room:
            errors.append(f"the pinned constants ({SDATA_START}) are {size} bytes: {size - room} past "
                          f"colour 0x2000, onto the common group (move a file's .sdata out, hot_data.ld)")
        pre = ""
        if sdata_lo is not None and SDATA_PRE_END in marks:
            pre = f"{marks[SDATA_PRE_END] - sdata_lo}/{marks[SDATA_START] - sdata_lo} + "
        summary.append(f"constants {pre}{size}/{room} B")

    upper = sum(frame_size(text_of(f)) for f in UPPER if f in funcs)
    caller_sp = STACK_TOP - ENTRY_BYTES - upper

    for phase, (members, _outside, _errs) in phases.items():
        if not members:
            continue

        # Deepest stack use below the phase roots, through the phase's callees
        memo = {}

        def depth(f, seen=()):
            if f in memo:
                return memo[f]
            if f not in funcs or f in seen:
                return 0
            own = frame_size(text_of(f))
            a, s = funcs[f]
            callees = [c for c in hot_text.direct_callees(args.elf, a, s) if c in members]
            memo[f] = own + max((depth(c, seen + (f,)) for c in callees), default=0)
            return memo[f]

        roots = [r.rstrip("?") for r in hot_text.PHASES[phase] if r.rstrip("?") in funcs]

        def entry_frame(r):
            wrapper = ENGINE_ENTRY.get(r)
            return frame_size(text_of(wrapper)) if wrapper in funcs else 0

        lows = []
        for chain in CHAINS.get(phase, [[]]):
            missing = [f for f in chain if f not in funcs]
            if missing:
                notes.append(f"{phase}: chain {'>'.join(chain)} skipped, missing {', '.join(missing)}")
                continue
            frames = sum(frame_size(text_of(f)) for f in chain)
            lows.append(caller_sp - frames - max(depth(r) + entry_frame(r) for r in roots))
        if not lows:
            continue
        stack_lo, stack_hi = min(lows), caller_sp
        stack_sets = sets_of(stack_lo, stack_hi)
        if SDATA_START in marks and sdata_hi is not None:
            shared = sets_of(marks[SDATA_START], sdata_hi) & stack_sets
            if shared:
                errors.append(f"{phase}: the pinned constants share {len(shared)} D-cache lines with the stack "
                              f"(stack to {colour(stack_hi - 1):#06x}, constants from {SDATA_COLOUR:#06x})")
            # The per-object part (WC8): above the stack, or at most on the
            # top lines of the scene callback's frame (per_object_check)
            if sdata_lo is not None:
                kind, msg = per_object_check(phase, sdata_lo, marks.get(SDATA_PRE_END, marks[SDATA_START]),
                                             stack_sets, stack_hi)
                if kind == "note":
                    notes.append(msg)
                elif kind == "error":
                    errors.append(msg)

        # Static data the phase touches: named in its code, or reached
        # through the pointers the scenes pass (REACHED)
        touched = {}
        for f in members:
            if f not in funcs or f in NO_DATA_SCAN:
                continue
            for addr in data_refs(text_of(f), gp):
                s = symbol_at(syms, starts, addr)
                if s:
                    touched[s[2]] = s
        # Unnamed small data ($gp-relative, no symbol): must be pinned (D37)
        loose = {}
        for f in members:
            if f not in funcs or f in NO_DATA_SCAN:
                continue
            for line in text_of(f).splitlines():
                m = GP_REF_RE.match(line)
                if not m:
                    continue
                addr = (gp + int(m.group(1))) & 0xFFFFFFFF
                if symbol_at(syms, starts, addr):
                    continue
                if sdata_lo is None or sdata_hi is None or not (sdata_lo <= addr < sdata_hi):
                    loose.setdefault(f, set()).add(addr)
        for f in sorted(loose):
            where = ", ".join(f"{a:#010x} (colour {colour(a):#06x})" for a in sorted(loose[f])[:4])
            errors.append(f"{phase}: {f} reads {len(loose[f])} unnamed constant(s) outside the pinned "
                          f"constants: {where}; add its object file's .sdata to hot_data.ld")
        for root, name in MUST_SCAN.get(phase, []):
            if root in funcs and name in by_name and name not in touched:
                errors.append(f"{phase}: the scan of {root}() no longer finds {name}, which it reads per element "
                              "(spilled or passed in a way data_refs() does not follow): its stack check is "
                              "off until data_refs() follows it again or REACHED lists it")
        for name in REACHED.get(phase, []):
            if name in by_name:
                touched[name] = by_name[name]
            else:
                errors.append(f"{phase}: {name} (REACHED) not in this ELF")
        clashes = []
        for name, (a, size, _) in sorted(touched.items(), key=lambda kv: kv[1][0]):
            size = min(size, HOT_PREFIX.get(name, size))
            shared = sets_of(a, a + max(size, 1)) & stack_sets
            if shared:
                clashes.append((name, len(shared)))
                if name in pinned_where:
                    errors.append(f"{phase}: pinned {name} shares {len(shared)} D-cache lines with the stack")
            if args.verbose:
                flag = f"  <-- {len(shared)} lines on the stack" if shared else ""
                pin = " [pinned]" if name in pinned_where else ""
                print(f"  {phase:9s} {a:#010x} {size:6d} colour {colour(a):#06x}..{colour(a + max(size, 1) - 1):#06x}"
                      f"  {name}{pin}{flag}")
        # Pinned symbols of this phase must not evict each other
        lines_by_set = {}
        for name in sorted(n for n in touched if n in pinned_where):
            a, size, _ = touched[name]
            size = min(size, HOT_PREFIX.get(name, size))
            for line in range(a // DLINE, (a + max(size, 1) - 1) // DLINE + 1):
                other = lines_by_set.setdefault(line % N_SETS, (line, name))
                if other[0] != line:
                    errors.append(f"{phase}: pinned {name} and {other[1]} share D-cache set "
                                  f"{(line % N_SETS) * DLINE:#06x}")
                    break
        # The geometry window: clear of this phase's stack and pinned data
        if phase in GEOMETRY_PHASES:
            lo, hi = geo["LO"], geo[GEOMETRY_PHASES[phase]]
            window = {s for s in range(lo // DLINE, hi // DLINE)}
            if window & stack_sets:
                errors.append(f"{phase}: the mesh geometry window {lo:#06x}..{hi:#06x} shares "
                              f"{len(window & stack_sets)} D-cache lines with the stack")
            for name in sorted(n for n in touched if n in pinned_where and n not in IN_GEOMETRY_WINDOW):
                a, size, _ = touched[name]
                size = min(size, HOT_PREFIX.get(name, size))
                shared = sets_of(a, a + max(size, 1)) & window
                if shared:
                    errors.append(f"{phase}: pinned {name} shares {len(shared)} D-cache lines with "
                                  f"the mesh geometry window {lo:#06x}..{hi:#06x}")
        unpinned = [f"{n} ({k})" for n, k in clashes if n not in pinned_where]
        if unpinned:
            notes.append(f"{phase}: unpinned data on the stack's lines: {', '.join(unpinned)}")
        summary.append(f"{phase} stack {colour(stack_lo):#06x}..{colour(stack_hi - 1):#06x}, "
                       f"{len(touched)} symbols, {len(clashes)} on stack lines")

    if anchors:
        summary.append(anchors)
    print("hot data | " + " | ".join(summary))
    for n in notes:
        print(f"  note: {n}")
    for e in errors:
        print(f"  {'report' if args.report else 'FAIL'}: {e}")
    return 1 if errors and not args.report else 0


if __name__ == "__main__":
    sys.exit(main())

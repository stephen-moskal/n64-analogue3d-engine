#!/usr/bin/env python3
"""Compare the layout of two builds of one game, without and with Tiny3D
(Phase 4 T1; src/engine/tail.ld, docs/RENDER_PATHS.md).

A build with Tiny3D switched on links Tiny3D's library and the engine's
module src/model/, which src/engine/tail.ld places last in each output
section: every engine, game and libdragon function should keep its address
and every static variable its D-cache colour. This tool checks that:

    python3 tools/layout_twin.py BASE NEW [--map NEW.map] [--list N] [--identical]
    python3 tools/layout_twin.py --selftest

BASE is the build without Tiny3D, NEW the one with it: ELF files (read here,
no toolchain needed) or `mips64-elf-nm -n -S` listings of them. The linker
map of NEW (next to its ELF as <name>.map, or --map) says which file each
symbol came from: Tiny3D's archive (libt3d.a), the module (model/), or
another (a libdragon, libc or libm function only Tiny3D reaches).

It reports every symbol of BASE whose address differs in NEW, grouped by
section and shift (a move by whole 8 KB keeps a variable's colour), the
symbols NEW adds, and fails when
  - a function of the hot or the warm block (src/engine/hot_text.ld) moved,
  - a variable of a pinned group (hot_data.ld) changed colour or offset in
    its group, an anchor (D47) changed colour, or a variable of the
    anchored libraries' data changed colour,
  - the hot map (tools/hot_map.py) differs,
  - (with the map) a symbol of Tiny3D or of the module lies before another
    symbol of its section: the tail is not last.
With the base's map too (<name>.map beside it, or --base-map), the symbols of
library members the new link took in another order are listed apart: Tiny3D
names libm functions the base links as well, so libm's members are extracted
in another order (docs/RENDER_PATHS.md, section 8), and no move of another
kind may hide among them.

Exits 0 when none of these holds (moves of other symbols are reported, not
failed), 1 otherwise, 2 on unreadable input or when the two are plainly not
twins (another game: under 90 % of the base's global functions shared; a
debug build against a release one). Builds compiled at other times (their
__DATE__/__TIME__ strings differ) are compared with a warning. --identical
fails on any difference at all, sizes included, and refuses builds of other
times: the check of a build with Tiny3D on that never calls it. Python 3,
standard library only.
"""
import argparse
import bisect
import difflib
import io
import os
import re
import struct
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hot_data   # noqa: E402  (GROUPS, ANCHORS, ANCHOR_RANGES, colour)
import hot_map    # noqa: E402  (the hot map, fed with the symbols read here)

ICACHE_MASK = 0x3FFF
DCACHE_MASK = 0x1FFF
# The hot and warm text blocks: (start mark, end mark)
TEXT_BLOCKS = [("__engine_hot_start", "__engine_hot_end"), ("__engine_warm_start", "__engine_warm_end"),
               ("__engine_model_fixed_start", "__engine_model_fixed_end")]     # the model block's fixed part (T5a)
TEXT_MARKS = ["__engine_hot_start", "__engine_hot_rare", "__engine_hot_end",
              "__engine_warm_start", "__engine_warm_end", "__engine_model_fixed_start", "__engine_model_fixed_end"]
# Section classes by nm letter, in link order
CLASSES = [("text", "tT"), ("rodata", "rR"), ("data", "dDvV"), ("small data", "gG"),
           ("small bss", "sS"), ("bss", "bB")]
TAIL_KINDS = ("libt3d", "model")


# ---- Reading symbols -------------------------------------------------------

SHF_WRITE, SHF_ALLOC, SHF_EXECINSTR, SHF_MIPS_GPREL = 0x1, 0x2, 0x4, 0x10000000
SHT_SYMTAB, SHT_NOBITS = 2, 8
SHN_UNDEF, SHN_ABS, SHN_COMMON = 0, 0xFFF1, 0xFFF2


def elf_symbols(data):
    """([(addr, size, letter, name)] as `nm` would list them, [(addr, size,
    name)] of the allocated sections) of an ELF32 file"""
    if data[:4] != b"\x7fELF" or data[4] != 1:
        raise ValueError("not an ELF32 file")
    e = ">" if data[5] == 2 else "<"
    shoff = struct.unpack_from(e + "I", data, 32)[0]
    shentsize, shnum, shstrndx = struct.unpack_from(e + "HHH", data, 46)
    secs = [struct.unpack_from(e + "IIIIIIIIII", data, shoff + i * shentsize) for i in range(shnum)]

    def cstr(off):
        return data[off:data.index(b"\0", off)].decode("latin-1")

    names = [cstr(secs[shstrndx][4] + s[0]) for s in secs]
    out = []
    for s in secs:
        if s[1] != SHT_SYMTAB:
            continue
        strtab = secs[s[6]][4]
        for off in range(s[4], s[4] + s[5], 16):
            st_name, value, size, info, _other, shndx = struct.unpack_from(e + "IIIBBH", data, off)
            kind, bind = info & 0xF, info >> 4
            if kind in (3, 4) or shndx == SHN_UNDEF or st_name == 0:      # section, file, undefined
                continue
            if shndx == SHN_ABS:
                letter = "a"
            elif shndx == SHN_COMMON:
                letter = "c"
            elif shndx < len(secs):
                flags, stype = secs[shndx][2], secs[shndx][1]
                small = bool(flags & SHF_MIPS_GPREL) or names[shndx].startswith((".sdata", ".sbss", ".lit"))
                if not flags & SHF_ALLOC:
                    letter = "n"
                elif flags & SHF_EXECINSTR:
                    letter = "t"
                elif stype == SHT_NOBITS:
                    letter = "s" if small else "b"
                elif not flags & SHF_WRITE:
                    letter = "r"
                else:
                    letter = "g" if small else "d"
            else:
                letter = "?"
            if bind in (1, 2):                  # global, weak
                letter = letter.upper()
            out.append((value, size, letter, cstr(strtab + st_name)))
    out.sort()
    sections = sorted((sec[3], sec[5], names[i]) for i, sec in enumerate(secs) if sec[2] & SHF_ALLOC and sec[5])
    return out, sections


def nm_symbols(text):
    """[(addr, size, letter, name)] of an `nm -n -S` listing"""
    out = []
    for line in text.splitlines():
        p = line.split()
        if len(p) == 4 and re.fullmatch(r"[0-9a-fA-F]+", p[0]) and re.fullmatch(r"[0-9a-fA-F]+", p[1]):
            out.append((int(p[0], 16), int(p[1], 16), p[2], p[3]))
        elif len(p) == 3 and re.fullmatch(r"[0-9a-fA-F]+", p[0]) and p[1] not in ("U", "w", "v"):
            out.append((int(p[0], 16), 0, p[1], p[2]))
    out.sort()
    return out


def elf_blob(data):
    """The bytes of an ELF32's allocated, non-code sections that hold data
    (read-only data and initialised data): where the build's strings are"""
    if data[:4] != b"\x7fELF" or data[4] != 1:
        return b""
    e = ">" if data[5] == 2 else "<"
    shoff = struct.unpack_from(e + "I", data, 32)[0]
    shentsize, shnum, _ = struct.unpack_from(e + "HHH", data, 46)
    out = []
    for i in range(shnum):
        s = struct.unpack_from(e + "IIIIIIIIII", data, shoff + i * shentsize)
        if s[2] & SHF_ALLOC and not s[2] & SHF_EXECINSTR and s[1] != SHT_NOBITS:
            out.append(data[s[4]:s[4] + s[5]])
    return b"".join(out)


def read_blob(path):
    with open(path, "rb") as f:
        return elf_blob(f.read())


def read_symbols(path):
    """(symbols, sections) of an ELF, or of an nm listing (no sections)"""
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] == b"\x7fELF":
        return elf_symbols(data)
    return nm_symbols(data.decode("latin-1")), []


MAP_ONE_LINE = re.compile(r"^ \S+\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S.*)$")   # " .text.f  0xADDR 0xSIZE file"
MAP_NAME = re.compile(r"^ \S+$")                                               # " .text.a_long_name"
MAP_REST = re.compile(r"^\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S.*)$")          # "   0xADDR 0xSIZE file" after it


def map_inputs(text):
    """The input sections of a linker map that hold bytes: sorted [(addr, size, file)]"""
    out = []
    named = False           # the line before named a section whose address, size and file follow
    for line in text.splitlines():
        if line.startswith("Linker script and memory map"):
            out.clear()     # the lists before it (archive members, discarded sections) are not placement
            named = False
            continue
        m = MAP_ONE_LINE.match(line) or (MAP_REST.match(line) if named else None)
        named = bool(MAP_NAME.match(line))
        if m:
            addr, size = int(m.group(1), 16), int(m.group(2), 16)
            if size and addr >= 0x80000000:
                out.append((addr, size, m.group(3).strip()))
    out.sort()
    return out


def file_kind(path):
    if "libt3d.a(" in path:
        return "libt3d"
    if "libmodel.a(" in path or re.search(r"(^|/)model/[^/]+\.o$", path):
        return "model"
    return "other"


def short(path):
    """A map's file name without the toolchain's directories: libdragon.a(rspq.o)"""
    m = re.match(r"^(.*?)([^/]+\.a)\((.*)\)$", path)
    if m:
        return f"{m.group(2)}({m.group(3)})"
    return os.path.basename(path) if path.startswith("/") else path


class Owners:
    """Which file of the link an address belongs to (from a linker map)"""

    def __init__(self, inputs):
        self.inputs = sorted(inputs)
        self.starts = [i[0] for i in self.inputs]

    def of(self, addr):
        i = bisect.bisect_right(self.starts, addr) - 1
        if i >= 0 and self.inputs[i][0] <= addr < self.inputs[i][0] + self.inputs[i][1]:
            return self.inputs[i][2]
        return None


# Output sections by class: the engine's pinned groups are .bss's, the tail's
# read-only data is .rodata's
SECTION_CLASS = [(".text", "text"), (".engine_tail_rodata", "rodata"), (".rodata", "rodata"),
                 (".data", "data"), (".sdata", "small data"), (".lit", "small data"), (".sbss", "small bss"),
                 (".bss", "bss"), (".engine_hot_", "bss")]


class Build:
    """One ELF's symbols, its sections (an ELF's, not an nm listing's), its
    data's bytes (for the twin checks) and, with a map, the files its
    addresses came from"""

    def __init__(self, syms, sections=(), owners=None, blob=b""):
        self.syms = syms
        self.sections = list(sections)
        self.starts = [s[0] for s in self.sections]
        self.owners = owners
        self.blob = blob

    def klass(self, addr, letter):
        i = bisect.bisect_right(self.starts, addr) - 1
        if i >= 0 and addr < self.sections[i][0] + self.sections[i][1]:
            name = self.sections[i][2]
            for prefix, k in SECTION_CLASS:
                if name.startswith(prefix):
                    return k
            return "other"
        for k, letters in CLASSES:
            if letter in letters:
                return k
        return "other"

    def marks(self):
        return {name: addr for addr, _s, _l, name in self.syms}

    def member_order(self):
        """Per section class, the archive members in the order the link placed
        them (consecutive input sections of one member counted once)"""
        order = {}
        if not self.owners:
            return order
        for addr, _size, path in self.owners.inputs:
            if ".a(" not in path:
                continue
            seq = order.setdefault(self.klass(addr, ""), [])
            name = short(path)
            if not seq or seq[-1] != name:
                seq.append(name)
        return order


# What says whether two ELFs are twins: the same game and variant built from
# the same sources, one with Tiny3D. The engine's banner exists only in debug
# builds (debugf); __DATE__ and __TIME__ only there too
DATE_RE = re.compile(rb"(?<![A-Za-z])([A-Z][a-z]{2} [ 0-3][0-9] [0-9]{4})\x00")
TIME_RE = re.compile(rb"(?<![0-9:])([0-2][0-9]:[0-5][0-9]:[0-5][0-9])\x00")
DEBUG_BANNER = b"Dev Engine [%s build"
SHARED_NAMES_MIN = 0.9      # of the base's global functions, the share the new build must have


def twin_problems(base, new):
    """(errors, warnings): errors when the two are plainly not twins"""
    errors, warnings = [], []
    gb = {s[3] for s in base.syms if s[2] == "T"}
    gn = {s[3] for s in new.syms if s[2] == "T"}
    if gb and len(gb & gn) < SHARED_NAMES_MIN * len(gb):
        errors.append(f"not twins: the new build has {len(gb & gn)} of the base's {len(gb)} global functions "
                      "(another game?)")
    if base.blob and new.blob:
        db, dn = DEBUG_BANNER in base.blob, DEBUG_BANNER in new.blob
        if db != dn:
            errors.append(f"not twins: a {'debug' if db else 'release'} build against a "
                          f"{'debug' if dn else 'release'} one")
        stamp_b = set(DATE_RE.findall(base.blob)) | set(TIME_RE.findall(base.blob))
        stamp_n = set(DATE_RE.findall(new.blob)) | set(TIME_RE.findall(new.blob))
        if stamp_b != stamp_n:
            warnings.append("the two were compiled at other times (" +
                            " ".join(sorted(x.decode() for x in stamp_b)) + " against " +
                            " ".join(sorted(x.decode() for x in stamp_n)) + "): two files compiled in different "
                            "seconds keep two __TIME__ strings, and read-only data moves by their size; build "
                            "both with one SOURCE_DATE_EPOCH")
    return errors, warnings


def reordered_windows(base, new):
    """Per section class, the address ranges (in the new build and in the
    base) that the archive members the new link took in another order span,
    from where each was to where it is: a member taken earlier pushes the
    members between its two places later by its size. The members are those
    outside the longest matching runs of the two orders (members only one
    build has are added, not reordered)"""
    windows = {}
    ob, on = base.member_order(), new.member_order()
    for k, seq_n in on.items():
        seq_b = ob.get(k, [])
        common = set(seq_b) & set(seq_n)
        sb = [m for m in seq_b if m in common]
        sn = [m for m in seq_n if m in common]
        matched = set()
        for blk in difflib.SequenceMatcher(None, sb, sn, autojunk=False).get_matching_blocks():
            matched.update(sn[blk.b:blk.b + blk.size])
        for member in set(sn) - matched:
            spots = []
            for build in (base, new):
                spots += [(a, a + s) for a, s, path in build.owners.inputs
                          if short(path) == member and build.klass(a, "") == k]
            if spots:
                windows.setdefault(k, []).append((min(a for a, _e in spots), max(e for _a, e in spots), member))
    return windows


# ---- Comparing -------------------------------------------------------------

def pair(base, new):
    """(name, base symbol, new symbol) for the names both have; names that occur
    more than once (static symbols of several files) pair in address order, and
    a name whose count differs is listed apart"""
    by_b, by_n = {}, {}
    for s in base:
        by_b.setdefault(s[3], []).append(s)
    for s in new:
        by_n.setdefault(s[3], []).append(s)
    pairs, ambiguous = [], []
    for name, bs in by_b.items():
        ns = by_n.get(name)
        if not ns:
            continue
        if len(bs) != len(ns):
            ambiguous.append(name)
            continue
        for b, n in zip(bs, ns):
            pairs.append((name, b, n))
    only_new = [s for s in new if s[3] not in by_b]
    only_base = [s for s in base if s[3] not in by_n]
    return pairs, ambiguous, only_new, only_base


def colour_kept(letter, a, b):
    mask = ICACHE_MASK if letter in "tT" else DCACHE_MASK
    return (a & mask) == (b & mask)


def pinned_failures(mb, mn, pairs):
    """Moves of the pinned and anchored layout (mb, mn: the builds' marks)"""
    fails = []
    for mark in TEXT_MARKS:
        if mark in mb and mb.get(mark) != mn.get(mark):
            fails.append(f"{mark} moved: {mb[mark]:#x} -> {mn.get(mark, 0):#x}")
    for lo, hi in TEXT_BLOCKS:
        if lo not in mb or hi not in mb:
            continue
        for name, b, n in pairs:
            if b[2] in "tT" and mb[lo] <= b[0] < mb[hi] and b[0] != n[0]:
                fails.append(f"{name} ({lo[2:]}) moved: {b[0]:#x} -> {n[0]:#x}")
    for start, end, _colour, _names in hot_data.GROUPS:
        if start not in mb or end not in mb:
            continue
        if start not in mn:
            fails.append(f"pinned group {start} missing in the new build")
            continue
        if (mb[start] & DCACHE_MASK) != (mn[start] & DCACHE_MASK):
            fails.append(f"pinned group {start} changed colour: {mb[start] & DCACHE_MASK:#06x} -> "
                         f"{mn[start] & DCACHE_MASK:#06x}")
        for name, b, n in pairs:
            if b[2] in hot_data.DATA_TYPES and mb[start] <= b[0] < mb[end] and \
                    b[0] - mb[start] != n[0] - mn[start]:
                fails.append(f"{name} (pinned in {start}) moved inside its group: offset "
                             f"{b[0] - mb[start]} -> {n[0] - mn[start]}")
    for mark, _want in hot_data.ANCHORS:
        if mark in mb and (mark not in mn or (mb[mark] & DCACHE_MASK) != (mn[mark] & DCACHE_MASK)):
            fails.append(f"anchor {mark} changed colour: {mb[mark] & DCACHE_MASK:#06x} -> "
                         f"{mn.get(mark, 0) & DCACHE_MASK:#06x}")
    for what, (lo, hi) in hot_data.ANCHOR_RANGES.items():
        if lo not in mb or hi not in mb:
            continue
        for name, b, n in pairs:
            if b[2] in hot_data.DATA_TYPES and mb[lo] <= b[0] < mb[hi] and not colour_kept(b[2], b[0], n[0]):
                fails.append(f"{name} (anchored {what}) changed colour: {b[0] & DCACHE_MASK:#06x} -> "
                             f"{n[0] & DCACHE_MASK:#06x}")
    return fails


def hot_map_of(syms):
    """tools/hot_map.py's map, from symbols read here (it would run nm)"""
    sized = [(a, s, letter, name) for a, s, letter, name in syms if s]
    marks = {name: a for a, s, _l, name in syms if not s}
    saved = hot_map.symbols
    hot_map.symbols = lambda _elf: (sized, marks)
    try:
        return hot_map.hot_map("")
    except KeyError as e:           # not an engine ELF: no hot block marks
        return [f"no mark {e}"]
    finally:
        hot_map.symbols = saved


def tail_failures(new):
    """Every symbol of Tiny3D and of the module after every other one of its class"""
    fails = []
    last_other, first_tail = {}, {}
    for addr, _size, letter, name in new.syms:
        k = new.klass(addr, letter)
        path = new.owners.of(addr)
        if k == "other" or path is None:
            continue
        if file_kind(path) in TAIL_KINDS:
            if k not in first_tail or addr < first_tail[k][0]:
                first_tail[k] = (addr, name, path)
        elif k not in last_other or addr > last_other[k][0]:
            last_other[k] = (addr, name, path)
    for k, (addr, name, path) in sorted(first_tail.items()):
        other = last_other.get(k)
        if other and other[0] > addr:
            fails.append(f"{k}: {name} ({short(path)}) at {addr:#x} lies before {other[1]} ({short(other[2])}) "
                         f"at {other[0]:#x}: Tiny3D's part is not last (src/engine/tail.ld, engine_ld.awk)")
    return fails


def compare(base, new, listing=12, identical=False, out=sys.stdout):
    # Tiny3D's and the module's symbols (by the map) are not paired: a static
    # of theirs named like one of the engine's would make the name ambiguous
    tail = []
    others = new.syms
    if new.owners:
        tail = [s for s in new.syms if file_kind(new.owners.of(s[0]) or "") in TAIL_KINDS]
        others = [s for s in new.syms if file_kind(new.owners.of(s[0]) or "") not in TAIL_KINDS]
    pairs, ambiguous, only_new, only_base = pair(base.syms, others)
    only_new += tail
    moved = [(name, b, n) for name, b, n in pairs if b[0] != n[0]]
    resized = [(name, b, n) for name, b, n in pairs if b[1] != n[1]]
    fails = pinned_failures(base.marks(), new.marks(), pairs)
    pinned_ok = not fails
    twin_errors, twin_warnings = twin_problems(base, new)
    for w in twin_warnings:
        print(f"  WARNING: {w}", file=out)
    if twin_errors or (identical and twin_warnings):
        for e in twin_errors + (twin_warnings if identical else []):
            print(f"  REFUSED: {e}", file=out)
        print("layout twin: not compared", file=out)
        return 2

    hb, hn = hot_map_of(base.syms), hot_map_of(new.syms)
    # The model block's marked part (N lines) is Tiny3D's and the module's: a
    # twin without them has none, and their place is the tail's check
    if not any(line.startswith("N ") for line in hb):
        hn = [line for line in hn if not line.startswith("N ")]
    if hb != hn:
        sb, sn = set(hb), set(hn)
        fails.append("the hot map differs: " + "; ".join(
            [f"- {line}" for line in hb if line not in sn][:4] + [f"+ {line}" for line in hn if line not in sb][:4]))
    if new.owners:
        fails.extend(tail_failures(new))
    if identical and (moved or resized or only_new or only_base or ambiguous):
        fails.append(f"--identical: {len(moved)} symbols moved, {len(resized)} of another size, {len(only_new)} "
                     f"added, {len(only_base)} gone (a game with Tiny3D on that calls none of it links none of it: "
                     f"the Makefile's MODEL_LIB)")

    changed = sum(1 for _n, b, n in moved if not colour_kept(b[2], b[0], n[0]))
    print(f"layout twin: {len(pairs)} symbols in both, {len(pairs) - len(moved)} at the same address, "
          f"{len(moved)} moved ({changed} of them to another cache colour); {len(only_new)} only in the new "
          f"build, {len(only_base)} only in the base", file=out)
    print(f"  hot map: {'identical' if hb == hn else 'DIFFERENT'}; pinned code, pinned data and anchors: "
          f"{'unchanged' if pinned_ok else 'MOVED (FAIL lines)'}", file=out)

    # Moves, by section class and shift: a run of one shift is one line. The
    # symbols of library members the new link took in another order (Tiny3D
    # names libm functions the base also links: the archive's members are then
    # extracted in another order) are a class of their own, listed apart, so
    # that a move of another kind is not hidden among them
    windows = reordered_windows(base, new) if base.owners and new.owners else {}
    groups, by_order = {}, []
    for name, b, n in sorted(moved, key=lambda m: m[1][0]):
        k = base.klass(b[0], b[2])
        member = short(new.owners.of(n[0]) or "") if new.owners else ""
        # (a member that only follows its section's whole move keeps its
        # colour and stays with the section's line)
        in_window = any(lo <= b[0] < hi or lo <= n[0] < hi for lo, hi, _m in windows.get(new.klass(n[0], n[2]), ()))
        if ".a(" in member and in_window and not colour_kept(b[2], b[0], n[0]):
            by_order.append((name, b, n, member))
            continue
        key = (k, n[0] - b[0], colour_kept(b[2], b[0], n[0]))
        groups.setdefault(key, []).append((name, b, n))
    order = [c for c, _l in CLASSES] + ["other"]
    for (k, shift, kept), items in sorted(groups.items(), key=lambda kv: (order.index(kv[0][0]), kv[1][0][1][0])):
        where = ""
        if new.owners:
            files = sorted({short(new.owners.of(n[0]) or "?") for _name, _b, n in items})
            where = f"; in {', '.join(files[:4])}{f' and {len(files) - 4} more files' if len(files) > 4 else ''}"
        print(f"  moved: {k:10s} {len(items):5d} by {shift:+d} ({'colour kept' if kept else 'other colour'})"
              f": {items[0][0]} .. {items[-1][0]}{where}", file=out)
    if by_order:
        taken = sorted({m for wins in windows.values() for _lo, _hi, m in wins})
        members = sorted({m for *_x, m in by_order})
        print(f"  library members in another order: {', '.join(taken)} taken elsewhere; "
              f"{len(by_order)} symbols of {len(members)} members moved by it to another colour: "
              + ", ".join(f"{name} {n[0] - b[0]:+d}" for name, b, n, _m in by_order[:listing])
              + (" ..." if len(by_order) > listing else ""), file=out)
    if resized:
        print(f"  another size ({len(resized)}): " + ", ".join(
            f"{name} {b[1]} -> {n[1]}" for name, b, n in resized[:listing]) +
            (" ..." if len(resized) > listing else ""), file=out)
    # What the new build adds: Tiny3D's, the module's, and what else they made the linker take
    if only_new:
        kinds = {}
        for s in only_new:
            path = new.owners.of(s[0]) if new.owners else None
            kinds.setdefault(file_kind(path) if path else ("(no map)" if not new.owners else "(not in the map)"),
                             []).append((s, path))
        print("  added: " + ", ".join(f"{len(v)} {k}" for k, v in sorted(kinds.items())) +
              f" ({sum(s[1] for s in only_new)} B of sized symbols)", file=out)
        for k, v in sorted(kinds.items()):
            if k in TAIL_KINDS:
                continue
            for s, path in v[:listing]:
                print(f"    {k}: {s[3]} ({new.klass(s[0], s[2])}, {s[1]} B{', ' + short(path) if path else ''})",
                      file=out)
            if len(v) > listing:
                print(f"    ... {len(v) - listing} more", file=out)
    if only_base:
        print("  only in the base: " + ", ".join(s[3] for s in only_base[:listing]) +
              (" ..." if len(only_base) > listing else ""), file=out)
    if ambiguous:
        print(f"  names whose count differs ({len(ambiguous)}): {', '.join(sorted(ambiguous)[:listing])}", file=out)
    for f in fails:
        print(f"  FAIL: {f}", file=out)
    print("layout twin: " + ("FAIL" if fails else "OK"), file=out)
    return 1 if fails else 0


# ---- Self-test -------------------------------------------------------------

def selftest():
    """The rules on made-up nm listings: what passes, what fails"""
    hot = 0x80000400
    base = [
        (hot, 0, "T", "__engine_hot_start"), (hot, 0x100, "T", "mesh_draw"), (hot + 0x100, 0, "T", "__engine_hot_rare"),
        (hot + 0x200, 0, "T", "__engine_hot_end"), (hot + 0x200, 0, "T", "__engine_warm_start"),
        (hot + 0x200, 0x40, "T", "texture_bind"), (hot + 0x240, 0, "T", "__engine_warm_end"),
        (0x80001000, 0x80, "T", "cold_fn"), (0x80001080, 0x40, "t", "helper"), (0x80001100, 0x40, "t", "helper"),
        (0x80004200, 0, "R", "__engine_hot_rodata_start"), (0x80004200, 0x40, "R", "TRIFMT_ZBUF"),
        (0x80004240, 0, "R", "__engine_hot_rodata_end"), (0x80004300, 0x20, "r", "strings"),
        (0x80006070, 0, "D", "__engine_anchor_data"), (0x80006070, 0x100, "d", "__fontdb_monogram"),
        (0x80006170, 0, "D", "__engine_anchor_data_end"), (0x80006200, 0x10, "d", "game_table"),
        (0x800086a0, 0, "B", "__engine_anchor_bss"), (0x800086a0, 0x10, "b", "fonts"),
        (0x800086b0, 0, "B", "__engine_anchor_bss_end"), (0x8000b400, 0, "B", "__bss_end"),
    ]

    def run(new, owners=None):
        with open(os.devnull, "w") as sink:
            return compare(Build(base), Build(new, owners=owners), out=sink)

    def shifted(names, by):
        return [(a + by, s, letter, n) if n in names else (a, s, letter, n) for a, s, letter, n in base]

    data_names = {n for a, s, letter, n in base if a >= 0x80004000}
    tail = [(0x80001140, 0x100, "T", "t3d_init")]
    cases = [
        ("the twin itself", base, 0),
        ("Tiny3D's code added after the rest", base + tail, 0),
        ("the data after .text one 8 KB step later", shifted(data_names, 0x2000) + tail, 0),
        ("cold code moved", shifted({"cold_fn"}, 0x20), 0),
        ("a function of the hot block moved", shifted({"mesh_draw"}, 0x20), 1),
        ("a function of the warm block moved", shifted({"texture_bind"}, 0x10), 1),
        ("a pinned group changed colour", shifted({"__engine_hot_rodata_start", "TRIFMT_ZBUF",
                                                   "__engine_hot_rodata_end"}, 0x40), 1),
        ("an anchor changed colour", shifted({"__bss_end"}, 0x10), 1),
        ("anchored data changed colour", shifted({"__fontdb_monogram"}, 0x10), 1),
    ]
    ok = True
    for what, new, want in cases:
        got = run(new)
        if got != want:
            print(f"layout_twin selftest FAIL: {what}: exit {got}, wanted {want}")
            ok = False
    with open(os.devnull, "w") as sink:
        if compare(Build(base), Build(base), identical=True, out=sink) != 0 or                 compare(Build(base), Build(base + tail), identical=True, out=sink) != 1:
            print("layout_twin selftest FAIL: --identical")
            ok = False
    # The tail rule, with a map that names the files
    owners = Owners([(0x80001000, 0x140, "build/debug/render/mesh.o"),
                     (0x80001140, 0x100, "build/t3d/libt3d.a(t3d.o)"),
                     (0x80000f00, 0x100, "build/t3d/libt3d.a(t3dmath.o)")])
    if run(base + tail, owners) != 0:
        print("layout_twin selftest FAIL: Tiny3D last: rejected")
        ok = False
    if run(base + tail + [(0x80000f00, 0x40, "T", "t3d_vec3_norm")], owners) != 1:
        print("layout_twin selftest FAIL: Tiny3D before cold_fn: passed")
        ok = False
    # Library members taken in another order (both maps): their moves and the
    # moves they cause are listed apart, an engine function's move is not
    text = [(0x80001000, 0x2000, ".text")]
    lib = "/tc/lib/libm.a(libm_a-{}.o)"
    b_syms = [(0x80001000, 0x10, "T", "fa"), (0x80001010, 0x10, "T", "fb"), (0x80001020, 0x8, "T", "fc"),
              (0x80002000, 0x20, "T", "engine_fn")]
    n_syms = [(0x80001000, 0x8, "T", "fc"), (0x80001008, 0x10, "T", "fa"), (0x80001018, 0x10, "T", "fb"),
              (0x80002020, 0x20, "T", "engine_fn")]
    b_own = Owners([(0x80001000, 0x10, lib.format("a")), (0x80001010, 0x10, lib.format("b")),
                    (0x80001020, 0x8, lib.format("c")), (0x80002000, 0x20, "build/debug/render/mesh.o")])
    n_own = Owners([(0x80001000, 0x8, lib.format("c")), (0x80001008, 0x10, lib.format("a")),
                    (0x80001018, 0x10, lib.format("b")), (0x80002020, 0x20, "build/debug-t3d/render/mesh.o")])
    report = io.StringIO()
    compare(Build(b_syms, text, b_own), Build(n_syms, text, n_own), out=report)
    lines = report.getvalue().splitlines()
    order = [x for x in lines if "library members in another order" in x]
    engine = [x for x in lines if x.strip().startswith("moved:") and "engine_fn" in x]
    if not order or "3 symbols" not in order[0] or "engine_fn" in order[0] or not engine:
        print("layout_twin selftest FAIL: library members in another order: " + " | ".join(lines))
        ok = False
    # The readers: an nm listing, and a map's input sections
    if nm_symbols("80000400 00000100 T mesh_draw\n80000400 T __engine_hot_start\n         U memset\n") != \
            [(0x80000400, 0, "T", "__engine_hot_start"), (0x80000400, 0x100, "T", "mesh_draw")]:
        print("layout_twin selftest FAIL: nm listing")
        ok = False
    sample = ("Archive member included\n 0x80000000 0x10 ignored\nLinker script and memory map\n"
              " .text.t3d_init\n                0x8003b7f0       0xd0 build/t3d/libt3d.a(t3d.o)\n"
              "                0x8003b7f0                t3d_init\n"
              " .text.mesh_draw 0x80000400      0x100 build/debug/render/mesh.o\n")
    if map_inputs(sample) != [(0x80000400, 0x100, "build/debug/render/mesh.o"),
                              (0x8003b7f0, 0xd0, "build/t3d/libt3d.a(t3d.o)")]:
        print(f"layout_twin selftest FAIL: map reader: {map_inputs(sample)}")
        ok = False
    if file_kind("build/games/t3d/debug/model/model.o") != "model" or file_kind("build/debug/render/model_x.o") != "other":
        print("layout_twin selftest FAIL: file kinds")
        ok = False
    # The ELF reader, on a two-symbol ELF32 written here
    with tempfile.TemporaryDirectory() as d:
        path = os.path.join(d, "t.elf")
        with open(path, "wb") as f:
            f.write(tiny_elf())
        got = read_symbols(path)
        if got != ([(0x80000400, 0x20, "T", "mesh_draw"), (0x80010000, 0, "b", "pool")],
                   [(0x80000400, 0x20, ".text"), (0x80010000, 0x100, ".bss")]):
            print(f"layout_twin selftest FAIL: ELF reader: {got}")
            ok = False
    print("layout_twin selftest " + ("OK" if ok else "FAILED"))
    return 0 if ok else 1


def tiny_elf():
    """A big-endian ELF32 with .text, .bss, .symtab, .strtab, .shstrtab"""
    shstr = b"\0.text\0.bss\0.symtab\0.strtab\0.shstrtab\0"
    strtab = b"\0mesh_draw\0pool\0"
    text = b"\0" * 0x20

    def sym(name, value, size, info, shndx):
        return struct.pack(">IIIBBH", name, value, size, info, 0, shndx)
    symtab = sym(0, 0, 0, 0, 0) + sym(1, 0x80000400, 0x20, 0x12, 1) + sym(11, 0x80010000, 0, 0x01, 2)
    off_text = 52
    off_sym = off_text + len(text)
    off_str = off_sym + len(symtab)
    off_shstr = off_str + len(strtab)
    shoff = (off_shstr + len(shstr) + 3) & ~3

    def sh(name, stype, flags, addr, off, size, link=0, info=0, align=4, entsize=0):
        return struct.pack(">IIIIIIIIII", name, stype, flags, addr, off, size, link, info, align, entsize)
    shdrs = (sh(0, 0, 0, 0, 0, 0) + sh(1, 1, 0x6, 0x80000400, off_text, len(text)) +
             sh(7, 8, 0x3, 0x80010000, off_text, 0x100) + sh(12, 2, 0, 0, off_sym, len(symtab), 4, 2, 4, 16) +
             sh(20, 3, 0, 0, off_str, len(strtab)) + sh(28, 3, 0, 0, off_shstr, len(shstr)))
    head = (b"\x7fELF\x01\x02\x01" + b"\0" * 9 +
            struct.pack(">HHIIIIIHHHHHH", 2, 8, 1, 0x80000400, 0, shoff, 0, 52, 0, 0, 40, 6, 5))
    body = head + text + symtab + strtab + shstr
    return body + b"\0" * (shoff - len(body)) + shdrs


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("base", nargs="?", help="the build without Tiny3D: an ELF or an nm -n -S listing")
    ap.add_argument("new", nargs="?", help="the same game built with it")
    ap.add_argument("--map", help="the new build's linker map (default: <new without .elf>.map, if there)")
    ap.add_argument("--base-map", help="the base's (default: <base without .elf>.map, if there): with both maps "
                    "the library members linked in another order are told apart")
    ap.add_argument("--list", type=int, default=12, help="symbols listed per group (default 12)")
    ap.add_argument("--identical", action="store_true",
                    help="fail on any difference: the twin of a build that links none of Tiny3D")
    ap.add_argument("--selftest", action="store_true", help="check the rules on made-up builds and exit")
    args = ap.parse_args()
    if args.selftest:
        return selftest()
    if not args.base or not args.new:
        ap.error("BASE and NEW are needed")
    try:
        base = Build(*read_symbols(args.base), blob=read_blob(args.base))
        new = Build(*read_symbols(args.new), blob=read_blob(args.new))
        path = args.map or (os.path.splitext(args.new)[0] + ".map")
        if os.path.exists(path):
            with open(path, encoding="latin-1") as f:
                new.owners = Owners(map_inputs(f.read()))
        elif args.map:
            raise OSError(f"no map {path}")
        base_map = args.base_map or (os.path.splitext(args.base)[0] + ".map")
        if os.path.exists(base_map):
            with open(base_map, encoding="latin-1") as f:
                base.owners = Owners(map_inputs(f.read()))
        elif args.base_map:
            raise OSError(f"no map {base_map}")
    except (OSError, ValueError, struct.error) as e:
        print(f"layout_twin: {e}", file=sys.stderr)
        return 2
    print(f"layout twin: base {args.base}, new {args.new}" + ("" if new.owners else " (no map: files not named)"))
    return compare(base, new, listing=args.list, identical=args.identical)


if __name__ == "__main__":
    sys.exit(main())

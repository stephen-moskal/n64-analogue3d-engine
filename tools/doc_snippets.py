#!/usr/bin/env python3
"""Check that a document's code blocks quote real files (docs/GETTING_STARTED.md).

A fenced block whose info string names a file (a word with a '/', usually
after the language; a second word is taken as a file name too)

    ```c examples/minimal/main.c

is a quote: its lines must stand in that file, together and in the same
order (trailing spaces ignored; a block inside a list may be indented, the
fence's indentation is removed from its lines). A quote must hold at least
two non-blank lines, or one of 20 characters or more: a lone `}` or
`return 0;` stands in any file and proves nothing. Blocks without a file
name (shell commands) are not checked. Paths are relative to the repository.

    python3 tools/doc_snippets.py docs/GETTING_STARTED.md [more documents]
    python3 tools/doc_snippets.py --selftest

Exits 1 when a quote is not in its file or the file does not exist, naming
the document line of each, and when a document has no quote at all (nothing
would be checked). CI runs it, so an example changed without its document
fails the build.
"""
import argparse
import os
import sys
import tempfile

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
MIN_SINGLE_LINE = 20        # a one-line quote shorter than this proves nothing


def quoted_path(words):
    """The file an info string names: the first word with a '/', else a second word"""
    for w in words:
        if "/" in w:
            return w
    return words[1] if len(words) >= 2 else None


def too_short(lines):
    content = [l.strip() for l in lines if l.strip()]
    return len(content) < 2 and (not content or len(content[0]) < MIN_SINGLE_LINE)


def blocks(text):
    """(line number of the opening fence, file named in its info string or None, lines)"""
    out = []
    lines = text.split("\n")
    i = 0
    while i < len(lines):
        stripped = lines[i].lstrip(" ")
        if stripped.startswith("```"):
            indent = len(lines[i]) - len(stripped)
            path = quoted_path(stripped[3:].split())
            start = i + 1
            body = []
            i += 1
            while i < len(lines) and not lines[i].lstrip(" ").startswith("```"):
                line = lines[i]
                body.append(line[indent:] if line[:indent].strip() == "" else line)
                i += 1
            out.append((start, path, body))
        i += 1
    return out


def contains(haystack, needle):
    n = len(needle)
    return any(haystack[k:k + n] == needle for k in range(len(haystack) - n + 1))


def check(doc, root):
    """Problems found in one document, and how many quotes it holds"""
    problems, quotes = [], 0
    with open(doc, encoding="utf-8") as f:
        text = f.read()
    for line_no, path, body in blocks(text):
        if path is None:
            continue
        quotes += 1
        want = [l.rstrip() for l in body]
        while want and want[-1] == "":
            want.pop()
        src = os.path.join(root, path)
        if not os.path.isfile(src):
            problems.append(f"{doc}:{line_no}: quotes {path}, which does not exist")
            continue
        with open(src, encoding="utf-8") as f:
            have = [l.rstrip() for l in f.read().split("\n")]
        if too_short(want):
            problems.append(f"{doc}:{line_no}: a quote of {path} too short to prove anything (at least two "
                            f"non-blank lines, or one of {MIN_SINGLE_LINE} characters)")
        elif not contains(have, want):
            problems.append(f"{doc}:{line_no}: the block is not a slice of {path} (first line: {want[0].strip()!r})")
    if quotes == 0:
        problems.append(f"{doc}: no block names a file (```c path/to/file.c): nothing was checked")
    return problems, quotes


def selftest():
    with tempfile.TemporaryDirectory() as root:
        os.makedirs(os.path.join(root, "ex"))
        with open(os.path.join(root, "ex", "a.c"), "w", encoding="utf-8") as f:
            f.write("int a;\nint b;   \n\nint c;\n")
        doc = os.path.join(root, "doc.md")

        def run(md):
            with open(doc, "w", encoding="utf-8") as f:
                f.write(md)
            return check(doc, root)

        problems, n = run("text\n```c ex/a.c\nint a;\nint b;\n```\n\n```sh\nmake\n```\n")
        assert not problems and n == 1, problems
        problems, n = run("1. step\n\n   ```c ex/a.c\n   int b;\n\n   int c;\n   ```\n")
        assert not problems and n == 1, problems             # indented in a list, a blank line inside
        problems, _ = run("```c ex/a.c\nint a;\nint c;\n```\n")
        assert len(problems) == 1 and "not a slice" in problems[0], problems   # not contiguous
        problems, _ = run("```c ex/a.c\nint b;\nint a;\n```\n")
        assert len(problems) == 1, problems                  # out of order
        problems, _ = run("```c ex/missing.c\nint a;\n```\n")
        assert len(problems) == 1 and "does not exist" in problems[0], problems
        problems, _ = run("```sh\nmake\n```\n")
        assert len(problems) == 1 and "nothing was checked" in problems[0], problems
        problems, n = run("```ex/a.c\nint a;\nint b;\n```\n")
        assert not problems and n == 1, problems             # a path without a language is checked
        problems, _ = run("```ex/a.c\nint a;\nint z;\n```\n")
        assert len(problems) == 1 and "not a slice" in problems[0], problems
        problems, _ = run("```c ex/a.c\nint c;\n```\n")
        assert len(problems) == 1 and "too short" in problems[0], problems     # one short line
        problems, _ = run("```c ex/a.c\n\n```\n")
        assert len(problems) == 1 and "too short" in problems[0], problems     # empty
        with open(os.path.join(root, "ex", "b.mk"), "w", encoding="utf-8") as f:
            f.write("GAME_TITLE ?= A Long Enough Title\n")
        problems, n = run("```make ex/b.mk\nGAME_TITLE ?= A Long Enough Title\n```\n")
        assert not problems and n == 1, problems             # one line of 20 characters or more
    print("doc_snippets selftest OK")
    return 0


def main():
    ap = argparse.ArgumentParser(description="check that a document's code blocks quote real files")
    ap.add_argument("docs", nargs="*")
    ap.add_argument("--selftest", action="store_true")
    args = ap.parse_args()
    if args.selftest:
        return selftest()
    if not args.docs:
        ap.error("name at least one document")
    status = 0
    for doc in args.docs:
        problems, quotes = check(doc, ROOT)
        for p in problems:
            print(f"  FAIL: {p}")
        if problems:
            status = 1
        else:
            print(f"doc_snippets: {doc}: {quotes} quoted blocks, every one in its file")
    return status


if __name__ == "__main__":
    sys.exit(main())

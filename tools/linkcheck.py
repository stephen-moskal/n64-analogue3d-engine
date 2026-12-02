#!/usr/bin/env python3
"""Check the relative links of README.md, CLAUDE.md and docs/*.md: every
target file must exist (anchors are not checked). Run from the repo root:

    libdragon exec python3 tools/linkcheck.py

Exit status 1 when a link is broken.
"""
import os
import re
import sys

LINK = re.compile(r"\]\(([^)\s]+)\)")


def main():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    os.chdir(root)
    files = ["README.md", "CLAUDE.md"] + sorted("docs/" + f for f in os.listdir("docs") if f.endswith(".md"))
    bad = 0
    for f in files:
        base = os.path.dirname(f)
        for m in LINK.finditer(open(f, encoding="utf-8").read()):
            target = m.group(1)
            if re.match(r"^(https?:|mailto:|#)", target):
                continue
            path = target.split("#")[0].replace("%20", " ")
            if not os.path.exists(os.path.normpath(os.path.join(base, path))):
                print(f"{f}: broken link -> {target}")
                bad += 1
    print(f"{len(files)} files checked, {bad} broken")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

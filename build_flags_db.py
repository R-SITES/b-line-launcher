#!/usr/bin/env python3
"""Build the B-Line launcher's flags catalogue from the engine's own docs.

Source of truth: ~/b-line/docs/server-env.md. Every setting is a table row:

    | `XEN_SLOTS` | `4` | `--slots` | description with <br><br> lines |

The description keeps its value list (`auto`  ... / `off`  ...), which is how the UI
knows a setting is a select and what it may take. Output: flags_db.json.

    python3 build_flags_db.py [path-to-server-env.md] [out.json]
"""
from __future__ import annotations

import json
import os
import re
import sys
from pathlib import Path

DEFAULT_MD = Path.home() / "b-line/docs/server-env.md"
DEFAULT_OUT = Path(__file__).resolve().parent / "flags_db.json"


def clean(text: str) -> str:
    t = text.replace("<br>", "\n").replace("<br/>", "\n").replace("<br />", "\n")
    t = t.replace("**", "")
    t = re.sub(r"`([^`]*)`", r"\1", t)          # drop markdown code ticks
    t = re.sub(r"[ \t]+\n", "\n", t)
    t = re.sub(r"\n{3,}", "\n\n", t)
    return t.strip()


def options_from(help_text: str) -> list[str]:
    """Value list a setting documents: lines that start with `value`  description."""
    opts = []
    for line in help_text.splitlines():
        m = re.match(r"^([A-Za-z0-9_.|/-]{1,24})\s{2,}\S", line)
        if m and "|" not in line[:4]:
            v = m.group(1)
            if v.lower() not in ("note", "gives", "takes", "output", "limits", "memory", "tip", "memory"):
                opts.append(v)
    # de-dup, keep order, drop single-token prose lines
    seen, out = set(), []
    for o in opts:
        if o not in seen and len(o) <= 24:
            seen.add(o)
            out.append(o)
    return out[:12]


def main() -> int:
    md = Path(sys.argv[1]) if len(sys.argv) > 1 else DEFAULT_MD
    out = Path(sys.argv[2]) if len(sys.argv) > 2 else DEFAULT_OUT
    rows, cur_section = [], ""
    for line in md.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("## "):
            cur_section = line[3:].strip()
            continue
        if not line.startswith("|"):
            continue
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if len(cells) < 4 or cells[0].startswith("---") or cells[0].lower().startswith("setting"):
            continue
        env = cells[0].strip("`")
        if not env.startswith("XEN_"):
            continue
        default = cells[1].strip("`")
        flag = cells[2].strip()
        flag = "" if flag.startswith("(") else flag.strip("`")
        help_text = clean(cells[3])
        opts = options_from(help_text)
        kind = "number" if re.fullmatch(r"-?\d+(\.\d+)?", default or "") else (
            "select" if len(opts) >= 2 else "text")
        rows.append({
            "env": env,
            "default": default,
            "flag": flag,
            "help": help_text,
            "options": opts if kind == "select" else [],
            "type": kind,
            "section": cur_section,
        })
    # Portable label: the live path is under $HOME, and a published flags_db.json must never
    # carry a username (mirror-leak rule) - write ~/b-line/docs/server-env.md, not /home/<user>/...
    src = str(md)
    home = str(Path.home())
    if src.startswith(home + os.sep):
        src = "~" + src[len(home):]
    out.write_text(json.dumps({"source": src, "count": len(rows), "flags": rows}, indent=1))
    kinds = {}
    for r in rows:
        kinds[r["type"]] = kinds.get(r["type"], 0) + 1
    print(f"{len(rows)} settings -> {out}  {kinds}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

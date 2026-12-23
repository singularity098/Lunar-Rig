#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Puts the owner's NAM captures into resources/nam/ under Lunar Rig's own names, for the plugin's built-in models.

    python3 tools/prepare_builtin_nams.py MAKE MODEL CAPTURE.nam=NAME [...]

Writes resources/nam/NAME.nam: the capture with its metadata's name, gear_make and gear_model replaced (NAME, MAKE and
MODEL), and nothing else touched: the weights stay byte for byte. Give built-in models made-up names, never a real
maker's. Never rename or remove one that has shipped: projects and presets point at it by name.
"""

import json
import pathlib
import sys

OUT = pathlib.Path(__file__).resolve().parent.parent / "resources" / "nam"


def renamed(text: str, fields: dict) -> str:
    before = json.loads(text)
    for key, value in fields.items():
        old = f'"{key}": {json.dumps(before["metadata"][key])}'
        if text.count(old) != 1:
            sys.exit(f"{key}: expected once, found {text.count(old)} times")
        text = text.replace(old, f'"{key}": {json.dumps(value)}')
    after = json.loads(text)
    before["metadata"].update(fields)
    if after != before:
        sys.exit("something other than the names changed")
    return text


def main() -> None:
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    make, model = sys.argv[1:3]
    OUT.mkdir(parents=True, exist_ok=True)
    for arg in sys.argv[3:]:
        source, name = arg.rsplit("=", 1)
        text = pathlib.Path(source).read_text(encoding="utf-8")
        text = renamed(text, {"name": name, "gear_make": make, "gear_model": model})
        (OUT / f"{name}.nam").write_text(text, encoding="utf-8", newline="")
        print(f"{name}.nam: {len(text)} bytes")


if __name__ == "__main__":
    main()

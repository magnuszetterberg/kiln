#!/usr/bin/env python3
"""Writes docs/reference.md from `kiln schema`, so that it always matches the engine.

    scripts/reference.py [kiln program] [--check]
"""

import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TARGET = ROOT / "docs" / "reference.md"


def cell(text):
    return str(text).replace("|", "\\|").replace("\n", " ")


def value(item):
    return f"`{json.dumps(item, ensure_ascii=False)}`"


def describe_type(field):
    if field["type"] == "choice":
        return ", ".join(f"`{option}`" for option in field["options"])
    low, high = field.get("min"), field.get("max")
    text = field["type"].replace("[", "\\[")
    if low is not None and high is not None:
        return f"{text}, {low:g} to {high:g}"
    if low is not None:
        return f"{text}, at least {low:g}"
    return f"{text}, at most {high:g}" if high is not None else text


def structure(lines, name, layout, level="###"):
    lines += [f"{level} `{name}`", "", layout["doc"], ""]
    fields = layout.get("fields", {})
    if not fields:
        return
    lines += ["| Field | Type | Default | Meaning |", "|---|---|---|---|"]
    for field_name, field in fields.items():
        default = "required" if field.get("required") else value(field.get("default"))
        lines.append(f"| `{field_name}` | {describe_type(field)} | {default} | {cell(field['doc'])} |")
    lines.append("")


def table(lines, title, items):
    lines += [f"| {title} | Meaning |", "|---|---|"]
    lines += [f"| `{cell(name)}` | {cell(text)} |" for name, text in items.items()]
    lines.append("")


def render(schema):
    scripting = schema["scripting"]
    lines = ["# Reference", "",
             "Written by `scripts/reference.py` from `kiln schema`. Do not edit. For how to use all "
             "of this, see [building-games.md](building-games.md).", ""]
    lines += ["## Commands", "",
              "Every command accepts `--project <folder>`, which is the current folder by default, "
              "and `--json`.", ""]
    for name, command in schema["commands"].items():
        lines += [f"### `kiln {name}`", "", f"`{command['usage']}`", "", command["doc"] + ".", ""]
        if "commands" in command:
            table(lines, "Command to a running game", command["commands"])
    lines += ["## Components", ""]
    for name, layout in schema["components"].items():
        structure(lines, name, layout)
    lines += ["## Files", ""]
    for name, layout in schema["formats"].items():
        structure(lines, name, layout)
    lines += ["## Scripts", "", scripting["doc"] + ".", ""]
    table(lines, "Function that a script can have", scripting["callbacks"])
    table(lines, "Value", scripting["values"])
    table(lines, "Function to call", scripting["functions"])
    lines += [f"Libraries: {scripting['libraries']}.", "", "## Tests", "",
              scripting["tests"]["doc"] + ".", ""]
    table(lines, "Function", scripting["tests"]["functions"])
    lines += ["## Keys and axes", "",
              "Keys: " + ", ".join(f"`{key}`" for key in scripting["keys"] if not key.startswith("pad"))
              + ".", "",
              "Gamepads 1 to 4: " + ", ".join(f"`{key}`" for key in scripting["keys"] + scripting["axes"]
                                              if key.startswith("pad1")) + ".", "",
              "The mouse wheel is the axis `wheel`."]
    return "\n".join(lines) + "\n"


def main():
    arguments = [argument for argument in sys.argv[1:] if argument != "--check"]
    program = arguments[0] if arguments else ROOT / "build" / "local" / "kiln"
    schema = subprocess.run([program, "schema"], check=True, capture_output=True, encoding="utf-8")
    text = render(json.loads(schema.stdout))
    if "--check" not in sys.argv:
        TARGET.write_text(text, encoding="utf-8", newline="\n")
    elif not TARGET.exists() or TARGET.read_text(encoding="utf-8") != text:
        print("docs/reference.md is out of date. Run scripts/build, then scripts/reference.py")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

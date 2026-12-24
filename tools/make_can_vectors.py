# SYNWAVE-FIRMWARE - writes tests/can_vectors.hpp from the shared frames of SYNWAVE-CORE.
# Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
"""python tools/make_can_vectors.py <SYNWAVE-CORE> [--check]"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

TARGET = Path(__file__).resolve().parent.parent / "tests" / "can_vectors.hpp"


def render(core: Path) -> str:
    catalog = json.loads((core / "schemas" / "catalog" / "can.json").read_text(encoding="utf-8"))
    cases = json.loads((core / "schemas" / "catalog" / "can-cases.json").read_text(encoding="utf-8"))
    layouts = {message["name"]: message["fields"] for message in catalog["messages"]}

    def data(text: str) -> str:
        return "{" + ", ".join(f"0x{byte:02x}" for byte in bytes.fromhex(text)) + "}"

    lines = [
        "// Written by tools/make_can_vectors.py from schemas/catalog/can-cases.json of SYNWAVE-CORE - do not edit.",
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "namespace can_vectors {",
        "",
        "struct Frame {",
        "    const char* message;",
        "    std::uint8_t address;",
        "    std::uint16_t id;",
        "    std::uint8_t data[8];",
        "    std::int64_t values[7];  // in the order of the fields",
        "    unsigned count;",
        "};",
        "",
        "inline constexpr Frame kFrames[] = {",
    ]
    for case in cases["frames"]:
        values = [case["fields"][field["name"]] for field in layouts[case["message"]]]
        numbers = ", ".join(f"{value}LL" for value in values)
        lines.append(f'    {{"{case["message"]}", {case["address"]}, 0x{case["id"]}, {data(case["data"])}, {{{numbers}}}, {len(values)}}},')
    lines += ["};", "", "struct Refused {", "    std::uint16_t id;", "    std::uint8_t length;", "    std::uint8_t data[8];",
              "};", "", "inline constexpr Refused kRefused[] = {"]
    for case in cases["refused"]:
        lines.append(f'    {{0x{case["id"]}, {len(case["data"]) // 2}, {data(case["data"])}}},')
    lines += ["};", "", "}  // namespace can_vectors", ""]
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("core", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    text = render(args.core)
    if args.check:
        same = TARGET.is_file() and TARGET.read_text(encoding="utf-8") == text
        print("CAN_VECTORS=PASS" if same else "CAN_VECTORS=FAIL out of date")
        return 0 if same else 1
    TARGET.write_text(text, encoding="utf-8", newline="\n")
    print("CAN_VECTORS=WRITTEN")
    return 0


if __name__ == "__main__":
    sys.exit(main())

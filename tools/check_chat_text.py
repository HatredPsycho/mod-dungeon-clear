#!/usr/bin/env python3
# Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3.
#
# Chat text guard: the bots' lines are written in English in the code and looked
# up by that text in Util/DcChatText.h when they are sent. An English line
# reworded without its row would silently go out in English to everyone, so each
# row must still be found in the sources.
#
# Run from anywhere:  python3 tools/check_chat_text.py

import pathlib
import re
import sys

SRC_DIR = pathlib.Path(__file__).resolve().parent.parent / "src"
TABLE = SRC_DIR / "Ai/Dungeon/DungeonClear/Util/DcChatText.h"

# Lines the code puts together from pieces: what to look for instead.
PIECES = {
    "Dungeon clear enabled. Heading to {}.": ["Dungeon clear enabled", ". Heading to "],
    "Dungeon clear enabled \u2014 {}. Heading to {}.": ["Dungeon clear enabled", ". Heading to "],
    "Dungeon clear: {}. Next boss: {}. Skipped: {}. Stalled: {}": ["Dungeon clear: ", ". Next boss: ", " Stalled: "],
    "Still waiting: a closed door is blocking the path.": ["Still waiting: ", "a closed door is blocking the path"],
}
PULL = ["Advanced pull ", "enabled", "disabled", "set to dynamic (auto-deciding Leeroy vs pull per pack)",
        " (applies when dungeon clear starts)"]


def main():
    dash = re.compile(r"\\xe2\\x80\\x94", re.IGNORECASE)
    code = ""
    for path in sorted(SRC_DIR.rglob("*")):
        if path.suffix in (".cpp", ".h") and path != TABLE:
            code += path.read_text(encoding="utf-8")
    code = re.sub(r'"\s*\n\s*"', "", dash.sub("\u2014", code))

    rows = re.findall(r'^    \{"((?:[^"\\]|\\.)*)",$', TABLE.read_text(encoding="utf-8"), re.MULTILINE)
    missing = 0
    for row in rows:
        pieces = PULL if row.startswith("Advanced pull ") else PIECES.get(row, row.split("{}"))
        for piece in pieces:
            if piece.strip() and piece not in code:
                print(f"DcChatText.h: nothing says '{piece}' any more (row '{row}')")
                missing += 1
    if not rows:
        print("DcChatText.h: no row found")
        return 1
    print(f"check_chat_text: {len(rows)} rows, {missing} missing")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())

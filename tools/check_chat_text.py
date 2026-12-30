#!/usr/bin/env python3
# Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3.
#
# Chat text guard: the bots' lines are written in English in the code and looked
# up by that text in Util/DcChatText.h when they are sent. An English line
# reworded without its row would silently go out in English to everyone, so each
# row must still be found in the sources. The other way round, a sentence given
# to one of the functions that speak to the player (SPEAKERS) must have its row.
# A sentence put together elsewhere, in a variable, is not seen here.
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
    "|cffff8000[Dungeon Finder]|r Could not fill your group this time ({}) \u2014 you are still queued normally.":
        ["|cffff8000[Dungeon Finder]|r Could not fill your group this time", " \u2014 you are still queued normally."],
    "|cffff8000[Dungeon Finder]|r Could not fill your group this time \u2014 you are still queued normally.":
        ["|cffff8000[Dungeon Finder]|r Could not fill your group this time", " \u2014 you are still queued normally."],
    "no bot can play tank": ["no bot can play ", "tank"],
    "no bot can play healer": ["no bot can play ", "healer"],
    "no bot can play damage": ["no bot can play ", "damage"],
    "Fast pulls: straight into every pack.": ["Fast pulls: straight into every pack"],
    "Fast pulls: straight into every pack (applies when dungeon clear starts).":
        ["Fast pulls: straight into every pack", " (applies when dungeon clear starts)"],
}
PULL = ["Advanced pull ", "enabled", "disabled", "set to dynamic (auto-deciding Leeroy vs pull per pack)",
        " (applies when dungeon clear starts)"]

SPEAKERS = ("SendAddonMessage", "StallDungeonClear", "StallDungeonClearForDoor", "DisableDungeonClear", "DcRefuse")
STRING = re.compile(r'"((?:[^"\\]|\\.)*)"')

# Not a sentence, or one put together from pieces that have their rows.
NOT_TRANSLATED = {"{} [{}]", "Dungeon clear enabled{}. Heading to {}."}
PLURALS = ("Broke combat with {}", "Rescued {} stuck party member")


def arguments(code, start):
    """The arguments of the call whose '(' is at `start`, split at its own commas."""
    out, depth, begin, i = [], 0, start + 1, start
    while i < len(code):
        c = code[i]
        if c == '"':
            i = STRING.match(code, i).end()
            continue
        if c == "'":
            i = code.index("'", i + (2 if code[i + 1] == "\\" else 1) + 1)
        elif c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
            if not depth:
                return out + [code[begin:i]]
        elif c == "," and depth == 1:
            out.append(code[begin:i])
            begin = i + 1
        i += 1
    return out


def sentence(argument):
    """What an argument says, "{}" for each part known only at run time."""
    out, at = "", 0
    for m in STRING.finditer(argument):
        if argument[at:m.start()].strip(" +\n\t"):
            out += "{}"
        out += m.group(1)
        at = m.end()
    if argument[at:].strip(" +\n\t"):
        out += "{}"
    return out


def without_row(code, rows):
    known = [re.compile(".+?".join(re.escape(p) for p in row.split("{}"))) for row in rows]
    unknown = []
    for call in re.finditer(r"\b(?:" + "|".join(SPEAKERS) + r")\(", code):
        given = arguments(code, call.end() - 1)
        if len(given) < 2 or not STRING.search(given[-1] + given[1]):
            continue
        # The sentence is the first argument that holds a literal.
        said = sentence(next(a for a in given[1:] if STRING.search(a)))
        if "SendAddon" in call.group():  # the rest is data for the addon
            if not re.match(r"CHAT(?:\\t|\t)", said):
                continue
            said = re.sub(r"^CHAT(?:\\t|\t)", "", said)
        if said.strip("{}") and said not in NOT_TRANSLATED and not said.startswith(PLURALS) and not any(k.fullmatch(said) for k in known):
            unknown.append(said)
    return unknown


def main():
    dash = re.compile(r"\\xe2\\x80\\x94", re.IGNORECASE)
    code = spoken = ""
    for path in sorted(SRC_DIR.rglob("*")):
        if path.suffix in (".cpp", ".h") and path != TABLE:
            text = path.read_text(encoding="utf-8")
            code += text
            if not {"TestRun", "Lab"} & set(path.parts):  # the bench's reasons are for its records
                spoken += text
    code, spoken = (re.sub(r'"\s*\n\s*"', "", dash.sub("\u2014", text)) for text in (code, spoken))
    spoken = re.sub(r"//[^\n]*", "", spoken)

    rows = re.findall(r'^    \{"((?:[^"\\]|\\.)*)",$', TABLE.read_text(encoding="utf-8"), re.MULTILINE)
    missing = 0
    for row in rows:
        pieces = PULL if row.startswith("Advanced pull ") else PIECES.get(row, row.split("{}"))
        for piece in pieces:
            if piece.strip() and piece not in code:
                print(f"DcChatText.h: nothing says '{piece}' any more (row '{row}')")
                missing += 1
    for line in without_row(spoken, rows):
        print(f"DcChatText.h: no row for '{line}'")
        missing += 1
    if not rows:
        print("DcChatText.h: no row found")
        return 1
    print(f"check_chat_text: {len(rows)} rows, {missing} missing")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())

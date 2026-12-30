#!/usr/bin/env python3
# NaomiStation's game list (src/core/naomi_games.inc): every game Flycast knows (its core/hw/naomi/naomi_roms.cpp), with
# its system (Naomi, Naomi 2, Atomiswave), its media (cartridge or GD-ROM), and its name, maker and year as MAME's
# drivers give them (src/mame/sega/naomi.cpp and dc_atomiswave.cpp).
#
#   python3 tools/make-naomi-games.py third_party/flycast/core/hw/naomi/naomi_roms.cpp naomi.cpp dc_atomiswave.cpp
#
# SPDX-License-Identifier: GPL-3.0-or-later
import re
import sys

BIOSES = {"naomi", "naomigd", "naomi2", "awbios", "hod2bios", "f355dlx", "f355bios", "airlbios", "naomi2gd", "triforce"}


def c_string(token):
    token = token.strip()
    if token in ("nullptr", "NULL", "0"):
        return ""
    m = re.fullmatch(r'"((?:[^"\\]|\\.)*)"', token)
    return m.group(1) if m else None


def without_comments(text):
    """C++ source without its comments: some games have one between their size and their BIOS ("// not populated")"""
    return re.sub(r'"(?:[^"\\\n]|\\.)*"|//[^\n]*|/\*.*?\*/',
                  lambda m: m.group(0) if m.group(0)[0] == '"' else " ", text, flags=re.S)


def flycast_games(path):
    text = open(path, encoding="utf-8", errors="replace").read()
    text = without_comments(text[text.index("const Game Games[]"):])
    # each game opens with: { "name", parent, "description", size, key, bios, CARTTYPE, ROT...
    entry = re.compile(r'\{\s*("[^"]*")\s*,\s*("[^"]*"|nullptr|NULL)\s*,\s*("(?:[^"\\]|\\.)*")\s*,\s*[^,]+,\s*[^,]+,'
                       r'\s*("[^"]*"|nullptr|NULL)\s*,\s*(\w+)\s*,\s*(ROT\d+)')
    games, seen = [], set()
    for m in entry.finditer(text):
        name = c_string(m.group(1))
        if name in seen:
            continue
        seen.add(name)
        # a System SP game's own disc (its CompactFlash card's .chd), named after its ROMs
        body = text[m.end():]
        body = body[:n.start()] if (n := entry.search(body)) else body
        chd = re.search(r'\}\s*,?\s*\}\s*,\s*"([^"]+)"', body)
        games.append({"name": name, "chd": chd.group(1) if chd else "",
                      "parent": c_string(m.group(2)), "desc": c_string(m.group(3)),
                      "bios": c_string(m.group(4)) or "naomi", "cart": m.group(5)})
    return games


def mame_games(paths):
    line = re.compile(r'GAME\s*\(\s*([0-9?]+)\s*,\s*(\w+)\s*,\s*(\w+)\s*,\s*(\w+)\s*,[^,]*,[^,]*,[^,]*,\s*\w+\s*,'
                      r'\s*"((?:[^"\\]|\\.)*)"\s*,\s*"((?:[^"\\]|\\.)*)"')
    games = {}
    for path in paths:
        for m in line.finditer(open(path, encoding="utf-8", errors="replace").read()):
            year = int(m.group(1)) if m.group(1).isdigit() else 0
            games[m.group(2)] = {"year": year, "parent": "" if m.group(3) == "0" else m.group(3), "machine": m.group(4),
                                 "maker": m.group(5), "desc": m.group(6)}
    return games


def split_title(desc):
    """'Capcom Vs. SNK (Rev A) (USA)' -> ('Capcom Vs. SNK', 'Rev A, USA')"""
    m = re.match(r"^(.*?)\s*((?:\([^()]*\)\s*)+)$", desc)
    if not m or not m.group(1):
        return desc, ""
    return m.group(1), ", ".join(re.findall(r"\(([^()]*)\)", m.group(2)))


# not a game to play: a firmware or update disc, a setup or test utility, the satellite or server unit of a linked
# cabinet (Settings > Library > Hide non-games)
NON_GAME = re.compile(r"DIMM FIRM|firmware|Update Disc|\bupdater?\b|\bsetup\b|\btest\b|\bchecker\b|diagnostic|"
                      r"\binstaller\b|\bsatellite\b|\bserver\b", re.I)


# releases of one game that MAME names apart: one game on the shelf, with the first set here as its main one. A set's
# clones come with it. Each set's text is the start of its version's name, in place of its title's.
COMBINED = {
    "Virtua Fighter 4": {"vf4cart": "", "vf4": "Version C"},
    "Club Kart Prize": {"clubkprz": "", "clubkpzb": "Version B"},
    "Shootout Pool Prize": {"shootpl": "", "shootplm": "Version B"},
    "Melty Blood Act Cadenza": {"meltyb": "Version B2", "meltybld": "Ver. A"},
    "Initial D Arcade Stage Ver. 3": {"initdv3e": "", "inidv3cy": "Cycraft Edition"},
    "Club Kart: European Session": {"clubk2k3": "", "clubkcyc": "Club Kart for Cycraft"},
    "Shakatto Tambourine": {"shaktam": "", "shaktamb": "Cho Powerup Chu", "shaktmsp": "Motto Norinori Shinkyoku Tsuika"},
    # (mushikc: 2003 Second for China, whose ROMs are Mushiking II / III / III+'s)
    "Mushiking The King Of Beetles 2003 Second": {"mushike": "", "mushi2k3": "", "mushikc": ""},
}
# the sets of those whose version isn't MAME's own text after the title: vf4's older revisions aren't Version C...
COMBINED_VERSIONS = {
    "vf4b": "Rev B, GDS-0012B", "vf4o": "GDS-0012", "shootpl": "Rev A", "shootplmp": "Version B, prototype",
    "meltybo": "Version B, Japan, GDL-0039", "meltyblo": "Japan, GDL-0028", "mushikc": "2K3 2ND Ver. 1.000-, China",
}


# the sets that aren't MAME's (tools/flycast-ps5.patch adds them to Flycast's list): the set whose maker and year they take
OURS = {"totde": "totd"}
# MAME's sets that Flycast can't start, listed so that the shelf knows (and hides) them: src/core/naomi_games.c says why
NOT_FLYCASTS = [{"name": "f355p", "parent": "", "bios": "f355dlx", "cart": "M2", "chd": "", "desc": ""}]


def combined(rows):
    """The rows with COMBINED's games made one each: its title, its main set as their parent"""
    of = {name: (title, next(iter(sets)), start) for title, sets in COMBINED.items() for name, start in sets.items()}
    names = {row[0] for row in rows}
    if missing := [name for name in [*of, *COMBINED_VERSIONS] if name not in names]:
        sys.exit("not in Flycast's list: " + ", ".join(missing))
    out = []
    for name, parent, title, version, *rest in rows:
        if name in of or parent in of:
            title, main_set, start = of.get(name) or of[parent]
            version = COMBINED_VERSIONS.get(name) or ", ".join(v for v in (start, version) if v)
            parent = "" if name == main_set else main_set
        out.append((name, parent, title, version, *rest))
    return out


def c_quote(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__ or "usage: make-naomi-games.py naomi_roms.cpp <MAME drivers...>")
    flycast = flycast_games(sys.argv[1]) + NOT_FLYCASTS
    mame = mame_games(sys.argv[2:])
    names = {g["name"] for g in flycast}
    out = []
    files = {}  # a set's own parent set (the ROMs it shares) and its BIOS set, as Flycast loads them
    for g in flycast:
        if g["name"] in BIOSES:
            continue
        info = mame.get(g["name"], {})
        title, version = split_title(info.get("desc") or g["desc"])
        info = info or mame.get(OURS.get(g["name"]), {})
        parent = g["parent"] or (info.get("parent", "") if info.get("parent", "") not in BIOSES else "")
        if parent and parent not in names:
            parent = ""
        system = "Atomiswave" if g["cart"] == "AW" or g["bios"] == "awbios" else \
                 "Naomi 2" if g["bios"].startswith("naomi2") or info.get("machine", "").startswith("naomi2") else "Naomi"
        media = "GD-ROM" if g["cart"] == "GD" else "CompactFlash" if g["chd"] else "Cartridge"
        out.append((g["name"], parent, title, version, info.get("maker", ""), info.get("year", 0), system, media))
        files[g["name"]] = (g["parent"], g["bios"])
    # a clone's title is its parent's, so the shelf shows one game
    by_name = {o[0]: o for o in out}
    fixed = []
    for name, parent, title, version, maker, year, system, media in sorted(out):
        if parent in by_name and by_name[parent][2] != title:
            version = ", ".join(v for v in (title if title != by_name[parent][2] else "", version) if v)
            title = by_name[parent][2]
        fixed.append((name, parent, title, version, maker, year, system, media))
    fixed = combined(fixed)
    # the versions of one game are one game on the shelf: every set with its title shares the key of the title's first
    # parent set (MAME keeps some versions as parents of their own: f355 and f355twin, vtennis and vtennisg)
    key_of = {}
    for name, parent, title, *_ in sorted(fixed, key=lambda r: (r[1] != "", r[0])):
        key_of.setdefault(title, parent or name)
    rows = []
    for name, parent, title, version, maker, year, system, media in fixed:
        key = key_of[title]
        if key != (parent or name):
            parent = key  # (another parent set of the same game: its key)
        non_game = 1 if NON_GAME.search(title) or NON_GAME.search(version) else 0
        rom_parent, bios = files[name]
        rows.append(f"    {{{c_quote(name)}, {c_quote(parent)}, {c_quote(title)}, {c_quote(version)}, {c_quote(maker)}, "
                    f"{year}, {c_quote(system)}, {c_quote(media)}, {non_game}, {c_quote(rom_parent)}, {c_quote(bios)}}},")
    sys.stdout.write("/* NaomiStation's game list, made by tools/make-naomi-games.py from Flycast's naomi_roms.cpp and\n"
                     " * MAME's naomi.cpp and dc_atomiswave.cpp: set, parent set, title, version, maker, year, system,\n"
                     " * media, not a game (1: a firmware, update or setup disc, a satellite or server unit), the parent set whose ROMs it\n"
                     " * shares (Flycast's), its BIOS set. */\n" + "\n".join(rows) + "\n")
    print(f"{len(rows)} games ({sum(1 for o in out if o[0] in mame)} with MAME's maker and year)", file=sys.stderr)


if __name__ == "__main__":
    main()

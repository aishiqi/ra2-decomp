#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright 2026 ra2-decomp contributors
"""Writes a skirmish recording (Replays/*.rec) as text, one explained row per record, using the
macOS build's layouts; --names reads type names saved by --fetch-names from a running game."""

import argparse
import json
import os
import struct
import sys

EVENT_SIZE = 111
OPTIONS_SIZE = 184
GAME_OPTIONS_SIZE = 300
SESSION_BLOCK_SIZE = 68
NODE_SIZE = 133
SERIAL_MAX = 23
SCENARIO_NAME_SIZE = 260
FRAMES_PER_SECOND = 62.5

EVENTS = [
    "EMPTY", "POWERON", "POWEROFF", "ALLY", "MEGAMISSION", "MEGAMISSION_F", "IDLE", "SCATTER",
    "DESTRUCT", "DEPLOY", "DETONATE", "PLACE", "OPTIONS", "GAMESPEED", "PRODUCE", "SUSPEND",
    "ABANDON", "PRIMARY", "SPECIAL_PLACE", "EXIT", "ANIMATION", "REPAIR", "SELL", "SELLCELL",
    "SPECIAL", "FRAMESYNC", "MESSAGE", "RESPONSE_TIME", "FRAMEINFO", "SAVEGAME", "ARCHIVE",
    "ADDPLAYER", "TIMING", "PROCESS_TIME", "PAGEUSER", "REMOVEPLAYER", "LATENCYFUDGE",
    "MEGAFRAMEINFO", "PACKETTIMING", "ABOUTTOEXIT", "FALLBACKHOST", "ADDRESSCHANGE",
    "PLANCONNECT", "PLANCOMMIT", "PLANNODEDELETE", "ALLCHEER", "ABANDON_ALL",
]

EVENT_MEANING = {
    "POWERON": "turn a building's power back on",
    "POWEROFF": "turn a building's power off",
    "ALLY": "ally with another house",
    "MEGAMISSION": "give a unit an order (move, attack, guard ...)",
    "MEGAMISSION_F": "give a unit an order in formation",
    "IDLE": "stop: the unit drops its order",
    "SCATTER": "scatter the unit",
    "DESTRUCT": "self-destruct",
    "DEPLOY": "deploy (MCV into a Construction Yard, Siege Chopper, GI sandbags ...)",
    "DETONATE": "detonate (Demolition Truck, Terrorist)",
    "PLACE": "place a finished building on the map",
    "OPTIONS": "open the options menu",
    "GAMESPEED": "change the game speed",
    "PRODUCE": "start building an item on the sidebar",
    "SUSPEND": "put an item on the sidebar on hold",
    "ABANDON": "cancel an item on the sidebar",
    "PRIMARY": "make a factory the primary one",
    "SPECIAL_PLACE": "fire a superweapon or support power at a cell",
    "EXIT": "leave the game",
    "ANIMATION": "play an animation at a place (a beacon or flare)",
    "REPAIR": "repair a building",
    "SELL": "sell a building or unit",
    "SELLCELL": "sell the wall on a cell",
    "SPECIAL": "change special game rules",
    "ABANDON_ALL": "cancel everything on one sidebar tab",
    "ALLCHEER": "make all infantry cheer",
}

MISSIONS = {
    -1: "NONE", 0: "SLEEP", 1: "ATTACK", 2: "MOVE", 3: "QMOVE", 4: "RETREAT", 5: "GUARD",
    6: "STICKY", 7: "ENTER", 8: "CAPTURE", 9: "EATEN", 10: "HARVEST", 11: "GUARD_AREA",
    12: "RETURN", 13: "STOP", 14: "AMBUSH", 15: "HUNT", 16: "UNLOAD", 17: "SABOTAGE",
    18: "CONSTRUCTION", 19: "DECONSTRUCTION", 20: "REPAIR", 21: "RESCUE", 22: "MISSILE",
    23: "HARMLESS", 24: "OPEN", 25: "PATROL", 26: "PARADROP_APPROACH", 27: "PARADROP_OVERFLY",
    28: "WAIT", 29: "ATTACK_MOVE", 30: "SPYPLANE_APPROACH", 31: "SPYPLANE_OVERFLY",
}

RTTI = {
    0: "NONE", 1: "UNIT", 2: "AIRCRAFT", 3: "AIRCRAFTTYPE", 4: "ANIM", 5: "ANIMTYPE",
    6: "BUILDING", 7: "BUILDINGTYPE", 8: "BULLET", 9: "BULLETTYPE", 11: "CELL", 13: "HOUSE",
    14: "HOUSETYPE", 15: "INFANTRY", 16: "INFANTRYTYPE", 20: "OVERLAY", 21: "OVERLAYTYPE",
    32: "SUPERWEAPONTYPE", 36: "TERRAIN", 37: "TERRAINTYPE", 40: "UNITTYPE", 52: "ABSTRACT",
    57: "SUPERWEAPON",
}

TYPE_LISTS = {3: "AircraftTypes", 7: "BuildingTypes", 16: "InfantryTypes", 40: "UnitTypes",
              14: "HouseTypes", 32: "SuperWeaponTypes"}

SIDEBAR_KINDS = {1: "vehicle", 2: "aircraft", 6: "building", 15: "infantry",
                 3: "aircraft", 7: "building", 16: "infantry", 40: "vehicle"}

GAME_TYPES = {0: "GAME_NORMAL", 1: "GAME_MODEM", 2: "GAME_NULL_MODEM", 3: "GAME_IPX",
              4: "GAME_INTERNET", 5: "GAME_SKIRMISH"}

DIFFICULTY = {0: "hard (brutal AI)", 1: "normal (medium AI)", 2: "easy AI"}


class Reader:
    def __init__(self, data):
        self.data = data
        self.pos = 0

    def left(self):
        return len(self.data) - self.pos

    def take(self, size):
        if self.pos + size > len(self.data):
            raise EOFError
        chunk = self.data[self.pos:self.pos + size]
        self.pos += size
        return chunk

    def i32(self):
        return struct.unpack("<i", self.take(4))[0]

    def u32(self):
        return struct.unpack("<I", self.take(4))[0]


def cstr(raw):
    return raw.split(b"\0", 1)[0].decode("latin-1")


def wstr(raw):
    text = raw.decode("utf-16-le", "replace")
    return text.split("\0", 1)[0]


class Names:
    def __init__(self, table, houses):
        self.table = table or {}
        self.houses = houses

    def type_name(self, rtti, index):
        names = self.table.get(TYPE_LISTS.get(rtti, ""), [])
        if 0 <= index < len(names) and names[index]:
            return names[index].strip('"')
        return None

    def house(self, index):
        if 0 <= index < len(self.houses):
            return "house %d (%s)" % (index, self.houses[index])
        return "house %d" % index


def target(value, names):
    """A TargetClass encoded as RTTI << 24 | ID, or (id, rtti) from an xTargetClass."""
    if isinstance(value, tuple):
        ident, rtti = value
    else:
        if value == -1:
            return "nothing"
        rtti, ident = (value >> 24) & 0xFF, value & 0xFFFFFF
    if rtti == 0:
        return "nothing"
    if rtti == 11:
        return "cell (%d, %d)" % (ident % 1000, ident // 1000)
    if rtti == 52:
        return "object #%d" % ident
    name = names.type_name(rtti, ident)
    kind = RTTI.get(rtti, "RTTI %d" % rtti).lower()
    return "%s %d%s" % (kind, ident, " (%s)" % name if name else "")


def x_target(raw, offset):
    ident, rtti = struct.unpack_from("<iB", raw, offset)
    return (ident, rtti)


def x_cell(raw, offset):
    x, y = struct.unpack_from("<hh", raw, offset)
    return "cell (%d, %d)" % (x, y)


def describe_event(raw, names):
    kind, flags, house, frame = struct.unpack_from("<BBbi", raw, 0)
    data = raw[7:]
    name = EVENTS[kind] if kind < len(EVENTS) else "EVENT_%d" % kind
    who = names.house(house)
    detail = ""
    if name == "MEGAMISSION":
        whom = x_target(data, 0)
        mission = struct.unpack_from("<b", data, 5)[0]
        tgt, dest, follow = x_target(data, 7), x_target(data, 12), x_target(data, 17)
        detail = "%s: %s" % (target(whom, names), MISSIONS.get(mission, mission))
        if tgt[1]:
            detail += ", target %s" % target(tgt, names)
        if dest[1]:
            detail += ", destination %s" % target(dest, names)
        if follow[1]:
            detail += ", follow %s" % target(follow, names)
    elif name == "MEGAMISSION_F":
        whom = x_target(data, 0)
        mission = data[5]
        tgt, dest = x_target(data, 6), x_target(data, 11)
        detail = "%s: %s, target %s, destination %s" % (
            target(whom, names), MISSIONS.get(mission, mission), target(tgt, names), target(dest, names))
    elif name in ("IDLE", "SCATTER", "DESTRUCT", "DEPLOY", "DETONATE", "PRIMARY", "REPAIR",
                  "SELL", "POWERON", "POWEROFF", "ALLY"):
        detail = target(x_target(data, 0), names)
    elif name in ("PRODUCE", "SUSPEND", "ABANDON", "ABANDON_ALL"):
        rtti, index, naval = struct.unpack_from("<iii", data, 0)
        item = names.type_name({1: 40, 2: 3, 6: 7, 15: 16}.get(rtti, rtti), index)
        detail = "%s %d%s%s" % (SIDEBAR_KINDS.get(rtti, RTTI.get(rtti, rtti)), index,
                                " (%s)" % item if item else "", ", naval" if naval else "")
    elif name == "PLACE":
        rtti, index, naval = struct.unpack_from("<iii", data, 0)
        item = names.type_name({6: 7}.get(rtti, rtti), index)
        detail = "%s %d%s at %s" % (SIDEBAR_KINDS.get(rtti, RTTI.get(rtti, rtti)), index,
                                    " (%s)" % item if item else "", x_cell(data, 12))
    elif name == "SPECIAL_PLACE":
        index = struct.unpack_from("<i", data, 0)[0]
        item = names.type_name(32, index)
        detail = "superweapon %d%s at %s" % (index, " (%s)" % item if item else "", x_cell(data, 4))
    elif name == "SELLCELL":
        detail = x_cell(data, 0)
    elif name == "GAMESPEED":
        detail = "speed setting %d" % struct.unpack_from("<i", data, 0)[0]
    elif name == "ANIMATION":
        anim, owner = struct.unpack_from("<ii", data, 0)
        detail = "animation %d owned by %s" % (anim, names.house(owner))
    else:
        detail = "data " + data[:16].hex(" ")
    meaning = EVENT_MEANING.get(name, "")
    return frame, name, who, detail, meaning


def fetch_names(port):
    here = os.path.dirname(os.path.abspath(__file__))
    sys.path.insert(0, here)
    import inspect_backend
    insp = inspect_backend.Inspector(port)
    out = {}
    for list_name in list(TYPE_LISTS.values()) + ["Houses"]:
        base, count, element = insp.vector_info(insp.global_node(list_name))
        names = []
        for i in range(count):
            pointer = insp.mem.u64(base + 8 * i)
            names.append(insp.object_summary(pointer, element.GetPointeeType()) if pointer else "")
        out[list_name] = names
    return out


def dump(path, names_table, out):
    data = open(path, "rb").read()
    r = Reader(data)
    w = out.write

    w("Recording %s, %d bytes\n" % (path, len(data)))
    w("Each row is one record in file order; text after # explains it. Frames run at about %g a\n"
      "second at the recorded speed. Objects are named by the game's unique object number.\n\n"
      % FRAMES_PER_SECOND)

    w("== Header, written by the game's Save_Recording_Values ==\n")
    build_level = r.i32()
    w("%-8d BuildLevel = %d    # highest tech level the scenario allows\n" % (r.pos - 4, build_level))
    seed = r.u32()
    w("%-8d Seed = 0x%08x    # random number seed: the whole game replays from it\n" % (r.pos - 4, seed))
    scenario = r.i32()
    w("%-8d Scenario = %d    # campaign scenario number (unused in skirmish)\n" % (r.pos - 4, scenario))
    scen_name = cstr(r.take(SCENARIO_NAME_SIZE))
    w("%-8d ScenarioName = %s    # the map file\n" % (r.pos - SCENARIO_NAME_SIZE, scen_name))
    extra = r.i32()
    w("%-8d DAT_00A8EC90 = %d    # a global the game saves with the scenario values\n" % (r.pos - 4, extra))
    special = r.take(4)
    w("%-8d Special = %s    # special rule flags (SpecialClass bitfield)\n" % (r.pos - 4, special.hex(" ")))
    options = r.take(OPTIONS_SIZE)
    speed, difficulty, camp, scroll_method, scroll_rate = struct.unpack_from("<iiiii", options, 0)
    width, height = struct.unpack_from("<ii", options, 36)
    sound, voice, music = struct.unpack_from("<fff", options, 56)
    w("%-8d Options (%d bytes)    # the player's settings when the game started:\n" % (r.pos - OPTIONS_SIZE, OPTIONS_SIZE))
    w("           GameSpeed = %d    # 0 fastest .. 6 slowest; it also paces animations, so the\n"
      "                               replay keeps it\n" % speed)
    w("           Difficulty = %d, CampDifficulty = %d    # campaign difficulty settings\n" % (difficulty, camp))
    w("           ScrollRate = %d, ScreenWidth x Height = %d x %d\n" % (scroll_rate, width, height))
    w("           Sound / voice / music volume = %.2f / %.2f / %.2f\n\n" % (sound, voice, music))

    countries = [n.strip('"') for n in (names_table or {}).get("HouseTypes", [])]

    def country_name(index):
        if index == -2:
            return "random"
        if 0 <= index < len(countries):
            return "%d (%s)" % (index, countries[index])
        return str(index)

    def start_name(index):
        return "random" if index < 0 else "position %d" % (index + 1)

    w("== Skirmish setup, added by the macOS port so the game can be rebuilt ==\n")
    magic = r.take(8)
    if magic != b"RA2SETUP":
        w("(no setup block: this is not a skirmish recording from the macOS build)\n")
        return
    version = r.i32()
    w("%-8d Magic = RA2SETUP, version %d    # marks the port's setup block\n" % (r.pos - 12, version))
    game_type = r.i32()
    w("%-8d Session.Type = %s    # kind of game\n" % (r.pos - 4, GAME_TYPES.get(game_type, game_type)))
    go = r.take(GAME_OPTIONS_SIZE)
    mode, scen_index = struct.unpack_from("<ii", go, 0)
    credits = struct.unpack_from("<i", go, 12)[0]
    bridges, crates, short_game, superweapons, build_off_ally = struct.unpack_from("<?????", go, 16)
    gspeed = struct.unpack_from("<i", go, 24)[0]
    units, ai_players, ai_diff = struct.unpack_from("<iii", go, 32)
    ai = [struct.unpack_from("<8i", go, 44 + 32 * k) for k in range(5)]
    fog, mcv = struct.unpack_from("<??", go, 207)
    description = wstr(go[210:300])
    w("%-8d Session.Options (%d bytes)    # the skirmish screen's settings:\n" % (r.pos - GAME_OPTIONS_SIZE, GAME_OPTIONS_SIZE))
    w("           Map = %s (scenario index %d, game mode %d)\n" % (description, scen_index, mode))
    w("           Credits = %d, UnitCount = %d, GameSpeed = %d\n" % (credits, units, gspeed))
    w("           Bridges destroyable = %s, crates = %s, short game = %s, superweapons = %s,\n"
      "           build off ally = %s, MCV repacks = %s, fog of war = %s\n"
      % (bridges, crates, short_game, superweapons, build_off_ally, mcv, fog))
    w("           AI players = %d\n" % ai_players)
    for slot in range(8):
        if ai[1][slot] == -1 and ai[2][slot] == -1:
            continue
        w("           AI slot %d: difficulty %s, country %s, colour %d, start %s, team %d\n"
          % (slot, DIFFICULTY.get(ai[0][slot], ai[0][slot]), country_name(ai[1][slot]), ai[2][slot],
             start_name(ai[3][slot]), ai[4][slot]))
    block = r.take(SESSION_BLOCK_SIZE)
    handle = cstr(block[:20])
    color, start, team, house = struct.unpack_from("<i", block, 24)[0], struct.unpack_from("<i", block, 28)[0], \
        struct.unpack_from("<i", block, 36)[0], struct.unpack_from("<i", block, 44)[0]
    w("%-8d Session player fields    # your handle %r, colour %d, start %s, team %d, country %s\n"
      % (r.pos - SESSION_BLOCK_SIZE, handle, color, start_name(start), team, country_name(house)))
    count = r.i32()
    w("%-8d Players = %d    # human players; each entry below is one NodeNameType\n" % (r.pos - 4, count))
    for i in range(count):
        node = r.take(NODE_SIZE)
        name = wstr(node[:40])
        country, _, colour, _, start = struct.unpack_from("<iiiii", node, 52 + SERIAL_MAX)
        w("%-8d   player %d: %s, country %s, colour %d, start %s\n"
          % (r.pos - NODE_SIZE, i, name, country_name(country), colour, start_name(start)))
    w("\n")

    houses = [h.strip('"') for h in names_table.get("Houses", [])] if names_table else []
    houses = houses or ["you", "computer", "neutral", "special"]
    names = Names(names_table, houses)

    w("== Frames ==\n")
    w("Per frame the game writes: camera (tactical pixel position), the selected objects, a team\n"
      "event, then (from frame 1) the frame's player orders. Runs of frames that change nothing\n"
      "are merged into one row.\n\n")

    frame = 0
    run = None
    orders = 0

    def flush():
        if run is None:
            return
        first, last, camera, selection = run
        span = "F %d" % first if first == last else "F %d-%d" % (first, last)
        sel = ", ".join(selection) if selection else "nothing"
        when = "%.1f s" % (first / FRAMES_PER_SECOND)
        if first != last:
            when += " to %.1f s" % (last / FRAMES_PER_SECOND)
        w("%-14s camera (%d, %d)  selected: %s    # %s\n" % (span, camera[0], camera[1], sel, when))

    while r.left() > 0:
        try:
            x, y = struct.unpack("<ii", r.take(8))
            count = r.i32()
            r.u32()
            selection = [target(r.i32(), names) for _ in range(count)]
            team_event, team_number = r.i32(), r.i32()
            events = []
            if frame > 0:
                n = r.i32()
                events = [r.take(EVENT_SIZE) for _ in range(n)]
        except EOFError:
            flush()
            w("(file ends in the middle of frame %d: the game was closed while recording)\n" % frame)
            break

        key = ((x, y), selection)
        if run is not None and not events and team_event == 0 and (run[2], run[3]) == key:
            run[1] = frame
        else:
            flush()
            run = [frame, frame, (x, y), selection]
        if team_event or team_number:
            flush()
            run = None
            w("F %-12d team event %d, team %d    # a team was selected with Ctrl+number or number\n"
              % (frame, team_event, team_number))
        if events:
            flush()
            run = None
            for raw in events:
                ev_frame, name, who, detail, meaning = describe_event(raw, names)
                orders += 1
                w("F %-12d ORDER %s by %s: %s    # %s\n" % (frame, name, who, detail, meaning))
        frame += 1
    else:
        flush()

    w("\n%d frames (about %.0f seconds of play), %d player orders.\n" % (frame, frame / FRAMES_PER_SECOND, orders))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("recording")
    parser.add_argument("-o", "--output", help="text file to write (default: next to the recording)")
    parser.add_argument("--names", help="JSON of type names from --fetch-names")
    parser.add_argument("--fetch-names", metavar="JSON",
                        help="read type names from a running game (RA2_INSPECT=1) into this file and exit")
    args = parser.parse_args()
    if args.fetch_names:
        json.dump(fetch_names(5577), open(args.fetch_names, "w"))
        return
    names = json.load(open(args.names)) if args.names else None
    output = args.output or os.path.splitext(args.recording)[0] + ".txt"
    with open(output, "w") as out:
        dump(args.recording, names, out)
    print(output)


if __name__ == "__main__":
    main()

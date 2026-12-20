# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright 2026 ra2-decomp contributors

"""The preview panel's content for one row: a cameo picture and a list of key facts.

Labels are keys that inspector.py translates; values are plain text from the game's memory.
"""

import base64
import re
import struct
import zlib

import lldb

from inspect_backend import Node, canonical, type_class, is_record


# ---- paths through fields ----------------------------------------------------------------------

STEP_RE = re.compile(r"(->|\.)?([A-Za-z_][A-Za-z0-9_]*)(\[(\d+)\])?")


def walk(insp, node, path):
    """Follows "Field->Field.Field[2]" from node; "->" dereferences to the most-derived class."""
    for match in STEP_RE.finditer(path):
        arrow, name, _, index = match.groups()
        if arrow == "->" or (arrow is None and type_class(node.type) == lldb.eTypeClassPointer):
            node = deref(insp, node)
            if node is None:
                return None
        hit = insp.find_field(node.type, name)
        if hit is None:
            return None
        node = Node(name, hit[1], node.address + hit[0])
        if index is not None:
            if type_class(node.type) != lldb.eTypeClassArray:
                return None
            element = canonical(node.type).GetArrayElementType()
            node = Node(name, element, node.address + int(index) * element.GetByteSize())
    return node


def deref(insp, node):
    if type_class(node.type) not in (lldb.eTypeClassPointer, lldb.eTypeClassReference):
        return node
    target = insp.mem.u64(node.address)
    if not target:
        return None
    pointee = canonical(node.type).GetPointeeType()
    address, dyn = insp.dynamic(target, pointee)
    return Node(node.name, dyn, address)


def text(insp, node, path):
    found = walk(insp, node, path)
    if found is None:
        return None
    value = insp.value(found)
    return value if value not in (None, "") else None


def number(insp, node, path, fmt="<i"):
    found = walk(insp, node, path)
    if found is None:
        return None
    data = insp.mem.read(found.address, struct.calcsize(fmt))
    return None if data is None else struct.unpack(fmt, data)[0]


def derives(t, name):
    t = canonical(t)
    if t.GetName() == name:
        return True
    return any(derives(t.GetDirectBaseClassAtIndex(i).GetType(), name)
               for i in range(t.GetNumberOfDirectBaseClasses()))


def unquote(value):
    """The string inside a value such as 0x123 "HTNK", or None."""
    if value is None:
        return None
    match = re.search(r'L?"([^"]*)"', value)
    return match.group(1) if match else None


# ---- cameo pictures ----------------------------------------------------------------------------

def png(width, height, rgba):
    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)
    raw = b"".join(b"\0" + rgba[y * width * 4:(y + 1) * width * 4] for y in range(height))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def palette(insp, drawer_name):
    """The 256 RGB colours a ConvertClass maps palette indices to, at normal brightness."""
    drawer = insp.global_node(drawer_name)
    if drawer is None:
        return None
    convert = deref(insp, drawer)
    if convert is None:
        return None
    table = walk(insp, convert, "Translator")
    target = insp.mem.u64(table.address) if table else None
    data = insp.mem.read(target, 512) if target else None
    if data is None:
        return None
    colours = []
    for pixel in struct.unpack("<256H", data):
        r, g, b = (pixel >> 11) & 31, (pixel >> 5) & 63, pixel & 31
        colours.append(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)))
    return colours


def rgba_png(width, height, indices, colours):
    rgba = bytearray(width * height * 4)
    for i, index in enumerate(indices):
        if index:
            r, g, b = colours[index]
            rgba[i * 4:i * 4 + 4] = bytes((r, g, b, 255))
    return base64.b64encode(png(width, height, bytes(rgba))).decode()


def shape_frame(blob, colours, frame=0):
    """Frame of a Tiberian Sun format SHP file as an RGBA PNG, with palette index 0 clear."""
    if blob is None or len(blob) < 8:
        return None
    zero, width, height, count = struct.unpack_from("<4H", blob)
    if zero != 0 or not (0 < width <= 512 and 0 < height <= 512) or frame >= count:
        return None
    if len(blob) < 8 + (frame + 1) * 24:
        return None
    fx, fy, fw, fh, flags, _, _, offset = struct.unpack_from("<4HI4sII", blob, 8 + frame * 24)
    if fw == 0 or fh == 0 or fx + fw > width or fy + fh > height:
        return None
    pixels = bytearray(width * height)
    if flags & 2:
        cursor = offset
        for row in range(fh):
            if cursor + 2 > len(blob):
                return None
            length = struct.unpack_from("<H", blob, cursor)[0]
            line = blob[cursor + 2:cursor + max(2, length)]
            cursor += max(2, length)
            x, i = 0, 0
            while i < len(line) and x < fw:
                value = line[i]
                i += 1
                if value == 0 and (flags & 1):
                    x += line[i] if i < len(line) else 0
                    i += 1
                else:
                    pixels[(fy + row) * width + fx + x] = value
                    x += 1
    else:
        data = blob[offset:offset + fw * fh]
        if len(data) < fw * fh:
            return None
        for row in range(fh):
            start = (fy + row) * width + fx
            pixels[start:start + fw] = data[row * fw:(row + 1) * fw]
    return rgba_png(width, height, pixels, colours)


FILE_CACHE = {}


def game_file(insp, name):
    if name not in FILE_CACHE:
        FILE_CACHE[name] = insp.mem.main_thread("FILE " + name)
    return FILE_CACHE[name]


def shape_blob(insp, address):
    """The SHP file bytes behind a shape pointer, which may be a lazily loaded SHPReference."""
    header = insp.mem.read(address, 8)
    if header is None:
        return None
    flags = struct.unpack_from("<h", header)[0]
    if flags == -1:
        loaded = insp.mem.read(address + 24, 1)
        data = insp.mem.u64(address + 16)
        if loaded == b"\1" and data:
            return shape_blob(insp, data)
        name_address = insp.mem.u64(address + 8)
        name = insp.mem.read(name_address, 64) if name_address else None
        if not name:
            return None
        return game_file(insp, name.split(b"\0", 1)[0].decode("latin-1"))
    size = 64 * 1024
    while size >= 1024:
        blob = insp.mem.read(address, size)
        if blob is not None:
            return blob
        size //= 2
    return None


def cameo(insp, type_node):
    if type_node is None:
        return None
    colours = palette(insp, "CameoDrawer")
    if colours is None:
        return None
    for field in ("CameoData", "AltCameoData"):
        found = walk(insp, type_node, field)
        address = insp.mem.u64(found.address) if found else None
        if address:
            picture = shape_frame(shape_blob(insp, address), colours)
            if picture:
                return picture
    return None


def live_view(insp, obj, size=128):
    """The object's surroundings cropped from the tactical view, or None when it is off screen."""
    x, y, z = (number(insp, obj, "Position.%s" % axis) for axis in ("X", "Y", "Z"))
    if x is None or y is None:
        return None
    reply = insp.mem.main_thread("VIEW %d %d %d %d %d" % (x, y, z or 0, size, size))
    if reply is None or len(reply) < 8:
        return None
    width, height = struct.unpack_from("<ii", reply)
    pixels = struct.unpack_from("<%dH" % (width * height), reply, 8)
    table = rgb565_table()
    rgba = b"".join(map(table.__getitem__, pixels))
    return base64.b64encode(png(width, height, rgba)).decode()


RGB565 = []


def rgb565_table():
    """RGBA bytes for every RGB565 value."""
    if not RGB565:
        for pixel in range(65536):
            r, g, b = (pixel >> 11) & 31, (pixel >> 5) & 63, pixel & 31
            RGB565.append(bytes(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2), 255)))
    return RGB565


# ---- facts per kind of row ---------------------------------------------------------------------

def add(facts, key, value, raw=None):
    if value is not None and value != "":
        facts.append({"key": key, "value": str(value), "id": raw})


def cells(leptons):
    return "%.1f" % (leptons / 256.0)


def type_facts(insp, t, facts):
    ident = unquote(text(insp, t, "IniName"))
    add(facts, "id", ident, ident)
    add(facts, "ui_name", unquote(text(insp, t, "UIName")))
    add(facts, "cost", number(insp, t, "Cost"))
    add(facts, "max_strength", number(insp, t, "MaxStrength"))
    add(facts, "armor", text(insp, t, "Armor"))
    add(facts, "speed", number(insp, t, "Speed"))
    add(facts, "sight", number(insp, t, "SightRange"))
    add(facts, "tech_level", number(insp, t, "TechLevel"))
    add(facts, "passengers", number(insp, t, "MaxPassengers"))
    for slot, key in ((0, "primary"), (1, "secondary")):
        weapon = walk(insp, t, "Weapons[%d].Weapon" % slot)
        weapon_node = deref(insp, weapon) if weapon else None
        if weapon_node is None:
            continue
        name = unquote(text(insp, weapon_node, "IniName"))
        damage = number(insp, weapon_node, "Attack")
        reach = number(insp, weapon_node, "Range")
        detail = name or "?"
        if damage is not None:
            detail += "  dmg %d" % damage
        if reach is not None:
            detail += "  range %s" % cells(reach)
        add(facts, key, detail, name)
    add(facts, "voxel", text(insp, t, "IsVoxel"))


def techno_facts(insp, obj, facts):
    type_node = deref(insp, walk(insp, obj, "Class")) if walk(insp, obj, "Class") else None
    ident = unquote(text(insp, type_node, "IniName")) if type_node else None
    add(facts, "kind", canonical(obj.type).GetName())
    add(facts, "id", ident, ident)
    if type_node is not None:
        add(facts, "ui_name", unquote(text(insp, type_node, "UIName")))
    owner = text(insp, obj, "House->Class->IniName")
    add(facts, "owner", unquote(owner), unquote(owner))
    strength = number(insp, obj, "Strength")
    maximum = number(insp, type_node, "MaxStrength") if type_node else None
    if strength is not None:
        add(facts, "health", "%d / %d  (%d%%)" % (strength, maximum, strength * 100 // maximum)
            if maximum else strength)
    x, y, z = (number(insp, obj, "Position.%s" % axis) for axis in ("X", "Y", "Z"))
    if x is not None and y is not None:
        add(facts, "position", "%d, %d, %d" % (x, y, z or 0))
        add(facts, "cell", "%d, %d" % (x // 256, y // 256))
    add(facts, "mission", text(insp, obj, "CurrentMission"))
    experience = number(insp, obj, "Veterancy.Experience", "<f")
    if experience is not None:
        rank = "elite" if experience >= 2.0 else "veteran" if experience >= 1.0 else "rookie"
        add(facts, "veterancy", "%.2f" % experience, rank)
    add(facts, "selected", text(insp, obj, "IsSelected"))
    add(facts, "in_limbo", text(insp, obj, "IsInLimbo"))
    target = text(insp, obj, "TarCom")
    if target and target != "nullptr":
        add(facts, "target", target)
    add(facts, "ammo", number(insp, obj, "Ammo"))
    speed = number(insp, obj, "Speed", "<d")
    if speed is not None:
        add(facts, "speed_factor", "%.2f" % speed)
    add(facts, "group", number(insp, obj, "Group"))
    add(facts, "doing", text(insp, obj, "Doing"))
    add(facts, "bstate", text(insp, obj, "BState"))
    controller = text(insp, obj, "MindControlledBy")
    if controller and controller != "nullptr":
        add(facts, "mind_controlled_by", controller)
    return type_node


def house_facts(insp, house, facts):
    country = unquote(text(insp, house, "Class->IniName"))
    add(facts, "country", country, country)
    add(facts, "name", unquote(text(insp, house, "IniName")))
    add(facts, "human", text(insp, house, "IsHuman"))
    add(facts, "credits", number(insp, house, "Credits"))
    power, drain = number(insp, house, "Power"), number(insp, house, "Drain")
    if power is not None:
        add(facts, "power", "%d / %d" % (power, drain or 0))
    for field, key in (("Buildings", "buildings"), ("ConYards", "conyards")):
        found = walk(insp, house, field)
        if found is not None:
            info = insp.vector_info(found)
            if info:
                add(facts, key, info[1])
    add(facts, "defeated", text(insp, house, "IsDefeated"))


def weapon_facts(insp, weapon, facts):
    ident = unquote(text(insp, weapon, "IniName"))
    add(facts, "id", ident, ident)
    add(facts, "damage", number(insp, weapon, "Attack"))
    add(facts, "rof", number(insp, weapon, "ROF"))
    reach = number(insp, weapon, "Range")
    if reach is not None:
        add(facts, "range", cells(reach))
    warhead = unquote(text(insp, weapon, "WarheadPtr->IniName"))
    add(facts, "warhead", warhead, warhead)
    bullet = unquote(text(insp, weapon, "Bullet->IniName"))
    add(facts, "projectile", bullet, bullet)


def all_fields(insp, node, limit=800):
    """Every field of a record and of its bases, most-derived class last, with display values."""
    out = []

    def visit(record):
        for child in insp.record_children(record):
            if len(out) >= limit:
                return
            if child.name.startswith("<"):
                visit(child)
                continue
            try:
                value = insp.value(child)
            except Exception as error:
                value = "<error: %s>" % error
            out.append({"name": child.name, "value": value})

    visit(node)
    return out


def details(insp, node):
    """The subject's title, kind, picture and facts for the preview panel."""
    if node is None or node.group is not None:
        return {"title": node.name if node else "", "facts": []}
    subject = node
    if type_class(node.type) in (lldb.eTypeClassPointer, lldb.eTypeClassReference):
        subject = deref(insp, node)
        if subject is None:
            return {"title": node.name, "facts": [{"key": "value", "value": "nullptr", "id": None}]}
    elif is_record(node.type):
        address, dyn = insp.dynamic(node.address, node.type)
        if derives(dyn, canonical(node.type).GetName()):
            subject = Node(node.name, dyn, address)
    facts = []
    picture = None
    t = subject.type
    if not is_record(t):
        add(facts, "value", insp.value(subject))
        return {"title": node.name, "kind": t.GetName(), "facts": facts}
    view = None
    if derives(t, "TechnoClass"):
        type_node = techno_facts(insp, subject, facts)
        picture = cameo(insp, type_node)
        if not text(insp, subject, "IsInLimbo") == "true":
            view = live_view(insp, subject)
    elif derives(t, "TechnoTypeClass"):
        type_facts(insp, subject, facts)
        picture = cameo(insp, subject)
    elif derives(t, "HouseClass"):
        house_facts(insp, subject, facts)
    elif derives(t, "WeaponTypeClass"):
        weapon_facts(insp, subject, facts)
    elif derives(t, "AbstractTypeClass"):
        ident = unquote(text(insp, subject, "IniName"))
        add(facts, "id", ident, ident)
        add(facts, "ui_name", unquote(text(insp, subject, "UIName")))
    return {"title": node.name, "kind": canonical(t).GetName(), "address": "0x%x" % subject.address,
            "image": picture, "view": view, "facts": facts, "fields": all_fields(insp, subject)}

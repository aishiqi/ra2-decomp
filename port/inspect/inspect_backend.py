#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright 2026 ra2-decomp contributors

"""Reads a running macOS gamemd (started with RA2_INSPECT=1) through its debug information.

The game serves raw memory over 127.0.0.1; LLDB's Python module lays out every global, object and
field from the build's DWARF. inspector.py runs this as its backend (--serve, JSON lines on stdin
and stdout); on its own it prints a subtree:

    python3 port/inspect/inspect_backend.py --print Units/[0] --depth 2
"""

import argparse
import json
import os
import re
import socket
import struct
import subprocess
import sys

try:
    import lldb
except ImportError:
    # LLDB's module only loads in the Python it was built for: Xcode's.
    if os.environ.get("RA2_INSPECT_REEXEC"):
        sys.exit("inspect_backend: cannot import lldb; install Xcode (not only the Command Line Tools)")
    path = subprocess.run(["xcrun", "lldb", "-P"], capture_output=True, text=True).stdout.strip()
    env = dict(os.environ, PYTHONPATH=path, RA2_INSPECT_REEXEC="1")
    os.execve("/usr/bin/xcrun", ["xcrun", "python3"] + sys.argv, env)

PAGE = 4096
MAX_CHILDREN = 100          # elements shown per group before splitting into ranges
MAX_STRING = 256


class Memory:
    """Reads the game's memory over the inspect socket, caching whole pages until clear()."""

    def __init__(self, port):
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=5)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.file = self.sock.makefile("rb")
        self.pages = {}
        self.sock.sendall(b"INFO\n")
        fields = dict(kv.split("=", 1) for kv in self.file.readline().decode().split(" ", 3))
        self.slide = int(fields["slide"], 16)
        self.uuid = fields["uuid"]
        self.pid = int(fields["pid"])
        self.path = fields["path"].strip()

    def _fetch(self, address, length):
        self.sock.sendall(b"READ %x %d\n" % (address, length))
        header = self.file.readline()
        if not header.startswith(b"OK"):
            return None
        return self.file.read(length)

    def clear(self):
        self.pages.clear()

    def main_thread(self, request):
        """A request the game answers between frames: "FILE name" or "VIEW x y z w h"."""
        self.sock.sendall(request.encode() + b"\n")
        header = self.file.readline()
        if not header.startswith(b"OK"):
            return None
        return self.file.read(int(header.split()[1]))

    def read(self, address, length):
        if address <= 0 or length <= 0 or address + length > 1 << 48:
            return None
        if length > 16 * PAGE:
            return self._fetch(address, length)
        first, last = address // PAGE, (address + length - 1) // PAGE
        missing = [p for p in range(first, last + 1) if p not in self.pages]
        if missing:
            start, end = missing[0], missing[-1]
            data = self._fetch(start * PAGE, (end - start + 1) * PAGE)
            if data is None:
                # A span crossing unmapped memory: retry page by page.
                for p in missing:
                    self.pages[p] = self._fetch(p * PAGE, PAGE)
            else:
                for p in range(start, end + 1):
                    self.pages[p] = data[(p - start) * PAGE:(p - start + 1) * PAGE]
        chunks = [self.pages[p] for p in range(first, last + 1)]
        if any(c is None for c in chunks):
            return None
        blob = b"".join(chunks)
        offset = address - first * PAGE
        return blob[offset:offset + length]

    def u64(self, address):
        data = self.read(address, 8)
        return None if data is None else struct.unpack("<Q", data)[0]


def canonical(t):
    return t.GetCanonicalType()


def type_class(t):
    return canonical(t).GetTypeClass()


def is_record(t):
    return type_class(t) in (lldb.eTypeClassStruct, lldb.eTypeClassClass, lldb.eTypeClassUnion)


CHAR_TYPES = (lldb.eBasicTypeChar, lldb.eBasicTypeSignedChar)
WIDE_TYPES = (lldb.eBasicTypeWChar, lldb.eBasicTypeChar16, lldb.eBasicTypeUnsignedShort)
VECTOR_RE = re.compile(r"^(Dynamic|Counter)?VectorClass<")


def basic(t):
    return canonical(t).GetBasicType()


def c_string(data):
    text = data.split(b"\0", 1)[0]
    return text.decode("latin-1")


def w_string(data):
    words = struct.unpack("<%dH" % (len(data) // 2), data[:len(data) // 2 * 2])
    out = []
    for w in words:
        if w == 0:
            break
        out.append(chr(w))
    return "".join(out)


class Node:
    """One row: a value of a type at an address, or a synthetic group of rows."""

    def __init__(self, name, sbtype=None, address=0, bitfield=None, group=None):
        self.name = name
        self.type = sbtype
        self.address = address
        self.bitfield = bitfield        # (bit offset, bit size) within the containing bytes
        self.group = group              # callable returning child nodes, for synthetic rows


class Inspector:
    def __init__(self, port, exe=None):
        self.mem = Memory(port)
        path = exe or self.mem.path
        self.debugger = lldb.SBDebugger.Create()
        self.target = self.debugger.CreateTarget(path)
        if not self.target.IsValid():
            sys.exit("inspect_backend: cannot load %s" % path)
        uuid = self.target.GetModuleAtIndex(0).GetUUIDString().replace("-", "").upper()
        self.mismatch = uuid != self.mem.uuid
        self.type_cache = {}
        self.vtable_cache = {}
        self.layout_cache = {}
        self.global_cache = {}

    # ---- types and globals -------------------------------------------------------------------

    def find_type(self, name):
        if name not in self.type_cache:
            t = self.target.FindFirstType(name)
            self.type_cache[name] = t if t.IsValid() else None
        return self.type_cache[name]

    def global_node(self, name):
        if name not in self.global_cache:
            self.global_cache[name] = self.find_global(name)
        node = self.global_cache[name]
        return None if node is None else Node(node.name, node.type, node.address)

    def find_global(self, name):
        values = self.target.FindGlobalVariables(name, 8)
        for i in range(values.GetSize()):
            v = values.GetValueAtIndex(i)
            if v.GetName() != name and not v.GetName().endswith("::" + name):
                continue
            file_address = v.GetAddress().GetFileAddress()
            if file_address == lldb.LLDB_INVALID_ADDRESS:
                continue
            return Node(name, v.GetType(), file_address + self.mem.slide)
        return None

    def address_node(self, text):
        """Parses "0xADDRESS TypeName" into a node of that type."""
        address, _, type_name = text.partition(" ")
        t = self.find_type(type_name.strip())
        if t is None:
            return None
        return Node("%s @ %s" % (type_name.strip(), address), t, int(address, 16))

    def dynamic(self, address, static_type):
        """The most-derived class of the polymorphic object at address, from its vtable."""
        if not is_record(static_type):
            return address, static_type
        vptr = self.mem.u64(address)
        if not vptr:
            return address, static_type
        if vptr not in self.vtable_cache:
            found = None
            symbol = self.target.ResolveFileAddress(vptr - self.mem.slide).GetSymbol()
            name = symbol.GetName() if symbol.IsValid() else None
            if name and name.startswith("vtable for "):
                t = self.find_type(name[len("vtable for "):])
                top = self.mem.read(vptr - 16, 8)
                if t is not None and top is not None:
                    found = (struct.unpack("<q", top)[0], t)
            self.vtable_cache[vptr] = found
        found = self.vtable_cache[vptr]
        if found is None:
            return address, static_type
        offset, t = found
        return address + offset, t

    # ---- record layout -----------------------------------------------------------------------

    def layout(self, t):
        """Cached layout of a record: its direct bases and fields, and every field by name."""
        t = canonical(t)
        key = t.GetName()
        cached = self.layout_cache.get(key)
        if cached is not None:
            return cached
        bases = []
        for i in range(t.GetNumberOfDirectBaseClasses()):
            b = t.GetDirectBaseClassAtIndex(i)
            bases.append((b.GetType(), b.GetOffsetInBytes()))
        fields = []
        for i in range(t.GetNumberOfFields()):
            f = t.GetFieldAtIndex(i)
            bitfield = (f.GetOffsetInBits() % 8, f.GetBitfieldSizeInBits()) if f.IsBitfield() else None
            offset = f.GetOffsetInBits() // 8 if bitfield else f.GetOffsetInBytes()
            fields.append((f.GetName() or "<anonymous>", f.GetType(), offset, bitfield))
        by_name = {}
        for name, ftype, offset, _ in fields:
            by_name.setdefault(name, (offset, ftype))
        for btype, boffset in bases:
            for name, (offset, ftype) in self.layout(btype)["by_name"].items():
                by_name.setdefault(name, (offset + boffset, ftype))
        cached = {"bases": bases, "fields": fields, "by_name": by_name}
        cached["has_fields"] = bool(fields) or any(self.layout(b)["has_fields"] for b, _ in bases)
        self.layout_cache[key] = cached
        return cached

    def find_field(self, t, name):
        return self.layout(t)["by_name"].get(name)

    def has_fields(self, t):
        return self.layout(t)["has_fields"]

    def record_children(self, node):
        layout = self.layout(node.type)
        out = []
        for btype, offset in layout["bases"]:
            if self.has_fields(btype):
                out.append(Node("<%s>" % btype.GetName(), btype, node.address + offset))
        for name, ftype, offset, bitfield in layout["fields"]:
            out.append(Node(name, ftype, node.address + offset, bitfield=bitfield))
        return out

    # ---- vectors -----------------------------------------------------------------------------

    def vector_info(self, node):
        name = canonical(node.type).GetName()
        if not VECTOR_RE.match(name):
            return None
        vec = self.find_field(node.type, "Vector")
        if vec is None:
            return None
        count_field = self.find_field(node.type, "ActiveCount") or self.find_field(node.type, "VectorMax")
        data = self.mem.read(node.address + count_field[0], 4)
        base = self.mem.u64(node.address + vec[0])
        if data is None or base is None:
            return None
        count = struct.unpack("<i", data)[0]
        return base, max(0, min(count, 1 << 20)), canonical(vec[1]).GetPointeeType()

    def element_range(self, base, element_type, first, last, label="[%d]"):
        size = element_type.GetByteSize()
        if last - first <= MAX_CHILDREN:
            return [Node(label % i, element_type, base + i * size) for i in range(first, last)]
        step = MAX_CHILDREN
        while (last - first) / step > MAX_CHILDREN:
            step *= MAX_CHILDREN
        groups = []
        for lo in range(first, last, step):
            hi = min(lo + step, last)
            groups.append(Node("[%d..%d]" % (lo, hi - 1),
                               group=lambda lo=lo, hi=hi: self.element_range(base, element_type, lo, hi, label)))
        return groups

    # ---- children ----------------------------------------------------------------------------

    def children(self, node):
        if node.group is not None:
            return node.group()
        t = node.type
        tc = type_class(t)
        if tc in (lldb.eTypeClassPointer, lldb.eTypeClassReference):
            pointee = canonical(t).GetPointeeType()
            target = self.mem.u64(node.address)
            if not target or pointee.GetByteSize() == 0 or basic(pointee) in CHAR_TYPES:
                return []
            if type_class(pointee) == lldb.eTypeClassFunction:
                return []
            address, dyn = self.dynamic(target, pointee)
            if is_record(dyn):
                return self.children(Node("*", dyn, address))
            return [Node("*", pointee, target)]
        if tc == lldb.eTypeClassArray:
            element = canonical(t).GetArrayElementType()
            if basic(element) in CHAR_TYPES:
                return []
            size = element.GetByteSize()
            count = t.GetByteSize() // size if size else 0
            return self.element_range(node.address, element, 0, count)
        if is_record(t):
            info = self.vector_info(node)
            if info is not None:
                base, count, element = info
                rows = self.element_range(base, element, 0, count)
                rows.append(Node("(fields)", group=lambda: self.record_children(node)))
                return rows
            return self.record_children(node)
        return []

    def expandable(self, node):
        if node.group is not None:
            return True
        t = node.type
        tc = type_class(t)
        if tc in (lldb.eTypeClassPointer, lldb.eTypeClassReference):
            pointee = canonical(t).GetPointeeType()
            if pointee.GetByteSize() == 0 or basic(pointee) in CHAR_TYPES:
                return False
            return bool(self.mem.u64(node.address))
        if tc == lldb.eTypeClassArray:
            element = canonical(t).GetArrayElementType()
            return basic(element) not in CHAR_TYPES and t.GetByteSize() > 0
        return is_record(t) and self.has_fields(t)

    # ---- values ------------------------------------------------------------------------------

    def scalar(self, t, address, bitfield=None):
        size = t.GetByteSize()
        data = self.mem.read(address, size)
        if data is None:
            return "<unreadable>"
        if bitfield is not None:
            bit, width = bitfield
            raw = int.from_bytes(data, "little")
            data = ((raw >> bit) & ((1 << width) - 1)).to_bytes(size, "little")
        sbdata = lldb.SBData()
        sbdata.SetData(lldb.SBError(), data, lldb.eByteOrderLittle, 8)
        value = self.target.CreateValueFromData("v", sbdata, t)
        text = value.GetValue()
        if text is None:
            text = value.GetSummary()
        if type_class(t) == lldb.eTypeClassEnumeration and text is not None and not text.lstrip("-").isdigit():
            text = "%s (%d)" % (text, value.GetValueAsSigned())
        return text if text is not None else data.hex()

    def string_value(self, node):
        """Text for char arrays, wide arrays, char pointers and single-buffer string records."""
        t = canonical(node.type)
        tc = t.GetTypeClass()
        if tc == lldb.eTypeClassArray:
            element = t.GetArrayElementType()
            data = self.mem.read(node.address, min(t.GetByteSize(), MAX_STRING * 2))
            if data is None:
                return None
            if basic(element) in CHAR_TYPES:
                return '"%s"' % c_string(data)
            if basic(element) in WIDE_TYPES and element.GetByteSize() == 2:
                return 'L"%s"' % w_string(data)
            return None
        if tc == lldb.eTypeClassPointer:
            pointee = t.GetPointeeType()
            target = self.mem.u64(node.address)
            if not target:
                return None
            if basic(pointee) in CHAR_TYPES:
                data = self.mem.read(target, MAX_STRING)
                return None if data is None else '"%s"' % c_string(data)
            if basic(pointee) in WIDE_TYPES and pointee.GetByteSize() == 2:
                data = self.mem.read(target, MAX_STRING * 2)
                return None if data is None else 'L"%s"' % w_string(data)
            return None
        if is_record(t) and t.GetNumberOfFields() == 1 and t.GetNumberOfDirectBaseClasses() == 0:
            f = t.GetFieldAtIndex(0)
            return self.string_value(Node(f.GetName(), f.GetType(), node.address + f.GetOffsetInBytes()))
        return None

    def object_summary(self, address, t, depth=0):
        """A short description of a record: its name, its vector length, or its small fields."""
        if depth > 2:
            return ""
        node = Node("", t, address)
        text = self.string_value(node)
        if text is not None:
            return text
        info = self.vector_info(node)
        if info is not None:
            return "count=%d" % info[1]
        parts = []
        for field in ("IniName", "Name"):
            hit = self.find_field(t, field)
            if hit:
                s = self.string_value(Node(field, hit[1], address + hit[0]))
                if s and s not in ('""', 'L""'):
                    parts.append(s)
                    break
        if not parts:
            hit = self.find_field(t, "Class")
            if hit and type_class(hit[1]) == lldb.eTypeClassPointer:
                target = self.mem.u64(address + hit[0])
                if target:
                    a, dyn = self.dynamic(target, canonical(hit[1]).GetPointeeType())
                    s = self.object_summary(a, dyn, depth + 1)
                    if s:
                        parts.append(s)
        hit = self.find_field(t, "Strength")
        if hit and parts:
            data = self.mem.read(address + hit[0], 4)
            if data:
                parts.append("hp=%d" % struct.unpack("<i", data)[0])
        if parts:
            return " ".join(parts)
        # Small plain records such as coordinates: show their scalar fields inline.
        inner = self.flat_scalars(t, address)
        if inner:
            return "{%s}" % ", ".join("%s=%s" % pair for pair in inner)
        return ""

    def flat_scalars(self, t, address, limit=4):
        """Name and value of every field of a small all-scalar record, bases included, or None."""
        rec = canonical(t)
        out = []
        for i in range(rec.GetNumberOfDirectBaseClasses()):
            b = rec.GetDirectBaseClassAtIndex(i)
            inner = self.flat_scalars(b.GetType(), address + b.GetOffsetInBytes(), limit)
            if inner is None:
                return None
            out.extend(inner)
        for i in range(rec.GetNumberOfFields()):
            f = rec.GetFieldAtIndex(i)
            ft = f.GetType()
            if type_class(ft) not in (lldb.eTypeClassBuiltin, lldb.eTypeClassEnumeration) or f.IsBitfield():
                return None
            out.append((f.GetName(), self.scalar(ft, address + f.GetOffsetInBytes())))
        if len(out) > limit:
            return None
        return out

    def value(self, node):
        if node.group is not None:
            return ""
        t = node.type
        tc = type_class(t)
        text = self.string_value(node)
        if tc in (lldb.eTypeClassPointer, lldb.eTypeClassReference):
            target = self.mem.u64(node.address)
            if target is None:
                return "<unreadable>"
            if target == 0:
                return "nullptr"
            if text is not None:
                return "0x%x %s" % (target, text)
            pointee = canonical(t).GetPointeeType()
            if type_class(pointee) == lldb.eTypeClassFunction:
                symbol = self.target.ResolveFileAddress(target - self.mem.slide).GetSymbol()
                return "0x%x %s" % (target, symbol.GetName() if symbol.IsValid() else "")
            if is_record(pointee):
                address, dyn = self.dynamic(target, pointee)
                summary = self.object_summary(address, dyn)
                kind = dyn.GetName()
                if kind != pointee.GetName():
                    return "0x%x (%s) %s" % (target, kind, summary)
                return "0x%x %s" % (target, summary)
            if pointee.GetByteSize() and type_class(pointee) in (lldb.eTypeClassBuiltin, lldb.eTypeClassEnumeration):
                return "0x%x -> %s" % (target, self.scalar(pointee, target))
            return "0x%x" % target
        if text is not None:
            return text
        if tc in (lldb.eTypeClassBuiltin, lldb.eTypeClassEnumeration):
            return self.scalar(t, node.address, node.bitfield)
        if is_record(t):
            return self.object_summary(node.address, t)
        if tc == lldb.eTypeClassArray:
            element = canonical(t).GetArrayElementType()
            size = element.GetByteSize()
            if size == 1:
                data = self.mem.read(node.address, min(t.GetByteSize(), 32))
                return "" if data is None else data.hex(" ")
            return "[%d]" % (t.GetByteSize() // size) if size else ""
        return ""

    def type_name(self, node):
        if node.group is not None or node.type is None:
            return ""
        return node.type.GetName()


# ---- default roots ---------------------------------------------------------------------------

ROOTS = [
    ("Game", ["Frame", "PlayerPtr", "Session", "Scen", "Rule", "Map", "TacticalMap",
              "Scen", "GameOptions", "Options", "Theme", "Environment"]),
    ("Objects", ["Houses", "Technos", "Objects", "Units", "Infantry", "Buildings", "Aircraft",
                 "Bullets", "Anims", "Terrains", "Overlays", "Particles", "ParticleSystems",
                 "Factories", "Teams", "TaskForces", "Triggers", "Tags", "Waypoints",
                 "RadSites", "LightSources", "Tubes", "Feet", "ObjectsToDelete"]),
    ("Types", ["HouseTypes", "UnitTypes", "InfantryTypes", "BuildingTypes", "AircraftTypes",
               "WeaponTypes", "WarheadTypes", "BulletTypes", "AnimTypes", "TerrainTypes",
               "OverlayTypes", "SmudgeTypes", "ParticleTypes", "ParticleSystemTypes",
               "SuperWeaponTypes", "VoxelAnimTypes", "TeamTypes", "TaskForces", "ScriptTypes",
               "TriggerTypes", "TagTypes", "AITriggerTypes", "Sides", "Tiberiums",
               "IsoTileTypes", "ColorSchemes"]),
]


def root_nodes(insp):
    groups = []
    for title, names in ROOTS:
        found, seen = [], set()
        for name in names:
            if name in seen:
                continue
            seen.add(name)
            node = insp.global_node(name)
            if node is not None:
                found.append(node)
        groups.append(Node(title, group=lambda found=found: found))
    return groups


# ---- command-line printing -------------------------------------------------------------------

def resolve(insp, path):
    parts = [p for p in path.split("/") if p]
    node = insp.global_node(parts[0])
    if node is None:
        sys.exit("inspect_backend: no global named %s" % parts[0])
    for part in parts[1:]:
        kids = insp.children(node)
        match = [k for k in kids if k.name == part or k.name == "<%s>" % part]
        if not match:
            # Ranges hide deep elements; search inside them.
            for k in kids:
                if k.group is not None and k.name.startswith("[") and ".." in k.name:
                    match = [g for g in insp.children(k) if g.name == part]
                    if match:
                        break
        if not match:
            sys.exit("inspect_backend: %s has no child %s" % (node.name, part))
        node = match[0]
    return node


def print_tree(insp, node, depth, indent=0):
    print("%s%s  [%s]  %s" % ("  " * indent, node.name, insp.type_name(node), insp.value(node)))
    if depth > 0 and insp.expandable(node):
        for child in insp.children(node):
            print_tree(insp, child, depth - 1, indent + 1)


# ---- JSON backend for inspector.py ----------------------------------------------------------

class Server:
    """Answers inspector.py's requests; rows keep stable ids keyed by parent id and name."""

    def __init__(self, insp):
        self.insp = insp
        self.ids = {}
        self.nodes = {}
        self.parents = {}

    def row(self, parent, node):
        key = (parent, node.name)
        if key not in self.ids:
            self.ids[key] = len(self.ids) + 1
        ident = self.ids[key]
        self.nodes[ident] = node
        self.parents[ident] = parent
        insp = self.insp
        try:
            value = insp.value(node)
            expandable = insp.expandable(node)
        except Exception as error:      # a bad pointer or odd type must not end the session
            value, expandable = "<error: %s>" % error, False
        return {"id": ident, "name": node.name, "type": insp.type_name(node), "value": value,
                "address": "" if node.group is not None else "0x%x" % node.address,
                "expandable": expandable}

    def children(self, ident):
        node = self.nodes.get(ident)
        if node is None:
            return []
        try:
            kids = self.insp.children(node)
        except Exception:
            return []
        return [self.row(ident, kid) for kid in kids]

    def handle(self, request):
        insp = self.insp
        op = request["op"]
        if op == "hello":
            return {"pid": insp.mem.pid, "path": insp.mem.path, "mismatch": insp.mismatch,
                    "roots": [self.row(0, n) for n in root_nodes(insp)]}
        if op == "refresh":
            insp.mem.clear()
            rows = {}
            for ident in request.get("rows", []):
                node = self.nodes.get(ident)
                if node is not None:
                    rows[ident] = self.row(self.parents[ident], node)
            children = {ident: self.children(ident) for ident in request.get("open", [])}
            frame = insp.global_node("Frame")
            return {"rows": rows, "children": children,
                    "frame": insp.value(frame) if frame is not None else "?"}
        if op == "children":
            insp.mem.clear()
            return {"children": self.children(request["id"])}
        if op == "add":
            text = request["text"].strip()
            node = insp.address_node(text) if text.startswith("0x") else insp.global_node(text)
            if node is None:
                return {"error": "not found: %s" % text}
            return {"row": self.row(-len(self.ids) - 1, node)}
        if op == "details":
            import inspect_details
            insp.mem.clear()
            return inspect_details.details(insp, self.nodes.get(request["id"]))
        if op == "pin":
            node = self.nodes.get(request["id"])
            if node is None or node.group is not None:
                return {"error": "cannot pin this row"}
            pinned = Node(request.get("name", node.name), node.type, node.address)
            return {"row": self.row(-len(self.ids) - 1, pinned)}
        return {"error": "unknown request %s" % op}


def serve(insp):
    server = Server(insp)
    out = sys.stdout
    for line in sys.stdin:
        try:
            reply = server.handle(json.loads(line))
        except (OSError, ConnectionError) as error:
            reply = {"error": "disconnected: %s" % error, "fatal": True}
        except Exception as error:
            reply = {"error": "%s: %s" % (type(error).__name__, error)}
        out.write(json.dumps(reply) + "\n")
        out.flush()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", type=int, default=5577)
    parser.add_argument("--exe", help="the gamemd binary, if not at the path the game reports")
    parser.add_argument("--print", dest="path", help="print a global, or a path like Units/[0]/Class")
    parser.add_argument("--depth", type=int, default=1)
    parser.add_argument("--details", action="store_true", help="print the preview facts for --print's path")
    parser.add_argument("--serve", action="store_true", help="answer inspector.py on stdin/stdout")
    args = parser.parse_args()
    try:
        insp = Inspector(args.port, args.exe)
    except OSError as error:
        message = "cannot reach the game on 127.0.0.1:%d (%s); start it with RA2_INSPECT=1" % (args.port, error)
        if args.serve:
            print(json.dumps({"error": message, "fatal": True}), flush=True)
            sys.exit(1)
        sys.exit("inspect_backend: " + message)
    if args.serve:
        serve(insp)
        return
    if insp.mismatch:
        print("inspect_backend: warning: the running game is a different build than %s" % insp.mem.path,
              file=sys.stderr)
    node = resolve(insp, args.path or "Houses")
    if args.details:
        import inspect_details
        info = inspect_details.details(insp, node)
        image = info.pop("image", None)
        print(json.dumps(info, indent=1, ensure_ascii=False))
        print("image: %s" % ("%d bytes of PNG" % (len(image) * 3 // 4) if image else "none"))
        return
    print_tree(insp, node, args.depth)


if __name__ == "__main__":
    main()

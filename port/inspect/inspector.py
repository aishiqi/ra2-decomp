#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright 2026 ra2-decomp contributors

"""Live tree view of every global, object and field of a running macOS gamemd.

Start the game with RA2_INSPECT=1, then run this with a Python whose Tk is 8.6 or newer (the
python.org or Homebrew python3; Xcode's own Python has Tk 8.5, which hangs on current macOS).
It starts inspect_backend.py under Xcode's Python, which is the one that can load LLDB.

    RA2_INSPECT=1 build/macos-dbg/gamemd -win --skirmish
    python3 port/inspect/inspector.py [--lang zh]
"""

import argparse
import json
import os
import subprocess
import sys
import queue
import threading
import tkinter as tk
from tkinter import ttk

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import names  # noqa: E402
import property_names  # noqa: E402


# The field each preview fact comes from, for its description.
FACT_FIELDS = {
    "id": "IniName", "ui_name": "UIName", "owner": "House", "health": "Strength", "position": "Position",
    "mission": "CurrentMission", "veterancy": "Veterancy", "selected": "IsSelected", "in_limbo": "IsInLimbo",
    "target": "TarCom", "ammo": "Ammo", "speed_factor": "Speed", "group": "Group", "doing": "Doing",
    "bstate": "BState", "mind_controlled_by": "MindControlledBy", "cost": "Cost", "max_strength": "MaxStrength",
    "armor": "Armor", "speed": "MaxSpeed", "sight": "SightRange", "tech_level": "TechLevel",
    "passengers": "MaxPassengers", "primary": "Weapons", "secondary": "Weapons", "voxel": "IsVoxel",
    "country": "ParentCountry", "human": "IsHuman", "credits": "Credits", "power": "Power",
    "buildings": "Buildings", "conyards": "ConYards", "defeated": "IsDefeated", "damage": "Attack",
    "rof": "ROF", "range": "Range", "warhead": "WarheadPtr", "projectile": "Bullet",
}


class Backend:
    def __init__(self, port, exe):
        lldb_path = subprocess.run(["xcrun", "lldb", "-P"], capture_output=True, text=True).stdout.strip()
        if not lldb_path:
            sys.exit("inspector: xcrun lldb -P found no LLDB Python module; install Xcode")
        env = dict(os.environ, PYTHONPATH=lldb_path, RA2_INSPECT_REEXEC="1")
        command = ["xcrun", "python3", os.path.join(HERE, "inspect_backend.py"), "--serve",
                   "--port", str(port)]
        if exe:
            command += ["--exe", exe]
        self.process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        env=env, text=True, bufsize=1)
        self.jobs = queue.Queue()
        self.replies = queue.Queue()
        threading.Thread(target=self.work, daemon=True).start()

    def work(self):
        """Runs requests in order off the window's thread; replies wait in self.replies."""
        while True:
            request, callback = self.jobs.get()
            if request is None:
                return
            try:
                reply = self.ask(**request)
            except (OSError, ValueError) as error:
                reply = {"error": "backend: %s" % error, "fatal": True}
            self.replies.put((callback, reply))

    def submit(self, callback, **request):
        self.jobs.put((request, callback))

    def ask(self, **request):
        if self.process.poll() is not None:
            return {"error": "backend exited", "fatal": True}
        self.process.stdin.write(json.dumps(request) + "\n")
        self.process.stdin.flush()
        line = self.process.stdout.readline()
        if not line:
            return {"error": "backend exited", "fatal": True}
        return json.loads(line)

    def close(self):
        self.jobs.put((None, None))
        if self.process.poll() is None:
            self.process.stdin.close()
            self.process.wait(timeout=5)


class Window:
    def __init__(self, backend, interval, language):
        self.backend = backend
        self.interval = interval
        self.language = language
        hello = backend.ask(op="hello")
        if "error" in hello:
            sys.exit("inspector: " + hello["error"])
        self.pid = hello["pid"]
        self.exe = hello["path"]
        self.mismatch = hello["mismatch"]
        self.frame = "?"

        self.root = tk.Tk()
        self.root.geometry("1750x900")
        self.ids = {}       # tree item -> backend row id
        self.items = {}     # backend row id -> tree item
        self.rows = {}      # tree item -> the backend's row, untranslated
        self.selected = None
        self.images = []    # PhotoImages on show; Tk drops images nothing references
        self.build_widgets()
        for row in hello["roots"]:
            item = self.add("", row)
            self.tree.item(item, open=True)
        self.refresh_busy = False
        self.preview_busy = False
        self.preview_again = False
        self.facts_signature = None
        self.apply_language()
        self.refresh()
        self.root.after(20, self.poll)
        self.root.after(self.interval, self.tick)

    def poll(self):
        """Applies backend replies on the window's thread."""
        try:
            while True:
                callback, reply = self.backend.replies.get_nowait()
                callback(reply)
        except queue.Empty:
            pass
        self.root.after(20, self.poll)

    def t(self, key):
        return names.tr(names.UI, key, self.language)

    # ---- widgets -----------------------------------------------------------------------------

    def build_widgets(self):
        root = self.root
        bar = ttk.Frame(root)
        bar.pack(side=tk.TOP, fill=tk.X, pady=2)
        self.add_label = ttk.Label(bar)
        self.add_label.pack(side=tk.LEFT, padx=4)
        self.entry = ttk.Entry(bar, width=40)
        self.entry.pack(side=tk.LEFT)
        self.entry.bind("<Return>", self.on_entry)
        self.live = tk.BooleanVar(value=True)
        self.live_check = ttk.Checkbutton(bar, variable=self.live)
        self.live_check.pack(side=tk.LEFT, padx=8)
        self.refresh_button = ttk.Button(bar, command=self.refresh)
        self.refresh_button.pack(side=tk.LEFT)
        self.language_button = ttk.Button(bar, command=self.toggle_language)
        self.language_button.pack(side=tk.RIGHT, padx=6)
        self.status = ttk.Label(root, anchor=tk.W)
        self.status.pack(side=tk.BOTTOM, fill=tk.X)

        panes = ttk.PanedWindow(root, orient=tk.HORIZONTAL)
        panes.pack(fill=tk.BOTH, expand=True)

        left = ttk.Frame(panes)
        tree = ttk.Treeview(left, columns=("desc", "type", "value", "address"))
        for column, width in (("#0", 240), ("desc", 300), ("type", 200), ("value", 380), ("address", 120)):
            tree.column(column, width=width, stretch=column == "value")
        scroll = ttk.Scrollbar(left, orient=tk.VERTICAL, command=tree.yview)
        tree.configure(yscrollcommand=scroll.set)
        scroll.pack(side=tk.RIGHT, fill=tk.Y)
        tree.pack(fill=tk.BOTH, expand=True)
        tree.bind("<<TreeviewOpen>>", self.on_open)
        tree.bind("<<TreeviewSelect>>", self.on_select)
        for button in ("<Button-2>", "<Button-3>", "<Control-Button-1>"):
            tree.bind(button, self.on_menu)
        self.tree = tree
        panes.add(left, weight=3)

        right = ttk.Frame(panes, padding=8)
        self.preview_heading = ttk.Label(right, font=("TkDefaultFont", 11, "bold"))
        self.preview_heading.pack(anchor=tk.W)
        self.title_label = ttk.Label(right, font=("TkDefaultFont", 16, "bold"), wraplength=380, justify=tk.LEFT)
        self.title_label.pack(anchor=tk.W, pady=(6, 0))
        self.kind_label = ttk.Label(right, foreground="#666")
        self.kind_label.pack(anchor=tk.W)
        self.note_label = ttk.Label(right, wraplength=380, justify=tk.LEFT, foreground="#335")
        self.note_label.pack(anchor=tk.W, pady=(4, 6))
        pictures = ttk.Frame(right)
        pictures.pack(anchor=tk.W, fill=tk.X)
        self.cameo_frame = ttk.LabelFrame(pictures, padding=4)
        self.cameo_frame.pack(side=tk.LEFT, padx=(0, 8), anchor=tk.N)
        self.cameo_label = ttk.Label(self.cameo_frame)
        self.cameo_label.pack()
        self.view_frame = ttk.LabelFrame(pictures, padding=4)
        self.view_frame.pack(side=tk.LEFT, anchor=tk.N)
        self.view_label = ttk.Label(self.view_frame)
        self.view_label.pack()
        facts_frame = ttk.Frame(right)
        facts_frame.pack(fill=tk.BOTH, expand=True, pady=(8, 0))
        facts = ttk.Treeview(facts_frame, columns=("value", "desc"), show="tree headings", height=20)
        facts.column("#0", width=200, stretch=False)
        facts.column("value", width=220, stretch=True)
        facts.column("desc", width=280, stretch=True)
        facts_scroll = ttk.Scrollbar(facts_frame, orient=tk.VERTICAL, command=facts.yview)
        facts.configure(yscrollcommand=facts_scroll.set)
        facts_scroll.pack(side=tk.RIGHT, fill=tk.Y)
        facts.pack(fill=tk.BOTH, expand=True)
        facts.bind("<<TreeviewOpen>>", lambda _e: setattr(self, "fields_open", True))
        facts.bind("<<TreeviewClose>>", lambda _e: setattr(self, "fields_open", False))
        self.fields_open = True
        self.facts = facts
        panes.add(right, weight=1)

        self.menu = tk.Menu(root, tearoff=0)

    def apply_language(self):
        self.root.title("%s  %s %d" % (self.t("title"), self.t("pid"), self.pid))
        self.add_label.configure(text=self.t("add"))
        self.live_check.configure(text=self.t("live"))
        self.refresh_button.configure(text=self.t("refresh"))
        self.language_button.configure(text=self.t("language"))
        for column, key in (("#0", "name"), ("desc", "description"), ("type", "type"), ("value", "value"),
                            ("address", "address")):
            self.tree.heading(column, text=self.t(key))
        self.facts.heading("#0", text=self.t("name"))
        self.facts.heading("value", text=self.t("value"))
        self.facts.heading("desc", text=self.t("description"))
        self.preview_heading.configure(text=self.t("preview"))
        self.cameo_frame.configure(text=self.t("cameo"))
        self.view_frame.configure(text=self.t("live_view"))
        for item, row in self.rows.items():
            if self.tree.exists(item):
                self.show_row(item, row)
        self.show_status()
        self.update_preview()

    def toggle_language(self):
        self.language = "zh" if self.language == "en" else "en"
        self.apply_language()

    # ---- tree rows ---------------------------------------------------------------------------

    def row_name(self, row):
        if row["type"] == "" and row["address"] == "" and row["name"] in names.UI:
            return self.t(row["name"])
        return row["name"]

    def row_value(self, row):
        value = names.mission(row["value"], self.language)
        return names.annotate(value, self.language)

    def row_description(self, row):
        name = row["name"]
        if name.startswith("<") and name.endswith(">"):
            return self.t("base_class")
        return property_names.label(name, self.language)

    def show_row(self, item, row):
        self.tree.item(item, text=self.row_name(row),
                       values=(self.row_description(row), row["type"], self.row_value(row), row["address"]))

    def add(self, parent, row, index="end"):
        item = self.tree.insert(parent, index)
        self.ids[item] = row["id"]
        self.items[row["id"]] = item
        self.rows[item] = row
        self.show_row(item, row)
        if row["expandable"]:
            self.tree.insert(item, "end", text="...")
        return item

    def forget(self, item):
        for child in self.tree.get_children(item):
            self.forget(child)
        self.rows.pop(item, None)
        ident = self.ids.pop(item, None)
        if ident is not None and self.items.get(ident) == item:
            del self.items[ident]

    def remove(self, item):
        self.forget(item)
        self.tree.delete(item)

    def update_row(self, item, row):
        self.rows[item] = row
        self.show_row(item, row)
        children = self.tree.get_children(item)
        if not row["expandable"]:
            for child in children:
                self.remove(child)
        elif not children:
            self.tree.insert(item, "end", text="...")

    def fill(self, item, rows):
        """Makes item's children match rows, keeping rows (and their open state) that persist."""
        tree = self.tree
        existing = {}
        for child in tree.get_children(item):
            if child in self.ids:
                existing[self.ids[child]] = child
            else:
                tree.delete(child)
        for position, row in enumerate(rows):
            child = existing.pop(row["id"], None)
            if child is None:
                self.add(item, row, position)
            else:
                tree.move(child, item, position)
                self.update_row(child, row)
        for child in existing.values():
            self.remove(child)

    def open_items(self, item=""):
        """Open rows in tree order, parents before children."""
        out = []
        for child in self.tree.get_children(item):
            if child in self.ids and self.tree.item(child, "open"):
                out.append(child)
                out.extend(self.open_items(child))
        return out

    # ---- preview panel -----------------------------------------------------------------------

    def picture(self, data, zoom):
        if not data:
            return None
        image = tk.PhotoImage(data=data)
        if zoom > 1:
            image = image.zoom(zoom)
        self.images.append(image)
        return image

    def fact_value(self, fact):
        value = fact["value"]
        ident = fact.get("id")
        if fact["key"] == "veterancy" and ident:
            return "%s  (%s)" % (value, names.tr(names.WORDS, ident, self.language))
        if value in ("true", "false"):
            return names.tr(names.WORDS, value, self.language)
        if fact["key"] == "mission":
            return names.mission(value, self.language)
        if ident:
            name = names.game_name(ident, self.language)
            if name and name != value:
                return "%s  (%s)" % (value, name)
            return value
        return names.annotate(value, self.language)

    def fact_label(self, key):
        if key.startswith("field:"):
            return key[len("field:"):]
        return names.tr(names.FACTS, key, self.language)

    def update_preview(self, details=None):
        if details is not None:
            self.details = details
        details = getattr(self, "details", None)
        self.images = []
        if not details:
            self.facts.delete(*self.facts.get_children())
            self.facts_signature = None
            self.title_label.configure(text=self.t("nothing"))
            self.kind_label.configure(text="")
            self.note_label.configure(text="")
            self.cameo_label.configure(image="", text="")
            self.view_label.configure(image="", text="")
            return
        facts = details.get("facts", [])
        ident = next((f.get("id") for f in facts if f["key"] in ("id", "country") and f.get("id")), None)
        title = details.get("title", "")
        ui_name = next((f["value"] for f in facts if f["key"] == "ui_name"), None)
        if ident:
            name = names.game_name(ident, self.language) or ui_name
            title = "%s  %s" % (name, ident) if name and name != ident else ident
        self.title_label.configure(text=title)
        kind = details.get("kind", "")
        address = details.get("address", "")
        self.kind_label.configure(text="%s  %s" % (kind, address))
        self.note_label.configure(text=names.game_note(ident, self.language) or "" if ident else "")
        cameo = self.picture(details.get("image"), 2)
        self.cameo_label.configure(image=cameo or "", text="" if cameo else "—")
        view = self.picture(details.get("view"), 2)
        on_screen_kind = "TechnoClass" in kind or kind in ("UnitClass", "InfantryClass", "BuildingClass", "AircraftClass")
        self.view_label.configure(image=view or "",
                                  text="" if view else (self.t("off_screen") if on_screen_kind else "—"))
        rows = []
        for index, fact in enumerate(facts):
            field = FACT_FIELDS.get(fact["key"])
            desc = property_names.label(field, self.language) if field else ""
            rows.append(("fact%d" % index, "", self.fact_label(fact["key"]), (self.fact_value(fact), desc)))
        fields = details.get("fields") or []
        if fields:
            rows.append(("fields", "", "%s (%d)" % (self.t("all_properties"), len(fields)), ("", "")))
            for index, field in enumerate(fields):
                rows.append(("field%d" % index, "fields", field["name"],
                             (self.row_value(field), property_names.label(field["name"], self.language))))
        # Same rows as last time: update values in place so the list keeps its scroll position.
        signature = (address, tuple((iid, text) for iid, _, text, _ in rows))
        if signature == self.facts_signature:
            for iid, _, _, values in rows:
                if self.facts.item(iid, "values") != values:
                    self.facts.item(iid, values=values)
            return
        self.facts.delete(*self.facts.get_children())
        for iid, parent, text, values in rows:
            self.facts.insert(parent, "end", iid=iid, text=text, values=values,
                              open=self.fields_open if iid == "fields" else False)
        self.facts_signature = signature

    def request_preview(self):
        if self.selected is None or self.selected not in self.ids:
            self.update_preview(None)
            return
        if self.preview_busy:
            self.preview_again = True
            return
        self.preview_busy = True
        ident = self.ids[self.selected]

        def done(reply):
            self.preview_busy = False
            current = self.ids.get(self.selected) if self.selected is not None else None
            if current == ident and not self.report(reply):
                self.update_preview(reply)
            if self.preview_again or current != ident:
                self.preview_again = False
                self.request_preview()

        self.backend.submit(done, op="details", id=ident)

    def on_select(self, _event):
        selection = self.tree.selection()
        self.selected = selection[0] if selection else None
        self.request_preview()

    # ---- backend traffic ---------------------------------------------------------------------

    def report(self, reply):
        if "error" not in reply:
            return False
        self.status.configure(text=reply["error"])
        if reply.get("fatal"):
            self.live.set(False)
        return True

    def show_status(self):
        text = "%s %d   %s %s" % (self.t("pid"), self.pid, self.t("frame"), self.frame)
        if self.mismatch:
            text += "   %s %s" % (self.t("mismatch"), self.exe)
        self.status.configure(text=text)

    def refresh(self):
        if self.refresh_busy:
            return
        self.refresh_busy = True
        tops = [i for i in self.tree.get_children("") if i in self.ids]
        open_ids = [self.ids[i] for i in self.open_items()]

        def done(reply):
            self.refresh_busy = False
            self.apply_refresh(reply, open_ids)

        self.backend.submit(done, op="refresh", rows=[self.ids[i] for i in tops], open=open_ids)

    def apply_refresh(self, reply, open_ids):
        if self.report(reply):
            return
        for ident, row in reply["rows"].items():
            item = self.items.get(int(ident))
            if item is not None:
                self.update_row(item, row)
        for ident in open_ids:
            item = self.items.get(ident)
            rows = reply["children"].get(str(ident))
            if item is not None and rows is not None and self.tree.exists(item):
                self.fill(item, rows)
        self.frame = reply["frame"]
        self.show_status()
        if self.selected is not None and not self.tree.exists(self.selected):
            self.selected = None
        self.request_preview()

    def tick(self):
        if self.live.get():
            self.refresh()
        self.root.after(self.interval, self.tick)

    def on_open(self, _event):
        item = self.tree.focus()
        if item not in self.ids:
            return
        def done(reply):
            if self.tree.exists(item) and not self.report(reply):
                self.fill(item, reply["children"])

        self.backend.submit(done, op="children", id=self.ids[item])

    def on_entry(self, _event):
        text = self.entry.get().strip()
        if not text:
            return
        def done(reply):
            if self.report(reply):
                return
            item = self.add("", reply["row"], 0)
            self.tree.see(item)
            self.tree.selection_set(item)
            self.entry.delete(0, tk.END)

        self.backend.submit(done, op="add", text=text)

    def selected_items(self):
        """The selected rows in the order they appear in the tree."""
        chosen = set(self.tree.selection())
        out = []

        def walk(parent):
            for child in self.tree.get_children(parent):
                if child in chosen:
                    out.append(child)
                walk(child)

        walk("")
        return out

    def pin(self):
        for item in self.selected_items():
            if item not in self.ids:
                continue
            def done(reply):
                if not self.report(reply):
                    self.add("", reply["row"], 0)

            self.backend.submit(done, op="pin", id=self.ids[item], name=self.tree.item(item, "text"))

    def cell(self, item, column):
        return self.tree.item(item, "text") if column == "#0" else self.tree.set(item, column)

    def copy(self, columns):
        """Copies the given columns of every selected row, tab-separated, one row per line."""
        lines = ["\t".join(self.cell(item, c) for c in columns) for item in self.selected_items()]
        if lines:
            self.root.clipboard_clear()
            self.root.clipboard_append("\n".join(lines))

    def on_menu(self, event):
        item = self.tree.identify_row(event.y)
        if not item:
            return
        if item not in self.tree.selection():
            self.tree.selection_set(item)
        self.tree.focus(item)
        count = len(self.tree.selection())
        suffix = "" if count < 2 else ("  (%d)" % count)
        everything = ("#0", "desc", "type", "value", "address")
        self.menu.delete(0, tk.END)
        for key, columns in (("copy_name", ("#0",)), ("copy_value", ("value",)), ("copy_type", ("type",)),
                             ("copy_address", ("address",)), ("copy_all", everything)):
            self.menu.add_command(label=self.t(key) + suffix, command=lambda c=columns: self.copy(c))
        self.menu.add_separator()
        self.menu.add_command(label=self.t("pin") + suffix, command=self.pin)
        self.menu.tk_popup(event.x_root, event.y_root)
        return "break"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", type=int, default=5577, help="the game's RA2_INSPECT port")
    parser.add_argument("--exe", help="the gamemd binary, if not at the path the game reports")
    parser.add_argument("--interval", type=int, default=1000, help="live refresh period in ms")
    parser.add_argument("--lang", choices=names.LANGUAGES, default="en", help="interface language")
    args = parser.parse_args()
    if tk.TkVersion < 8.6:
        sys.exit("inspector: this Python has Tk %s; run it with a python3 that has Tk 8.6 or newer"
                 % tk.TkVersion)
    backend = Backend(args.port, args.exe)
    try:
        Window(backend, args.interval, args.lang).root.mainloop()
    finally:
        backend.close()


if __name__ == "__main__":
    main()

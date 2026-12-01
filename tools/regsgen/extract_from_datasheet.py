#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
# SPDX-License-Identifier: GPL-3.0-or-later
"""Extract the L9963E register map (DS13636, chapter 5, Table 72) into registers.yaml.

This is a ONE-SHOT bootstrap tool. The committed source of truth is
`registers.yaml`; after extraction it is reviewed and hand-edited (notes,
enums, errata). Re-run only when a new datasheet revision appears and diff the
result against the committed YAML.

Usage:
    python extract_from_datasheet.py <l9963e.pdf> <out.yaml> [--first 102 --last 127]

Every register is checked for complete, non-overlapping coverage of the 18 data
bits. Text-extraction artefacts that break this are fixed in FIXUPS below, each
with a reason, so nothing is silently guessed.
"""
from __future__ import annotations

import argparse
import re
import sys
from dataclasses import dataclass, field

import pypdf
import yaml

DATA_BITS = 18
TYPES = ("RLR", "RO", "RW", "WO")

SKIP_LINES = {
    "L9963E", "Register map", "Register Name", "Address", "Field name", "Type",
    "Bit offset", "Bit width", "Reset value", "Reset sources", "Description",
    "AddressField name", "Reset sourcesDescription",
}
SKIP_PREFIX = ("=====PAGE", "DS13636", "Table 71", "Table 72", "Field Value Description",
               "TypeRO Read", "RW Read/Write", "WO Write Only", "RLR Latch Clear",
               "Reset SourcesA", "B POR Main", "X Undefined", "5 Register map",
               "The following paragraph")

REG_RE = re.compile(r"^([A-Za-z][A-Za-z0-9_]*)\s+0x([0-9A-Fa-f]+)\s*$")
# field: <name?><TYPE> <offset> <width> <reset> [src] desc...
FIELD_RE = re.compile(
    r"(?P<name>[A-Za-z0-9_]*?)\s*(?P<type>RLR|RO|RW|WO)\s+(?P<pos>\d{1,2})\s+(?P<width>\d{1,2})\s+"
    r"(?P<reset>0x[0-9A-Fa-f]+|X)\s*(?P<src>[ABX])?(?=\s|$|[A-Z0-9→])(?P<desc>.*)$")
IDENT_RE = re.compile(r"^[A-Za-z][A-Za-z0-9_]*$")

# Known text-extraction artefacts: (register, glued_text) -> corrected field name.
# The PDF puts two table cells on one line; the regex then sees description text
# glued to the field name.
FIXUPS_NAME = {
    ("Bal_1", "effectbal_stop"): "bal_stop",
}

# (register, bit position) -> correct field name, for cells whose name lands on
# a different line than its type/offset in the PDF text layer. Each entry was
# checked against the rendered datasheet page; check_fixups() asserts that the
# raw extraction really differs (so stale entries are noticed).
FIXUPS_POS = {
    ("VCELL_THRESH_UV_OV", 0): "threshVcellUV",   # p104: "characteristics" wrapped into name
    ("VCELLS_EN", 3): "VCELL4_EN",                # p111: name, description, then "RW 3 1 ..."
    ("GPOxOn_and_GPI93", 2): "GPI3",              # p110: "GPI3 Value read on GPIORO 2 1 ..."
}


def apply_fixups(regs: "list[Register]") -> list[str]:
    applied = []
    for r in regs:
        for f in r.fields:
            fix = FIXUPS_POS.get((r.name, f.pos))
            if fix is None:
                continue
            if f.name == fix:
                raise SystemExit(f"stale fixup {(r.name, f.pos)}: extraction already yields '{fix}'")
            applied.append(f"{r.name}[{f.pos}]: '{f.name}' -> '{fix}'")
            f.name = fix
    missing = set(FIXUPS_POS) - {(r.name, f.pos) for r in regs for f in r.fields}
    if missing:
        raise SystemExit(f"fixups for unknown fields: {missing}")
    return applied


@dataclass
class Field:
    name: str
    type: str
    pos: int
    width: int
    reset: str
    src: str
    desc: list[str] = field(default_factory=list)


@dataclass
class Register:
    name: str
    addr: int
    page: int
    fields: list[Field] = field(default_factory=list)


def iter_lines(pdf_path: str, first: int, last: int):
    reader = pypdf.PdfReader(pdf_path)
    for pno in range(first - 1, last):
        for raw in reader.pages[pno].extract_text().splitlines():
            line = raw.strip()
            if not line or line in SKIP_LINES or line.startswith(SKIP_PREFIX):
                continue
            yield pno + 1, line


def parse(pdf_path: str, first: int, last: int) -> list[Register]:
    regs: list[Register] = []
    pending_frag = ""          # identifier fragment from a wrapped name
    for page, line in iter_lines(pdf_path, first, last):
        m = REG_RE.match(line)
        if m:
            name = pending_frag + m.group(1)
            regs.append(Register(name=name, addr=int(m.group(2), 16), page=page))
            pending_frag = ""
            continue
        fm = FIELD_RE.search(line)
        if fm and regs and (fm.start() == 0 or line[fm.start() - 1] in " →"):
            name = fm.group("name")
            if fm.start() > 0 or not name:
                # glued to description text or name on previous line
                pass
            prefix_text = line[: fm.start()].strip()
            if prefix_text and regs[-1].fields:
                regs[-1].fields[-1].desc.append(prefix_text)
            name = pending_frag + name
            pending_frag = ""
            regs[-1].fields.append(Field(name=name, type=fm.group("type"), pos=int(fm.group("pos")),
                                         width=int(fm.group("width")), reset=fm.group("reset"),
                                         src=fm.group("src") or "", desc=[fm.group("desc").strip()]
                                         if fm.group("desc").strip() else []))
            continue
        # glued field inside description text (e.g. "Others → no effectbal_stop RW 14 1 0x0 A")
        gm = re.search(r"([a-z]+[A-Za-z0-9_]*?)\s+(RLR|RO|RW|WO)\s+(\d{1,2})\s+(\d{1,2})\s+(0x[0-9A-Fa-f]+|X)\s*([ABX])?\s*$", line)
        if gm and regs:
            glued = gm.group(1)
            fixed = FIXUPS_NAME.get((regs[-1].name, glued))
            if fixed is None:
                raise SystemExit(f"unhandled glued field '{glued}' in {regs[-1].name} (p{page}): {line!r}")
            if regs[-1].fields:
                regs[-1].fields[-1].desc.append(line[: gm.start()] + glued[: len(glued) - len(fixed)])
            regs[-1].fields.append(Field(name=fixed, type=gm.group(2), pos=int(gm.group(3)),
                                         width=int(gm.group(4)), reset=gm.group(5), src=gm.group(6) or ""))
            continue
        if IDENT_RE.match(line) and (line.endswith("_") or len(line) > 12) and " " not in line:
            # wrapped identifier (register or field name continues on next line)
            pending_frag += line
            continue
        if regs and regs[-1].fields:
            regs[-1].fields[-1].desc.append(line)
        elif pending_frag == "" and regs:
            regs[-1].fields  # description before first field: ignore
    return regs


def check(regs: list[Register]) -> list[str]:
    errors = []
    seen_addr = {}
    for r in regs:
        for f in r.fields:
            if not IDENT_RE.match(f.name):
                errors.append(f"{r.name}[{f.pos}]: invalid field name {f.name!r}")
        if r.addr in seen_addr:
            errors.append(f"duplicate address 0x{r.addr:02X}: {seen_addr[r.addr]} / {r.name}")
        seen_addr[r.addr] = r.name
        used = 0
        for f in r.fields:
            mask = ((1 << f.width) - 1) << f.pos
            if f.pos + f.width > DATA_BITS:
                errors.append(f"{r.name}.{f.name}: exceeds 18 bits")
            if used & mask:
                errors.append(f"{r.name}.{f.name}: overlaps bits {used & mask:#x}")
            used |= mask
        if used != (1 << DATA_BITS) - 1:
            errors.append(f"{r.name} (0x{r.addr:02X}, p{r.page}): bits not covered {~used & 0x3FFFF:#07x}")
    return errors


def to_yaml(regs: list[Register]) -> dict:
    out = []
    for r in regs:
        fields = []
        for f in sorted(r.fields, key=lambda x: -x.pos):
            if f.name.lower().startswith("noreg"):
                continue  # reserved bits are implicit (everything not listed)
            d = {"name": f.name, "pos": f.pos, "width": f.width, "access": f.type,
                 "reset": f.reset, "reset_src": f.src}
            desc = " ".join(x for x in f.desc if x).strip()
            if desc:
                d["desc"] = desc
            fields.append(d)
        out.append({"name": r.name, "addr": f"0x{r.addr:02X}", "page": r.page, "fields": fields})
    return {"source": "DS13636 Rev 12 (Nov 2022), chapter 5, Table 72", "registers": out}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("pdf")
    ap.add_argument("out")
    ap.add_argument("--first", type=int, default=102)
    ap.add_argument("--last", type=int, default=127)
    a = ap.parse_args()
    regs = parse(a.pdf, a.first, a.last)
    for msg in apply_fixups(regs):
        print("FIXUP:", msg)
    errs = check(regs)
    for e in errs:
        print("CHECK:", e, file=sys.stderr)
    with open(a.out, "w", encoding="utf-8") as fh:
        yaml.safe_dump(to_yaml(regs), fh, sort_keys=False, allow_unicode=True, width=120)
    print(f"{len(regs)} registers, {sum(len(r.fields) for r in regs)} fields, {len(errs)} check errors")
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main())

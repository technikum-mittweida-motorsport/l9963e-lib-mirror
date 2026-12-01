#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
# SPDX-License-Identifier: GPL-3.0-or-later
"""Cross-check registers.yaml against independent register descriptions.

Neither reference is redistributed with this library; pass their paths:
  --st       AEK_POW_BMS63EN_registry.h   (ST AutoDevKit component, hand-written masks)
  --squadra  L9963E_registers.h           (squadracorsepolito/L9963E_lib, tabula-generated)

Reported differences are reviewed by hand against the datasheet; the outcome
(reference bug vs. our bug) is recorded in docs/errata.md.
"""
from __future__ import annotations

import argparse
import re
import sys

import yaml


def load_yaml(path):
    data = yaml.safe_load(open(path, encoding="utf-8"))
    regs = {}
    for r in data["registers"]:
        regs[r["name"].upper()] = {
            "addr": int(r["addr"], 16),
            "fields": {f["name"].upper(): (f["pos"], f["width"]) for f in r["fields"]},
        }
    return regs


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    return re.sub(r"//[^\n]*", " ", text)


def check_squadra(regs, path):
    text = strip_comments(open(path, encoding="utf-8", errors="replace").read())
    issues = []
    seen = set()
    for m in re.finditer(r"typedef\s+struct\s*\{\s*uint32_t(.*?)\}\s*L9963E_(\w+)TypeDef\s*;", text, re.S):
        body, name = m.group(1), m.group(2).upper()
        if name not in regs:
            continue
        seen.add(name)
        pos = 0
        theirs = {}
        for fm in re.finditer(r"(\w*)\s*:\s*(\d+)", body):
            fname, width = fm.group(1).upper(), int(fm.group(2))
            if fname and not fname.startswith("NOREG") and pos < 18:
                theirs[fname] = (pos, width)
            pos += width
        ours = regs[name]["fields"]
        for fname, pw in theirs.items():
            if fname not in ours:
                # match by position instead (naming differs)
                alt = [n for n, v in ours.items() if v == pw]
                issues.append(f"squadra {name}.{fname}{pw}: not in yaml" + (f" (yaml has {alt[0]} at same bits)" if alt else ""))
            elif ours[fname] != pw:
                issues.append(f"squadra {name}.{fname}: squadra {pw} vs yaml {ours[fname]}")
        for fname, pw in ours.items():
            if fname not in theirs and pw not in theirs.values():
                issues.append(f"squadra {name}.{fname}{pw}: missing in squadra")
    for name in regs:
        if name not in seen:
            issues.append(f"squadra: register {name} not found")
    return issues


def check_st(regs, path):
    text = open(path, encoding="utf-8", errors="replace").read()
    issues = []
    by_addr = {v["addr"]: k for k, v in regs.items()}
    st_regs = {}
    for m in re.finditer(r"#define\s+AEK_POW_BMS63EN_(\w+?)\s+0x([0-9A-Fa-f]{2})\b", text):
        st_regs[m.group(1)] = int(m.group(2), 16)
    for st_name, addr in st_regs.items():
        if addr > 0x5C:
            continue  # burst commands
        if addr not in by_addr:
            issues.append(f"st: register {st_name}@0x{addr:02X} unknown in yaml")
    # masks: AEK_POW_BMS63EN_<REG>_<FIELD>_MASK (N << P)
    for m in re.finditer(r"#define\s+AEK_POW_BMS63EN_(\w+)_MASK\s+\(\s*(\d+)U?\s*<<\s*(\d+)\s*\)", text):
        full, n, p = m.group(1), int(m.group(2)), int(m.group(3))
        width = n.bit_length()
        reg = next((r for r in sorted(st_regs, key=len, reverse=True) if full.startswith(r + "_")), None)
        if reg is None:
            continue
        yname = by_addr.get(st_regs[reg])
        if yname is None:
            continue
        if (p, width) not in regs[yname]["fields"].values():
            issues.append(f"st: {full}_MASK ({n}<<{p}) has no yaml field with pos={p},width={width} in {yname}")
    return issues


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("yaml")
    ap.add_argument("--st")
    ap.add_argument("--squadra")
    a = ap.parse_args()
    regs = load_yaml(a.yaml)
    issues = []
    if a.squadra:
        issues += check_squadra(regs, a.squadra)
    if a.st:
        issues += check_st(regs, a.st)
    for i in issues:
        print(i)
    print(f"{len(issues)} differences")
    return 0


if __name__ == "__main__":
    sys.exit(main())

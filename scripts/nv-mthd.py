#!/usr/bin/env python3
"""Side-by-side method offset & bitfield lookup across NVIDIA Fermi/Kepler
class headers (cl<cls>.h). Zero dependencies, stdlib only.

Usage:
  nv-mthd.py 0x021c                     # hex offset -> matching methods everywhere
  nv-mthd.py WAIT_FOR_IDLE [--fields]   # name substring -> side-by-side table
"""
import argparse
import re
import sys
from pathlib import Path

DEFAULT_CLASSES = ["9097", "a097", "90c0", "a0c0", "9039", "90b5"]
DEFAULT_DIR = (Path(__file__).resolve().parent.parent
               / "work/nvk/mesa-26.3.2/src/nouveau/headers/nvidia/classes")

DEFINE_RE = re.compile(r"^\s*#define\s+NV([0-9a-fA-F]{4})_([A-Z0-9_]+)(?:\([a-zA-Z]\))?\s+(\S.*?)\s*$")
BITFIELD_RE = re.compile(r"^(\d+):(\d+)$")
INDEXED_RE = re.compile(r"^\(\s*0x([0-9a-fA-F]+)\s*\+\s*\([a-zA-Z]\)\s*\*\s*(0x[0-9a-fA-F]+|\d+)\s*\)$")
METHOD_HEX_RE = re.compile(r"^0x([0-9a-fA-F]{4})$")
HEX_RE = re.compile(r"^\(?\s*0x([0-9a-fA-F]+)\s*\)?$")


def parse_class(path, cls):
    """Return {name: kind dict} for one cl<cls>.h; methods carry offsets, children link to parents."""
    raw = {}          # name -> value text, in file order
    for line in path.read_text(errors="replace").splitlines():
        m = DEFINE_RE.match(line)
        if m and m.group(1).lower() == cls.lower():
            raw[m.group(2)] = m.group(3)

    defs = {}
    names = set(raw)
    def longest_prefix(name, allowed=None):
        parts = name.split("_")
        for k in range(len(parts) - 1, 0, -1):
            cand = "_".join(parts[:k])
            if cand in names and (allowed is None or defs.get(cand, {}).get("kind") in allowed):
                return cand
        return None

    # Pass 1: classify methods and bitfields
    pending_enums = []
    for name, val in raw.items():
        bm = BITFIELD_RE.match(val)
        im = INDEXED_RE.match(val)
        hm = HEX_RE.match(val)
        if bm:
            defs[name] = {"kind": "bits", "offset": None, "step": None,
                          "bits": val, "parent": None, "raw": val}
        elif im:
            step_s = im.group(2)
            step = int(step_s, 16) if step_s.startswith("0x") else int(step_s, 10)
            defs[name] = {"kind": "method", "offset": int(im.group(1), 16),
                          "step": step, "bits": None, "parent": None, "raw": val}
        elif METHOD_HEX_RE.match(val):
            defs[name] = {"kind": "method", "offset": int(val, 16), "step": None,
                          "bits": None, "parent": None, "raw": val}
        elif hm:
            pending_enums.append((name, val, int(hm.group(1), 16)))

    # Pass 2: assign parents for bitfields and enums (now all methods exist)
    for name, d in defs.items():
        if d["kind"] == "bits":
            d["parent"] = longest_prefix(name, ("method",))
    for name, val, offset in pending_enums:
        defs[name] = {"kind": "enum", "offset": offset, "step": None,
                      "bits": None, "parent": longest_prefix(name, ("method", "bits")), "raw": val}

    # bitfields of a method, with enum values grouped under their bitfield
    kids = {}
    for name in raw:
        d = defs[name]
        if d["kind"] == "method":
            kids[name] = []
        elif d["kind"] == "bits":
            kids.setdefault(d["parent"], []).append(name)
    for name in raw:
        d = defs[name]
        if d["kind"] == "enum" and d["parent"] and defs[d["parent"]]["kind"] == "bits":
            kids.setdefault(d["parent"], []).append(name)
    return defs, kids


def short(name, cls):
    return name[len(f"NV{cls}_"):] if name.startswith(f"NV{cls}_") else name


def method_label(cls, name, d):
    if d["step"]:
        return f"0x{d['offset']:x}+(i)*{d['step']}"
    return f"0x{d['offset']:x}"


def print_fields(cls, name, defs, kids):
    """Print the method's bitfields and enum values."""
    for kid in kids.get(name, []):
        print(f"    {short(kid, cls)}  {defs[kid]['raw']}")


def offset_mode(offset, classes):
    ref_cls = None
    ref_sig = None
    for cls, (defs, kids) in classes.items():
        hits = [(n, d) for n, d in defs.items() if d["kind"] == "method" and d["offset"] == offset]
        if not hits:
            print(f"[{cls}]  no method at 0x{offset:x}")
            continue
        print(f"[{cls}]")
        for n, d in sorted(hits):
            print(f"  {n}  {method_label(cls, n, d)}")
            print_fields(cls, n, defs, kids)
        names = {short(n, cls) for n, d in hits}
        bits = frozenset(defs[k]["bits"] for n, d in hits for k in kids.get(n, [])
                         if defs[k]["kind"] == "bits")
        if ref_sig is None:
            ref_cls, ref_sig = cls, (names, bits)
        elif (names, bits) != ref_sig:
            refnames, refbits = ref_sig
            note = []
            if names - refnames:
                note.append(f"extra: {', '.join(sorted(names - refnames))}")
            if refnames - names:
                note.append(f"missing: {', '.join(sorted(refnames - names))}")
            if bits != refbits:
                note.append("bitfields differ")
            print(f"  !! MISMATCH vs {ref_cls}: {'; '.join(note)}")


def name_mode(query, classes, fields):
    rows = {}
    for cls, (defs, _kids) in classes.items():
        for name, d in defs.items():
            if d["kind"] == "method" and query in name.lower():
                rows.setdefault(short(name, cls), {})[cls] = d

    if not rows:
        print(f"no method matching '{query}' in {', '.join(classes)}")
        return
    col_w = max(len(c) for c in classes) + 2
    print(f"{'METHOD':<40} " + " ".join(f"{c:<{col_w}}" for c in classes))
    for mname, per_cls in sorted(rows.items()):
        present = [c for c in classes if c in per_cls]
        if not present:
            continue
        ref = present[0]
        ref_defs, ref_kids = classes[ref]
        ref_off = method_label(ref, mname, per_cls[ref])
        ref_bits = frozenset(ref_defs[k]["bits"]
                             for k in ref_kids.get(mname, ()))
        cells = []
        flags = []
        for c in classes:
            d = per_cls.get(c)
            if d is None:
                cells.append("-")
                continue
            off = method_label(c, mname, d)
            c_defs, c_kids = classes[c]
            bits = frozenset(c_defs[k]["bits"] for k in c_kids.get(mname, ()))
            if c != ref:
                if off != ref_off:
                    flags.append(f"{c} offset {off} != {ref} {ref_off}")
                if bits != ref_bits:
                    flags.append(f"{c} bitfields differ from {ref}")
            cells.append(off + ("!" if c != ref and (off != ref_off or bits != ref_bits) else ""))
        print(f"{mname:<40} " + " ".join(f"{v:<{col_w}}" for v in cells))
        if flags:
            print("  !! " + "; ".join(flags))
        if fields:
            for c in present:
                if c_kids := classes[c][1].get(mname):
                    print(f"  [{c}]")
                    print_fields(c, mname, classes[c][0], classes[c][1])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("query", help="hex offset (0x...) or case-insensitive method-name substring")
    ap.add_argument("--dir", default=str(DEFAULT_DIR), help="header directory (default: bundled mesa tree)")
    ap.add_argument("--classes", default=",".join(DEFAULT_CLASSES), help="comma-separated class list")
    ap.add_argument("--fields", action="store_true", help="with a name query, also print bitfields/enum values")
    args = ap.parse_args()

    dirpath = Path(args.dir)
    classes = {}
    for cls in [c.strip() for c in args.classes.split(",") if c.strip()]:
        p = dirpath / f"cl{cls}.h"
        if not p.is_file():
            print(f"nv-mthd: missing header {p}", file=sys.stderr)
            continue
        classes[cls] = parse_class(p, cls)
    if not classes:
        sys.exit(1)

    if re.fullmatch(r"0x[0-9a-fA-F]+", args.query):
        offset_mode(int(args.query, 16), classes)
    else:
        name_mode(args.query.lower(), classes, args.fields)


if __name__ == "__main__":
    main()

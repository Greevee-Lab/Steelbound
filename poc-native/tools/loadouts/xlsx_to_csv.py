#!/usr/bin/env python3
"""xlsx_to_csv.py - W895 LOADOUTS-V2: community loadout sheet as .xlsx -> rows / CSV (standard library only).

  python -I poc-native/tools/loadouts/xlsx_to_csv.py <sheet.xlsx> <out.csv>

Reads the first worksheet of an .xlsx file (zip + XML, no openpyxl) and returns the cells as text. Only the part from
the header row (column C = "Vitzh") on is kept: the rows above it are a form header (names of people) that never goes
into the repository, a CSV, a report or the table. csv_to_table.py and loadout_json.py accept the .xlsx directly
(read_rows); the CSV output only exists for looking at the sheet. Cell values are returned as written (trailing spaces
included) - csv_to_table trims and counts them (trim report).
"""
import csv
import posixpath
import re
import sys
import zipfile
import xml.etree.ElementTree as ET

NS = "{http://schemas.openxmlformats.org/spreadsheetml/2006/main}"
NS_R = "{http://schemas.openxmlformats.org/officeDocument/2006/relationships}"
NS_PR = "{http://schemas.openxmlformats.org/package/2006/relationships}"
MAX_PART = 16 * 1024 * 1024  # bytes per XML part (the sheet is a few hundred KB)
MAX_COLS = 256
MAX_ROWS = 4096
HEADER_KEY = "Vitzh"


def _part(z, name):
    info = z.getinfo(name)
    if info.file_size > MAX_PART:
        raise ValueError("xlsx: part %s too large" % name)
    return ET.fromstring(z.read(name))


def _text(el):
    """Text of a shared string / inline string (plain <t> or rich text runs <r><t>)."""
    return "".join(t.text or "" for t in el.iter(NS + "t"))


def _col(ref):
    m = re.match(r"([A-Z]{1,3})\d+$", ref or "")
    if not m:
        return -1
    n = 0
    for ch in m.group(1):
        n = n * 26 + (ord(ch) - 64)
    return n - 1


def first_sheet_name(z):
    wb = _part(z, "xl/workbook.xml")
    sheet = wb.find(NS + "sheets/" + NS + "sheet")
    if sheet is None:
        raise ValueError("xlsx: no worksheet")
    rid = sheet.get(NS_R + "id")
    rels = _part(z, "xl/_rels/workbook.xml.rels")
    for r in rels.iter(NS_PR + "Relationship"):
        if r.get("Id") == rid:
            t = r.get("Target", "")
            t = t.lstrip("/") if t.startswith("/") else posixpath.normpath(posixpath.join("xl", t))
            return t
    raise ValueError("xlsx: worksheet relation not found")


def read_all_rows(path):
    """All rows of the first worksheet as lists of str ("" = empty cell)."""
    with zipfile.ZipFile(path) as z:
        shared = []
        if "xl/sharedStrings.xml" in z.namelist():
            shared = [_text(si) for si in _part(z, "xl/sharedStrings.xml").iter(NS + "si")]
        ws = _part(z, first_sheet_name(z))
    rows = []
    for row in ws.iter(NS + "row"):
        r = int(row.get("r", len(rows) + 1)) - 1
        if r < 0 or r >= MAX_ROWS:
            raise ValueError("xlsx: row number out of range")
        while len(rows) <= r:
            rows.append([])
        out = rows[r]
        for k, c in enumerate(row.iter(NS + "c")):
            col = _col(c.get("r"))
            col = k if col < 0 else col
            if col >= MAX_COLS:
                raise ValueError("xlsx: column out of range")
            t = c.get("t", "n")
            v = c.find(NS + "v")
            if t == "s":
                val = shared[int(v.text)] if v is not None and v.text else ""
            elif t == "inlineStr":
                is_ = c.find(NS + "is")
                val = _text(is_) if is_ is not None else ""
            else:
                val = v.text if v is not None and v.text else ""
            while len(out) <= col:
                out.append("")
            out[col] = val
    return rows


def read_rows(path):
    """Rows from the header row (column C = "Vitzh") on - the form header above is never returned."""
    rows = read_all_rows(path)
    for i, r in enumerate(rows):
        if len(r) > 2 and r[2].strip() == HEADER_KEY:
            return rows[i:]
    raise ValueError("header row with %r not found" % HEADER_KEY)


def main(argv):
    if len(argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    rows = read_rows(argv[0])
    with open(argv[1], "w", newline="", encoding="utf-8") as f:
        csv.writer(f).writerows(rows)
    print("xlsx_to_csv: %d rows -> %s" % (len(rows), argv[1]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

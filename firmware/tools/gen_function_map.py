#!/usr/bin/env python3
"""Generate a FUNCTION_MAP skeleton from the final classification table.

The output is intentionally blank for new_file/new_symbol/test_ids; parallel
module work fills those columns as implementations and tests land.
"""
import csv
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / "shared" / "45_FINAL_CLASSIFICATION.tsv"
OUT = Path(__file__).resolve().parents[1] / "tests" / "FUNCTION_MAP.tsv"

FIELDS = [
    "addr", "module", "old_name", "classification", "confidence",
    "new_file", "new_symbol", "disposition", "feature_ids", "test_ids",
    "gap_id", "notes",
]


def disposition(cls: str) -> str:
    if cls in ("DJI-APP", "DJI-LIB"):
        return "reimplement"
    if cls.startswith("FRAME"):
        return "vendor"
    return "open"


def main() -> int:
    rows = list(csv.DictReader(SRC.open(encoding="utf-8"), delimiter="\t"))
    OUT.parent.mkdir(parents=True, exist_ok=True)
    with OUT.open("w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=FIELDS, delimiter="\t")
        w.writeheader()
        for r in rows:
            cls = r["class"]
            w.writerow({
                "addr": r["entry"],
                "module": r["module"],
                "old_name": r["name"],
                "classification": cls,
                "confidence": r["confidence"],
                "new_file": "",
                "new_symbol": "",
                "disposition": disposition(cls),
                "feature_ids": "",
                "test_ids": "",
                "gap_id": "" if cls != "UNKNOWN" else "TBD",
                "notes": r.get("adjudication_notes", ""),
            })
    print(f"wrote {OUT} ({len(rows)} rows)")
    return 0


if __name__ == "__main__":
    sys.exit(main())

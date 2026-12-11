#!/usr/bin/env python3
"""Mark command/telemetry matrix rows as implemented at module level."""
import csv
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CMD = ROOT / "tests" / "COMMAND_MATRIX.tsv"
TEL = ROOT / "tests" / "TELEMETRY_MATRIX.tsv"

CMD_MAP = {
    "AM": ("projects/am/src/am_commands.c", "am_cmd_table", "test_am_commands"),
    "FI": ("projects/fi/src/fi_commands.c", "fi_commands_handle", "test_fi_commands"),
    "PM": ("projects/pm/src/pm_commands.c", "pm_commands_dispatch", "test_pm_all"),
}
TEL_MAP = {
    "AM": ("projects/am/src/am_telemetry.c", "am_telemetry_*", "test_am_telemetry"),
    "FI": ("projects/fi/src/fi_report.c", "fi_report_*", "test_fi_report"),
    "PM": ("projects/pm/src/pm_commands.c", "pm_commands_send_*", "test_pm_all"),
}


def update(path: Path, mapping: dict) -> None:
    with path.open(encoding="utf-8") as f:
        rows = list(csv.DictReader(f, delimiter="\t"))
    fields = list(rows[0].keys())
    for row in rows:
        entry = mapping.get(row["module"])
        if entry is None:
            continue
        row["new_file"], row["new_symbol"], row["test_id"] = entry
        row["status"] = "implemented"
    with path.open("w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=fields, delimiter="\t")
        w.writeheader()
        w.writerows(rows)


def main() -> int:
    update(CMD, CMD_MAP)
    update(TEL, TEL_MAP)
    print("command/telemetry matrices marked implemented")
    return 0


if __name__ == "__main__":
    sys.exit(main())

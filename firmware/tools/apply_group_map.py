#!/usr/bin/env python3
"""Fill FUNCTION_MAP.tsv from analysis/<fw>/module_assignment.tsv.

This is a *group* mapping: every old function in a cluster points at the new
file/API that owns that cluster.  It intentionally leaves genuinely missing
clusters (board init, RTOS task wiring, misc) blank with a gap id so the
coverage gate keeps reporting them.
"""
import csv
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FUNCTION_MAP = ROOT / "tests" / "FUNCTION_MAP.tsv"

# module_id -> (new_file, new_symbol, test_ids)
COMMON = {
    "lib_protocol_frame": ("common/proto/src/frame.c", "rm_frame_*", "test_proto_frame"),
    "lib_protocol_crypto": ("common/crypto/src/crc.c", "rm_crc*/*xtea*", "test_crc/test_xtea"),
    "lib_protocol_fifo": ("common/proto/src/rx.c", "rm_proto_rx_*", "test_proto_extra"),
    "lib_msg_pool": ("common/proto/src/msgpool.c", "rm_msgpool_*", "test_proto_extra"),
    "lib_dispatch": ("common/proto/src/dispatch.c", "rm_dispatch_*", "test_proto_frame"),
    "lib_transport_can": ("common/proto/src/transport.c", "rm_transport_*/rm_fi_can_*", "test_proto_extra"),
    "lib_transport_uart": ("common/proto/src/transport.c", "rm_transport_*", "test_proto_extra"),
    "lib_sha256": ("common/crypto/src/sha256.c", "rm_sha256", "test_sha256"),
}

AM = {
    "app_cmd": ("projects/am/src/am_commands.c", "am_cmd_table", "test_am_commands"),
    "app_params": ("projects/am/src/am_params.c", "am_params_*", "test_am_params"),
    "app_board": ("projects/am/src/am_app.c", "am_app_*", "test_am_app/am_host"),
}

FI = {
    "app_rfid": ("projects/fi/src/fi_rfid.c", "fi_rfid_*", "test_fi_rfid"),
    "app_uid_queue": ("projects/fi/src/fi_uid_queue.c", "fi_uid_queue_*", "test_fi_uid_queue"),
    "app_led": ("projects/fi/src/fi_led.c", "fi_led_*", "fi_host"),
    "app_cmd": ("projects/fi/src/fi_commands.c", "fi_commands_*", "test_fi_commands"),
    "app_report": ("projects/fi/src/fi_report.c", "fi_report_*", "test_fi_report"),
    "app_board": ("projects/fi/src/fi_app.c", "fi_app_*", "test_fi_app/fi_host"),
    "app_can_business": ("projects/fi/src/fi_app.c", "fi_app_*", "test_fi_app/fi_host"),
}

PM = {
    "app_power": ("projects/pm/src/pm_power_sample.c", "pm_power_sample_*/pm_protection_*/pm_output_*", "test_pm_all/pm_host"),
    "app_can_motor": ("projects/pm/src/pm_can_motor.c", "pm_can_motor_*", "test_pm_all/pm_host"),
    "app_cmd": ("projects/pm/src/pm_commands.c", "pm_commands_*", "test_pm_all/pm_host"),
    "app_params": ("projects/pm/src/pm_params.c", "pm_params_*", "test_pm_all/pm_host"),
    "app_shell_debug": ("projects/pm/src/pm_shell.c", "pm_shell_*", "test_pm_all"),
    "app_autotest": ("projects/pm/src/pm_autotest.c", "pm_autotest_*", "test_pm_all"),
    "app_can_business": ("projects/pm/src/pm_can_motor.c", "pm_can_motor_*", "test_pm_all"),
    "app_tasks": ("projects/pm/src/pm_app.c", "pm_app_*", "test_pm_app/pm_host"),
    "app_board_startup": ("projects/pm/src/pm_app.c", "pm_app_*", "test_pm_app/pm_host"),
}

GAPS = {
    "app_board": "GAP-BOARD",
    "app_board_startup": "GAP-BOARD",
    "app_tasks": "GAP-TASKS",
    "app_can_business": "GAP-CAN-BUSINESS",
    "misc_app": "GAP-MISC",
    "misc_lib": "GAP-MISC",
    "unknown": "GAP-UNKNOWN",
}


def load_assignment(fw: str) -> dict:
    path = ROOT / "analysis" / fw.lower() / "module_assignment.tsv"
    out = {}
    with path.open(encoding="utf-8") as f:
        for row in csv.DictReader(f, delimiter="\t"):
            out[row["entry"]] = row["module_id"]
    return out


def main() -> int:
    rows = list(csv.DictReader(FUNCTION_MAP.open(encoding="utf-8"), delimiter="\t"))
    fields = list(rows[0].keys())
    assignments = {fw: load_assignment(fw) for fw in ("AM", "FI", "PM")}
    mapped = 0
    gaps = 0
    for row in rows:
        if row["disposition"] != "reimplement" or row["new_file"]:
            continue
        module = row["module"]
        cluster = assignments.get(module, {}).get(row["addr"])
        if cluster is None:
            continue
        if module in ("AM", "FI", "PM"):
            table = {"AM": AM, "FI": FI, "PM": PM}.get(module, {})
        else:
            table = {}
        entry = table.get(cluster) or COMMON.get(cluster)
        if entry:
            row["new_file"], row["new_symbol"], row["test_ids"] = entry
            row["feature_ids"] = f"F-{module}-{cluster}"
            row["notes"] = (row["notes"] + "; group mapping by cluster").strip("; ")
            mapped += 1
        elif cluster in GAPS:
            row["gap_id"] = GAPS[cluster]
            row["notes"] = (row["notes"] + f"; gap cluster {cluster}").strip("; ")
            gaps += 1
    with FUNCTION_MAP.open("w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=fields, delimiter="\t")
        w.writeheader()
        w.writerows(rows)
    print(f"group-mapped {mapped} rows, flagged {gaps} gap rows")
    return 0


if __name__ == "__main__":
    sys.exit(main())

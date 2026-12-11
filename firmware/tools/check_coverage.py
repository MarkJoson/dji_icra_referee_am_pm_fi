#!/usr/bin/env python3
"""Coverage gate for the reconstruction.

Reports whether every reimplement target has a file/symbol/test and whether
every command/telemetry row is still TODO. Exits non-zero while gaps remain.
"""
import csv
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FUNCTION_MAP = ROOT / "tests" / "FUNCTION_MAP.tsv"
COMMANDS = ROOT / "tests" / "COMMAND_MATRIX.tsv"
TELEMETRY = ROOT / "tests" / "TELEMETRY_MATRIX.tsv"


def read_tsv(path):
    with path.open(encoding="utf-8") as f:
        return list(csv.DictReader(f, delimiter="\t"))


def parse_int(text):
    try:
        return int(text, 0)
    except (TypeError, ValueError):
        return None


def main() -> int:
    strict_mode = "--strict" in sys.argv[1:]
    funcs = read_tsv(FUNCTION_MAP)
    cmds = read_tsv(COMMANDS)
    tels = read_tsv(TELEMETRY)
    reimpl = [r for r in funcs if r["disposition"] == "reimplement"]
    missing_file = [r for r in reimpl if not r["new_file"]]
    def file_exists(path):
        candidate = ROOT / path
        if candidate.is_file():
            return True
        # Some rows carry paths relative to RE_Modules (firmware/src/...).
        return (ROOT.parent / path).is_file()

    nonexistent_file = [
        r for r in reimpl if r["new_file"] and not file_exists(r["new_file"])
    ]
    missing_symbol = [r for r in reimpl if not r["new_symbol"]]
    missing_test_file = []
    empty_test_file = []
    seen_tests = set()
    for r in reimpl:
        for test_id in re.split(r"[\s,/]+", r["test_ids"]):
            if (not test_id) or (not test_id.startswith("test_")):
                continue
            test_path = ROOT / "tests" / "unit" / f"{test_id}.c"
            if not test_path.is_file():
                missing_test_file.append(r)
                break
            if test_id in seen_tests:
                continue
            seen_tests.add(test_id)
            try:
                body = test_path.read_text(encoding="utf-8", errors="ignore")
            except OSError:
                empty_test_file.append(r)
                continue
            has_main = ("main(" in body) or ("AM_TEST_CASE" in body)
            has_assert = any(marker in body for marker in
                             ("check(", "CHECK(", "assert", "fails", "FAIL"))
            if (len(body.strip()) == 0) or not (has_main and has_assert):
                empty_test_file.append(r)
    missing_symbol_source = []
    for r in reimpl:
        sym = r["new_symbol"]
        if (not sym) or ("*" in sym) or ("." in sym):
            continue
        path = ROOT / r["new_file"] if r["new_file"] else None
        if (path is not None) and (not path.is_file()):
            path = ROOT.parent / r["new_file"]
        if (path is None) or (not path.is_file()):
            continue
        try:
            text = path.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue
        if sym.strip() not in text:
            missing_symbol_source.append(r)
    missing_test = [r for r in reimpl if not r["test_ids"]]
    cmd_todo = [r for r in cmds if (r.get("status") or "todo") == "todo"]
    tel_todo = [r for r in tels if (r.get("status") or "todo") == "todo"]
    original = [r for r in funcs
                if r["classification"] in ("DJI-APP", "DJI-LIB")]

    print(f"FUNCTION_MAP rows: {len(funcs)}")
    print(f"  original DJI-APP/DJI-LIB denominator: {len(original)} "
          f"(expected 681)")
    print(f"  reimplement: {len(reimpl)}")
    print(f"  missing new_file: {len(missing_file)}")
    print(f"  nonexistent new_file path: {len(nonexistent_file)}")
    print(f"  missing new_symbol: {len(missing_symbol)}")
    print(f"  new_symbol absent from mapped file: "
          f"{len(missing_symbol_source)}")
    print(f"  test id file missing: {len(missing_test_file)}")
    print(f"  empty/assertion-free test files: {len(empty_test_file)}")
    print(f"  missing test_ids: {len(missing_test)}")
    wildcard = [r for r in reimpl if "*" in r["new_symbol"]]
    gaps = [r for r in funcs if r.get("gap_id")]
    empty_cmd_len = [r for r in cmds if not r.get("min_len") and not r.get("max_len")]
    bad_len = []
    for r in cmds:
        lo = parse_int(r.get("min_len"))
        hi = parse_int(r.get("max_len"))
        if (lo is None) or (hi is None) or (lo < 0) or (hi < lo) or (hi > 0x200):
            bad_len.append(r)
    orig_keys = [(r["module"], r["addr"]) for r in original]
    cmd_keys = [(r["module"], r["cmd_id"].lower()) for r in cmds]
    dup_orig = len(orig_keys) - len(set(orig_keys))
    dup_cmd = len(cmd_keys) - len(set(cmd_keys))
    print(f"  wildcard new_symbol (group mapping): {len(wildcard)}")
    print(f"  gap_id rows (explicit remaining gaps): {len(gaps)}")
    print(f"COMMAND_MATRIX rows: {len(cmds)}; todo: {len(cmd_todo)}; "
          f"untyped lengths: {len(empty_cmd_len)}; invalid lengths: {len(bad_len)}; "
          f"duplicate ids: {dup_cmd}")
    print(f"TELEMETRY_MATRIX rows: {len(tels)}; todo: {len(tel_todo)}")
    print(f"original duplicate addresses: {dup_orig}")

    if missing_file:
        print("\nFirst missing new_file rows:")
        for r in missing_file[:10]:
            print(f"  {r['module']} {r['addr']} {r['old_name']}")
    if cmd_todo:
        print("\nFirst command TODO rows:")
        for r in cmd_todo[:10]:
            print(f"  {r['module']} {r['cmd_id']}")
    if tel_todo:
        print("\nFirst telemetry TODO rows:")
        for r in tel_todo[:10]:
            print(f"  {r['module']} {r['id']}")

    complete = not (missing_file or missing_symbol or missing_test or cmd_todo or tel_todo)
    module_counts = {
        m: sum(1 for r in cmds if r["module"] == m) for m in ("AM", "FI", "PM")
    }
    a5_305 = [r for r in cmds
              if r["module"] == "PM" and r["cmd_id"].lower() == "0x305"]
    a5_305_ok = (len(a5_305) == 1 and
                 parse_int(a5_305[0].get("min_len")) == 10 and
                 parse_int(a5_305[0].get("max_len")) == 14)
    command_set_ok = (len(cmds) == 72 and module_counts ==
                      {"AM": 31, "FI": 10, "PM": 31} and a5_305_ok)
    print(f"command set: {'PASS' if command_set_ok else 'INCOMPLETE'} "
          f"{module_counts}")
    group_ok = (complete and not nonexistent_file and
                not missing_symbol_source and not missing_test_file and
                not empty_test_file and command_set_ok)
    strict = (group_ok and not wildcard and not gaps and not empty_cmd_len and
              not bad_len and dup_cmd == 0 and
              dup_orig == 0 and (len(reimpl) == 657) and
              len(original) == 681)
    print(f"\ncoverage: {'GROUP-PASS' if group_ok else 'INCOMPLETE'}")
    print(f"strict per-function/typed-command: "
          f"{'PASS' if strict else 'INCOMPLETE'}")
    # Group-pass keeps the implementation loop usable; --strict is the
    # acceptance mode and must fail while any per-function gap remains.
    return 0 if (strict if strict_mode else group_ok) else 1


if __name__ == "__main__":
    sys.exit(main())

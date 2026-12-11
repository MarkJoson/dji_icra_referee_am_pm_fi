#!/usr/bin/env python3
"""Negative mutations for the coverage gate.

Each case copies the source tree, applies one mutation, and requires the
non-strict gate to fail.  This proves that an empty test, a deleted symbol, or
a changed command registration domain is not silently accepted.
"""
import csv
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
IGNORE = shutil.ignore_patterns("build", "vendor", ".git", "__pycache__")


def run_gate(tree: Path) -> int:
    script = tree / "tools" / "check_coverage.py"
    return subprocess.run([sys.executable, str(script)], cwd=tree,
                          stdout=subprocess.DEVNULL,
                          stderr=subprocess.DEVNULL).returncode


def copy_tree(dst: Path) -> Path:
    tree = dst / "firmware"
    shutil.copytree(ROOT, tree, ignore=IGNORE)
    return tree


def mutate_empty_test(tree: Path) -> None:
    (tree / "tests" / "unit" / "test_sha256.c").write_text("",
                                                            encoding="utf-8")


def mutate_missing_symbol(tree: Path) -> None:
    map_path = tree / "tests" / "FUNCTION_MAP.tsv"
    with map_path.open(encoding="utf-8") as f:
        rows = list(csv.DictReader(f, delimiter="\t"))
    row = next(r for r in rows
               if r["disposition"] == "reimplement"
               and "*" not in r["new_symbol"] and r["new_symbol"])
    path = tree / row["new_file"]
    if not path.is_file():
        path = tree.parent / row["new_file"]
    text = path.read_text(encoding="utf-8")
    path.write_text(text.replace(row["new_symbol"], "removed_symbol", 1),
                    encoding="utf-8")


def mutate_command_domain(tree: Path) -> None:
    path = tree / "tests" / "COMMAND_MATRIX.tsv"
    with path.open(encoding="utf-8") as f:
        rows = list(csv.DictReader(f, delimiter="\t"))
    fields = list(rows[0].keys())
    changed = False
    for row in rows:
        if row["module"] == "AM" and not changed:
            row["module"] = "FI"
            changed = True
    with path.open("w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=fields, delimiter="\t",
                           lineterminator="\n")
        w.writeheader()
        w.writerows(rows)


def main() -> int:
    failures = 0
    with tempfile.TemporaryDirectory() as tmp:
        tree = copy_tree(Path(tmp))
        if run_gate(tree) != 0:
            print("FAIL: baseline gate does not pass")
            failures += 1

    for name, mutate in (("empty test", mutate_empty_test),
                         ("deleted symbol", mutate_missing_symbol),
                         ("command domain", mutate_command_domain)):
        with tempfile.TemporaryDirectory() as tmp:
            tree = copy_tree(Path(tmp))
            mutate(tree)
            if run_gate(tree) == 0:
                print(f"FAIL: gate accepts mutation: {name}")
                failures += 1

    print(f"coverage selftest: {'PASS' if failures == 0 else 'FAIL'}")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())

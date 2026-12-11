#!/usr/bin/env python3
"""Negative mutations for the coverage gate.

Each case copies the source tree, applies one mutation, and requires the
non-strict gate to fail.  This proves that an empty test, a deleted symbol, or
a changed command registration domain is not silently accepted.
"""
import csv
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def run_gate(tree: Path) -> subprocess.CompletedProcess:
    script = tree / "firmware" / "tools" / "check_coverage.py"
    return subprocess.run([sys.executable, str(script)], cwd=tree,
                          stdout=subprocess.PIPE, text=True)


def copy_tree(dst: Path) -> Path:
    tree = dst / "RE_Modules"
    for name in ("common", "projects", "tests"):
        shutil.copytree(ROOT / name, tree / name)
    tools_dir = tree / "firmware" / "tools"
    tools_dir.mkdir(parents=True)
    shutil.copy2(Path(__file__).with_name("check_coverage.py"), tools_dir)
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
    baseline = run_gate(ROOT)
    if baseline.returncode != 0:
        print(baseline.stdout)
        return 1

    failures = 0
    for mutate, diagnostic in (
        (mutate_empty_test, r"empty/assertion-free test files: [1-9]"),
        (mutate_missing_symbol, r"new_symbol absent from mapped file: [1-9]"),
        (mutate_command_domain, r"command set: INCOMPLETE"),
    ):
        with tempfile.TemporaryDirectory() as tmp:
            tree = copy_tree(Path(tmp))
            mutate(tree)
            result = run_gate(tree)
            if result.returncode != 1 or not re.search(diagnostic, result.stdout):
                print(f"FAIL: {mutate.__name__} did not report {diagnostic}")
                print(result.stdout)
                failures += 1

    print(f"coverage selftest: {'PASS' if failures == 0 else 'FAIL'}")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())

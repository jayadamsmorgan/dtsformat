#!/usr/bin/env python3

from __future__ import annotations

import subprocess
import sys
from pathlib import Path


def run_case(exe: Path, fixtures: Path, case_name: str) -> None:
    case_dir = fixtures / case_name
    source = case_dir / "input.dts"
    expected = (case_dir / "expected.dts").read_text()
    config = case_dir / ".dtsformat"
    completed = subprocess.run(
        [str(exe), "--config", str(config), str(source)],
        check=True,
        text=True,
        capture_output=True,
    )
    if completed.stdout != expected:
        raise AssertionError(
            f"{case_name} mismatch\n--- expected ---\n{expected}\n--- actual ---\n{completed.stdout}"
        )


def main() -> int:
    exe = Path(sys.argv[1])
    if not exe.is_absolute():
        exe = (Path.cwd() / exe).resolve()
    fixtures = Path(sys.argv[2]) / "fixtures"
    for case in sorted(p.name for p in fixtures.iterdir() if p.is_dir()):
        run_case(exe, fixtures, case)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Check that launch_px.sh, run with no environment variables, passes the launch-file defaults.

``check_px_parameter_contract.py`` already keeps the launch file and the C++ defaults in sync.
This script closes the remaining gap: the values ``launch_px.sh`` passes by default (the values
the robot actually runs with) must equal the launch-file defaults, so that ``ros2 launch`` or
``ros2 run`` without the script behaves the same way.

It runs ``launch_px.sh`` with ``PX_LAUNCH_DRY_RUN=1`` (prints ``name:=value`` instead of starting
ROS) in a clean environment, then compares each argument with the launch file.
"""

from __future__ import annotations

import argparse
import importlib.util
import os
import subprocess
import sys
from pathlib import Path

DEFAULT_SCRIPT = Path("SeamlessTrack/launch_px.sh")
DEFAULT_LAUNCH = Path("SeamlessTrack/src/px3_launch/launch/px3_system_launch.py")
# Paths that depend on where the repository is checked out.
IGNORED = frozenset({"save_dir", "trt_cache_dir"})


def _load_contract_module():
    path = Path(__file__).resolve().parent / "check_px_parameter_contract.py"
    spec = importlib.util.spec_from_file_location("px_contract", path)
    assert spec and spec.loader
    module = importlib.util.module_from_spec(spec)
    sys.modules.setdefault(spec.name, module)
    spec.loader.exec_module(module)
    return module


def parse_dry_run(output: str) -> dict[str, str]:
    """Parse ``name:=value`` lines printed by ``PX_LAUNCH_DRY_RUN=1``."""
    args: dict[str, str] = {}
    for line in output.splitlines():
        name, sep, value = line.strip().partition(":=")
        if sep and name and " " not in name:
            args[name] = value
    return args


def run_dry(script: Path) -> dict[str, str]:
    env = {
        "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
        "HOME": "/tmp",
        "PX_LAUNCH_DRY_RUN": "1",
    }
    proc = subprocess.run(
        ["bash", str(script)], env=env, capture_output=True, text=True, check=False
    )
    if proc.returncode != 0:
        raise RuntimeError(f"{script} failed in dry-run mode:\n{proc.stderr}")
    return parse_dry_run(proc.stdout)


def compare(passed: dict[str, str], launch_defaults: dict[str, object], coerce) -> list[str]:
    problems: list[str] = []
    for name, raw in sorted(passed.items()):
        if name in IGNORED:
            continue
        if name not in launch_defaults:
            problems.append(f"{name}: passed by launch_px.sh but not declared in the launch file")
            continue
        if coerce(raw) != launch_defaults[name]:
            problems.append(
                f"{name}: launch_px.sh passes {raw!r}, launch file default is "
                f"{launch_defaults[name]!r}"
            )
    return problems


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--repo-root", type=Path, default=Path("."))
    args = ap.parse_args(argv)
    contract = _load_contract_module()
    root = args.repo_root
    passed = run_dry(root / DEFAULT_SCRIPT)
    arguments, _ = contract.extract_launch_contract(root / DEFAULT_LAUNCH)
    defaults = {name: arg.default for name, arg in arguments.items()}
    problems = compare(passed, defaults, contract._coerce_text_default)
    if problems:
        print("launch_px.sh defaults differ from the launch file:")
        for p in problems:
            print(f"  - {p}")
        return 1
    print(f"launch_px.sh defaults match the launch file ({len(passed)} arguments checked)")
    return 0


if __name__ == "__main__":
    sys.exit(main())

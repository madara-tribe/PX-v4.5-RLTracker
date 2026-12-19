from __future__ import annotations

import importlib.util
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MODULE_PATH = ROOT / "ci_checks" / "check_launch_sh_defaults.py"
SPEC = importlib.util.spec_from_file_location("launch_sh_defaults", MODULE_PATH)
assert SPEC and SPEC.loader
mod = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = mod
SPEC.loader.exec_module(mod)


class LaunchShDefaultsTest(unittest.TestCase):
    def test_parse_dry_run(self) -> None:
        out = "INFO: control KP=0.15\nxmax:=150.0\npredict_enable:=true\n"
        self.assertEqual(mod.parse_dry_run(out), {"xmax": "150.0", "predict_enable": "true"})

    def test_compare_reports_mismatch_and_ignores_paths(self) -> None:
        contract = mod._load_contract_module()
        problems = mod.compare(
            {"xmax": "150.0", "kd_yaw": "0.10", "save_dir": "/anywhere", "extra": "1"},
            {"xmax": 180.0, "kd_yaw": 0.1},
            contract._coerce_text_default,
        )
        self.assertEqual(len(problems), 2)
        self.assertTrue(any(p.startswith("xmax:") for p in problems))
        self.assertTrue(any(p.startswith("extra:") for p in problems))

    def test_repository_defaults_match(self) -> None:
        self.assertEqual(mod.main(["--repo-root", str(ROOT)]), 0)


if __name__ == "__main__":
    unittest.main()

"""SeamlessTrack/bench/px45_compare.py（PX4.5 の段階 5 の集計と判定）のテスト。仮の CSV で判定の分岐を見る。"""

from __future__ import annotations

import csv
import importlib.util
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BENCH = ROOT / "SeamlessTrack" / "bench"
sys.path.insert(0, str(BENCH))
SPEC = importlib.util.spec_from_file_location("px45_compare", BENCH / "px45_compare.py")
assert SPEC and SPEC.loader
mod = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = mod
SPEC.loader.exec_module(mod)

COLS = ["first_frame", "loop_ms", "detected", "yaw_err_deg", "pitch_err_deg", "cmd_x_deg",
        "cmd_y_deg", "session_id", "to_watch", "frame_age_ms", "residual_x_deg", "policy_ms"]  # fmt: skip


def write(d: Path, name: str, yaw: float, changes: int, n: int = 300, lost: int = 0) -> None:
    """n フレーム（30 Hz、10 秒）。横のずれは yaw で一定、横の整数の指令は changes 回変わる。"""
    with open(d / name, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(COLS)
        for i in range(n):
            cmd = 90 + (i * changes) // n
            w.writerow([1 if i == 0 else 0, 33.3, 1, yaw, 0.1, cmd, 90, 1,
                        1 if (lost and i == n - 1) else 0, 50, 0.0, 0.2])  # fmt: skip


class Px45CompareTest(unittest.TestCase):
    def run_dir(self, files: dict[str, tuple[float, int]]) -> str:
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            for name, (yaw, ch) in files.items():
                write(d, name, yaw, ch)
            groups, skipped = mod.collect(str(d))
            self.assertEqual(skipped, [])
            lines = []
            if {k[0] for k in groups} & {"rl03", "rl05", "rl"}:
                lines += mod.judge_scale(groups, "rl0" if ("rl0", "s1") in groups else "live")
            lines += mod.judge_compare(groups)
            return "\n".join(lines)

    def base(self) -> dict[str, tuple[float, int]]:
        return {"live_s1_a.csv": (0.5, 20), "fin_s2_a.csv": (2.2, 150), "fin_s3_a.csv": (1.5, 120)}

    def test_pass(self) -> None:
        files = self.base() | {"rl_s1_a.csv": (0.5, 25), "rl_s2_a.csv": (2.0, 160),
                               "rl_s3_a.csv": (1.7, 120)}  # fmt: skip
        out = self.run_dir(files)
        self.assertIn("**判定: 合格**", out)

    def test_s3_exception_is_accepted(self) -> None:
        files = self.base() | {"rl_s1_a.csv": (0.5, 25), "rl_s2_a.csv": (2.0, 160),
                               "rl_s3_a.csv": (2.3, 120)}  # fmt: skip
        out = self.run_dir(files)
        self.assertIn("S3 は例外", out)
        self.assertIn("**判定: 合格**", out)

    def test_s3_redo_when_worse_than_dead_zone(self) -> None:
        files = self.base() | {"rl_s1_a.csv": (0.5, 25), "rl_s2_a.csv": (2.0, 160),
                               "rl_s3_a.csv": (2.6, 120)}  # fmt: skip
        self.assertIn("**判定: やり直し**", self.run_dir(files))

    def test_s1_rate_fails(self) -> None:
        files = self.base() | {"rl_s1_a.csv": (0.5, 40), "rl_s2_a.csv": (2.0, 160),
                               "rl_s3_a.csv": (1.5, 120)}  # fmt: skip
        self.assertIn("**判定: 不合格**", self.run_dir(files))

    def test_scale_step(self) -> None:
        files = {"rl0_s1_a.csv": (0.5, 20), "rl0_s2_a.csv": (4.5, 180),
                 "rl03_s1_a.csv": (0.5, 28), "rl03_s2_a.csv": (3.5, 180),
                 "rl05_s1_a.csv": (0.5, 40), "rl05_s2_a.csv": (3.0, 180)}  # fmt: skip
        out = self.run_dir(files)
        self.assertRegex(out, r"\| 0\.3 \|.*\| 合格 \|")
        self.assertRegex(out, r"\| 0\.5 \|.*不合格: S1 の揺れ")

    def test_runs_are_averaged(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            write(d, "fin_s2_a.csv", 2.0, 100)
            write(d, "fin_s2_b.csv", 3.0, 100)
            write(d, "not_a_record.csv", 1.0, 1)  # 決まりに合う名前なので読む（設定 not）
            groups, _ = mod.collect(str(d))
            self.assertAlmostEqual(groups[("fin", "s2")]["yaw_mean"], 2.5)
            self.assertEqual(len(groups[("fin", "s2")]["runs"]), 2)


if __name__ == "__main__":
    unittest.main()

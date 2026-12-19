#!/usr/bin/env python3
"""予測つき PD の正解データを作る（px-mujoco の PredictivePD を、そのまま動かして出力を記録する）。

  python tests/gen_predictive_pd_golden.py /path/to/px-mujoco
  # px-mujoco はシミュレーターの非公開のリポジトリ（PX4.5 の中には無い）

作るもの: tests/data/predictive_pd_golden_*.csv（C++ の tests/predictive_pd_parity.cpp が読む）。
px-mujoco の PredictivePD を変えたら、これを作り直して C++ を合わせること。
"""

import csv
import sys
from pathlib import Path

import numpy as np

CASES = {
    # 名前: (PredictivePD の引数, 乱数の種, 角速度の目安 °/s, 検出の取りこぼし率, 見失いを入れるか)
    "default": (dict(), 0, 25.0, 0.1, True),
    "tuned": (
        dict(
            lead_s=0.2197, accel_sigma=80.0, meas_sigma=0.9, max_offset_deg=4.0, reset_after_s=0.5
        ),
        1,
        40.0,
        0.2,
        True,
    ),
    "yaw_only": (dict(lead_s=0.13, axes=(True, False)), 2, 30.0, 0.05, False),
}


def make_rows(seed: int, speed: float, miss_rate: float, with_lost: bool, n: int = 600):
    rng = np.random.default_rng(seed)
    t, rows = 100.0, []
    pos = np.array([90.0, 90.0])
    vel = np.array([speed, speed * 0.2])
    cmd = pos.copy()
    lost_until = -1.0
    for i in range(n):
        t += float(rng.uniform(0.025, 0.045))  # 処理の終わりの時刻（揺れあり）
        if i % 97 == 0:
            vel = vel * -1.0 + rng.normal(0, 3.0, 2)
        pos = pos + vel * 0.033
        if with_lost and i in (150, 340):
            lost_until = t + 0.6  # 0.6 秒の見失い（reset_after_s を超える）
        detected = (t >= lost_until) and (rng.random() > miss_rate)
        cap = np.round(cmd)
        err = pos - cap + rng.normal(0, 0.5, 2)
        if detected:
            cmd = cmd + np.clip(0.3 * err, -3, 3)
        rows.append((t, int(detected), float(cap[0]), float(cap[1]), float(err[0]), float(err[1])))
    return rows


def main(root: Path, out_dir: Path) -> None:
    sys.path.insert(0, str(root))
    from pxrl.baselines import PredictivePD

    out_dir.mkdir(parents=True, exist_ok=True)
    for name, (kw, seed, speed, miss, lost) in CASES.items():
        pd = PredictivePD(**kw)
        p = dict(
            lead_s=pd.lead,
            accel_sigma=pd.kf[0].q ** 0.5,
            meas_sigma=pd.kf[0].r ** 0.5,
            max_offset_deg=pd.max_off,
            reset_after_s=pd.reset_after,
        )
        yaw, pitch = pd.axes
        path = out_dir / f"predictive_pd_golden_{name}.csv"
        with open(path, "w", newline="") as f:
            f.write("# lead_s,accel_sigma,meas_sigma,max_offset_deg,reset_after_s,yaw,pitch\n")
            f.write(
                "# " + ",".join(repr(float(v)) for v in p.values()) + f",{int(yaw)},{int(pitch)}\n"
            )
            w = csv.writer(f)
            w.writerow(["t", "detected", "cap_x", "cap_y", "err_x", "err_y", "off_x", "off_y"])
            for t, det, cx, cy, ex, ey in make_rows(seed, speed, miss, lost):
                ctx = {
                    "t": t,
                    "obs": {
                        "detected": bool(det),
                        "servo_at_capture_deg": (cx, cy),
                        "yaw_err_deg": ex,
                        "pitch_err_deg": ey,
                    },
                }
                dec = pd(ctx)
                ox, oy = (float(v) for v in dec["err_offset"]) if dec else (0.0, 0.0)
                w.writerow(
                    [repr(t), det, repr(cx), repr(cy), repr(ex), repr(ey), repr(ox), repr(oy)]
                )
        print("wrote", path)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(Path(sys.argv[1]), Path(__file__).parent / "data")

#!/usr/bin/env python3
"""
px45_compare.py — PX4.5 の段階 5（実機で RL）の記録を集計し、判定する（標準ライブラリのみ）

  python3 bench/px45_compare.py bench/results/2026-12-20                 # 表と判定
  python3 bench/px45_compare.py bench/results/2026-12-20 --out summary.md

記録の名前は docs/data/real/README.md の決まり: <設定>_<場面>_<回>.csv
  設定: live = PD、fin = 予測つき PD（PX4.4 の既定）、rl0 / rl03 / rl05 / rl = 方策の倍率 0 / 0.3 / 0.5 / 1.0
  場面: s1（静止）、s2（普通の歩行）、s3（ゆっくり歩行）など。回: a、b、c

数字の出し方は bench/summarize.py の tracking_for() と同じ（横のずれは検出したフレームの平均と 95% 値、
指令の変化はサーボに送る整数が変わった回数 / 秒）。同じ設定・場面の回は平均する。

判定（docs/px45_stage5_todo.md）:
  5-2 倍率を上げる : 方策の倍率ごとに、S1 の横の指令の変化が基準（--base。既定は rl0、無ければ live）の
                     1.5 倍以内、S1 で WATCH に戻っていない、S2 の横のずれが基準より悪くない
  5-3 比べる       : 基準 1 = S2・S3 の横のずれが予測つき PD（fin）+ 0.3° 以内（S3 は例外。
                     RL が fin より死帯 1.0° 以上悪ければ「やり直し」）
                     基準 2 = S1 の横の指令の変化が PD（live）の 1.5 倍以内
"""

import argparse
import glob
import os
import re
import statistics
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from summarize import col, load, tracking_for  # noqa: E402

NAME = re.compile(r"^(?P<setting>[a-z0-9]+)_(?P<scene>[a-z0-9]+)_(?P<run>[a-z0-9]+)\.csv$")
SCALE = {"rl0": 0.0, "rl03": 0.3, "rl05": 0.5, "rl": 1.0}
LABEL = {
    "live": "PD",
    "fin": "予測つき PD（PX4.4 の既定）",
    "rl0": "方策 倍率 0（= PD）",
    "rl03": "方策 倍率 0.3",
    "rl05": "方策 倍率 0.5",
    "rl": "RL（PX4.5、倍率 1.0）",
}
TOL_DEG = 0.3  # 基準 1 の許容（2 m で 1 cm）
DEAD_ZONE_DEG = 1.0  # やり直しの条件（RL の土台の PD の死帯）
RATE_RATIO = 1.5  # 基準 2


def mean(v):
    v = [x for x in v if x == x]  # nan を除く
    return statistics.mean(v) if v else float("nan")


def per_file(path):
    _, _, rows = load(path, keep_first_frame=True)
    t = tracking_for(rows, distance_m=2.0)
    if t is None:
        return None
    res = [abs(x) for x in col(rows, "residual_x_deg")]
    pol = col(rows, "policy_ms")
    t["residual_x_mean"] = mean(res) if res else float("nan")
    t["policy_ms_mean"] = mean([x for x in pol if x > 0]) if pol else float("nan")
    t["policy_ms_max"] = max(pol) if pol else float("nan")
    return t


def collect(d):
    """{(設定, 場面): {"runs": [...], 指標: 平均}}"""
    groups = {}
    skipped = []
    for p in sorted(glob.glob(os.path.join(d, "*.csv"))):
        m = NAME.match(os.path.basename(p))
        if not m:
            skipped.append(os.path.basename(p))
            continue
        t = per_file(p)
        if t is None:
            skipped.append(os.path.basename(p))
            continue
        key = (m["setting"], m["scene"])
        groups.setdefault(key, {"runs": []})["runs"].append((m["run"], t))
    for g in groups.values():
        runs = [t for _, t in g["runs"]]
        for k in ("yaw_mean", "yaw_p95", "changes_x_per_s", "changes_y_per_s", "det_rate",
                  "residual_x_mean", "policy_ms_mean"):  # fmt: skip
            g[k] = mean([t[k] for t in runs])
        g["policy_ms_max"] = max((t["policy_ms_max"] for t in runs), default=float("nan"))
        g["to_watch"] = sum(t["to_watch"] or 0 for t in runs)
    return groups, skipped


def f(v, nd=2):
    return "-" if v != v else f"{v:.{nd}f}"


def get(groups, setting, scene, key):
    g = groups.get((setting, scene))
    return float("nan") if g is None else g[key]


def table(groups):
    lines = [
        "| 設定 | 場面 | 回 | 横のずれ 平均 / 95% | 指令の変化 横 / 縦（回/秒） | 検出率 | WATCH に戻った | "
        "補正 平均 | 推論 平均 / 最大 |",
        "| --- | --- | --- | --- | --- | --- | --- | --- | --- |",
    ]
    order = list(LABEL)
    for (s, sc), g in sorted(groups.items(), key=lambda kv: (order.index(kv[0][0])
                                                            if kv[0][0] in order else 99, kv[0][1])):  # fmt: skip
        lines.append(
            f"| {s} | {sc} | {len(g['runs'])} | {f(g['yaw_mean'])}° / {f(g['yaw_p95'])}° | "
            f"{f(g['changes_x_per_s'], 1)} / {f(g['changes_y_per_s'], 1)} | "
            f"{f(100 * g['det_rate'], 0)}% | {g['to_watch']} | {f(g['residual_x_mean'])}° | "
            f"{f(g['policy_ms_mean'])} / {f(g['policy_ms_max'])} ms |"
        )
    return lines


def judge_scale(groups, base):
    """5-2: 倍率ごとの判定"""
    out = [f"## 5-2 倍率を上げる（基準 = {base}: {LABEL.get(base, base)}）", ""]
    b_rate = get(groups, base, "s1", "changes_x_per_s")
    b_s2 = get(groups, base, "s2", "yaw_mean")
    if b_rate != b_rate:
        return out + [f"基準の S1（{base}_s1_*.csv）が無いので判定しない。", ""]
    out += [
        "| 倍率 | S1 指令の変化（基準比） | S1 で WATCH | S2 横のずれ（基準） | 判定 |",
        "| --- | --- | --- | --- | --- |",
    ]
    for s in ("rl03", "rl05", "rl"):
        if (s, "s1") not in groups:
            continue
        rate = get(groups, s, "s1", "changes_x_per_s")
        lost = groups[(s, "s1")]["to_watch"]
        s2 = get(groups, s, "s2", "yaw_mean")
        ok_rate = rate <= RATE_RATIO * b_rate
        ok_s2 = s2 != s2 or b_s2 != b_s2 or s2 <= b_s2 + TOL_DEG
        ok = ok_rate and lost == 0 and ok_s2
        why = [] if ok else [w for w, c in (("S1 の揺れ", not ok_rate), ("見失い", lost != 0),
                                            ("S2 が悪化", not ok_s2)) if c]  # fmt: skip
        out.append(
            f"| {SCALE[s]} | {f(rate, 1)} 回/秒（{f(rate / b_rate)} 倍、上限 {RATE_RATIO} 倍） | {lost} | "
            f"{f(s2)}°（{f(b_s2)}°） | {'合格' if ok else '不合格: ' + '、'.join(why)} |"
        )
    out += [
        "",
        "目で見た揺れ（止まった人の前、端への張りつき）は数字に出にくいので、撮ったときのメモと合わせて判定する。",
        "",
    ]
    return out


def judge_compare(groups):
    """5-3: PD・予測つき PD・RL の比較（実機版の F3）と PX4.4 との比較表"""
    out = ["## 5-3 比べる（実機版の F3）", ""]
    need = [("live", "s1"), ("fin", "s2"), ("fin", "s3"), ("rl", "s1"), ("rl", "s2"), ("rl", "s3")]
    missing = [f"{a}_{b}" for a, b in need if (a, b) not in groups]
    if missing:
        out += [f"足りない記録があるので判定しない: {', '.join(missing)}", ""]
    else:
        rows = []
        verdict = "合格"
        for sc in ("s2", "s3"):
            rl, fin = get(groups, "rl", sc, "yaw_mean"), get(groups, "fin", sc, "yaw_mean")
            diff = rl - fin
            if diff <= TOL_DEG:
                v = "満たす"
            elif sc == "s3" and diff < DEAD_ZONE_DEG:
                v = "満たさない（S3 は例外として受け入れる）"
            elif sc == "s3":
                v = "**やり直し**（予測つき PD より死帯 1.0° 以上悪い）"
                verdict = "やり直し"
            else:
                v = "満たさない"
                verdict = "不合格" if verdict == "合格" else verdict
            rows.append(f"| 基準 1 {sc.upper()} | RL {f(rl)}°、予測つき PD {f(fin)}°（差 {diff:+.2f}°、"
                        f"許容 +{TOL_DEG}°） | {v} |")  # fmt: skip
        rl1, pd1 = (
            get(groups, "rl", "s1", "changes_x_per_s"),
            get(groups, "live", "s1", "changes_x_per_s"),
        )
        ok2 = rl1 <= RATE_RATIO * pd1
        if not ok2 and verdict == "合格":
            verdict = "不合格"
        rows.append(f"| 基準 2 S1 | RL {f(rl1, 1)} 回/秒、PD {f(pd1, 1)} 回/秒（{f(rl1 / pd1)} 倍、"
                    f"上限 {RATE_RATIO} 倍） | {'満たす' if ok2 else '満たさない'} |")  # fmt: skip
        out += [
            "| 基準 | 値 | 判定 |",
            "| --- | --- | --- |",
            *rows,
            "",
            f"**判定: {verdict}**",
            "",
        ]
    out += ["## PX4.4 との比較（実機、2 m）", "",
            "| 制御 | S1 指令の変化 | S2 横のずれ | S3 横のずれ | WATCH に戻った |",
            "| --- | --- | --- | --- | --- |"]  # fmt: skip
    for s in ("live", "fin", "rl"):
        if not any(k[0] == s for k in groups):
            continue
        lost = sum(g["to_watch"] for k, g in groups.items() if k[0] == s)
        out.append(f"| {LABEL[s]} | {f(get(groups, s, 's1', 'changes_x_per_s'), 1)} 回/秒 | "
                   f"{f(get(groups, s, 's2', 'yaw_mean'))}° | {f(get(groups, s, 's3', 'yaw_mean'))}° | "
                   f"{lost} |")  # fmt: skip
    return out + [""]


def main():
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument("dir", help="記録のフォルダ（bench/results/<日付> か docs/data/real/<日付>）")
    ap.add_argument("--base", default=None, help="5-2 の基準の設定（既定: rl0、無ければ live）")
    ap.add_argument("--out", default=None, help="Markdown を書くファイル（既定は画面だけ）")
    a = ap.parse_args()

    groups, skipped = collect(a.dir)
    if not groups:
        print(f"{a.dir}: <設定>_<場面>_<回>.csv の記録が無い", file=sys.stderr)
        return 1
    base = a.base or ("rl0" if ("rl0", "s1") in groups else "live")
    lines = [f"# 段階 5 の集計: {a.dir}", "", *table(groups), ""]
    if skipped:
        lines += [
            f"読まなかったファイル（名前が決まりと違う、または古い形式）: {', '.join(skipped)}",
            "",
        ]
    settings = {k[0] for k in groups}
    if settings & {"rl03", "rl05", "rl"}:
        lines += judge_scale(groups, base)
    if settings & {"live", "fin", "rl"}:
        lines += judge_compare(groups)
    text = "\n".join(lines)
    print(text)
    if a.out:
        with open(a.out, "w", encoding="utf-8") as fp:
            fp.write(text + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

# 予測つき PD

PX4.4 の既定の制御。PD の式(Kp・Kd・死帯・`MAX_STEP`)はそのままで、誤差に「人の角速度 × 先読みの時間」を足してから PD に渡す。カメラからサーボまでの遅れ(約 200 ms)の間に人が進む分を、先回りして狙う。
`PREDICT=false` で PD だけに戻る。2 つの呼び方と値は `docs/CONVENTIONS.md` の 1 節。図での説明は `predictive_pd_explained.pdf`。

## 動き(検出したフレーム)

1. 撮影時の指令角(`servo_at_capture`。指令の履歴から `servo_lag_ms` だけ前の値を引く)+ 誤差 = 人の絶対角
2. 絶対角を軸ごとのカルマンフィルタ(等速度)に入れ、3 フレーム以上たまったら、推定した速度 × `predict_lead_s` を補正にする(±`predict_max_offset_deg` で制限)
3. 誤差 + 補正を、死帯の判定、D 項、増分のすべてに使う
4. 検出できない時間が `predict_reset_after_s` を超えたら初期化。DETECT に入るたびにも初期化
5. 縦の軸は、`predict_pitch=false`(既定)なら補正を足さない(フィルタは回す)

## パラメータ

| `launch_px.sh` | px2 のパラメータ | 既定 | 意味 |
| --- | --- | --- | --- |
| `PREDICT` | `predict_enable` | `true` | 有効にするか。`false` で PD だけ(`KD` 0.3、`DEAD_ZONE` 1.0 に戻る) |
| `PREDICT_LEAD_S` | `predict_lead_s` | `0.12` | 先読みの時間(秒)。大きいと止まった人の前で揺れ、小さいと歩く人に遅れる |
| `PREDICT_PITCH` | `predict_pitch` | `false` | 縦にも先読みを足すか |
| `SERVO_LAG_MS` | `servo_lag_ms` | `167`(`PREDICT=false` なら 0) | 撮影時の指令角を引くための遅れ。カメラ 140 + シリアル 2 + PWM の半周期 10 + サーボの応答 5 + 10(目安) |
| — | `predict_accel_sigma` | `150.0` | 人の加速度のばらつき(°/s²)。フィルタの雑音 |
| — | `predict_meas_sigma` | `0.6` | 誤差の測定のばらつき(°) |
| — | `predict_max_offset_deg` | `10.0` | 補正の上限(°) |
| — | `predict_reset_after_s` | `0.3` | この時間、検出が無ければフィルタを初期化 |

予測つき PD のときの `KD` は 0.10、`DEAD_ZONE` は 1.2°(`launch_px.sh` が `PREDICT` に合わせて既定を変える)。

## 値を決めた実機の比較(2026-12-11)

同じ日に、同じ線(2.0 m)と台の向きで撮った。横の目標は主点。生の記録は `docs/data/real/2026-12-11/`(ファイル名の対応は同じフォルダの README)。

| 設定 | S1 指令の変化 | 立っている 12 秒の指令の変化(横 / 縦) | S2 横の誤差 | S3 横の誤差 |
| --- | --- | --- | --- | --- |
| PD | 2.8 回/秒 | 0 / 5 回 | 4.27°(約 15 cm) | 3.15°(約 11 cm) |
| 予測つき、先読み 0.18 秒、横と縦 | 6.9 回/秒 | 25 / 61 回 | 1.74°(約 6 cm) | 1.52°(約 5 cm) |
| 予測つき、先読み 0.12 秒、横と縦 | 6.5 回/秒 | 1 / 56 回 | 2.06°(約 7 cm) | 1.90°(約 7 cm) |
| **予測つき、先読み 0.12 秒、横だけ(既定)** | **4.4 回/秒** | **0 / 19 回** | **2.18°(約 8 cm)** | **1.51°(約 5 cm)** |

cm は 2 m 先での換算。

- 0.18 秒(シミュレーションで調整した値)は、止まった人の前で横の指令が ±2° ほど揺れた。枠の細かい揺れを速度と見なすため。0.12 秒で消えた
- 縦の先読みは、枠の上下の揺れ(呼吸、枠の高さの揺れ)で縦の指令を揺らした。S1〜S3 は横に動く場面なので、縦は先読みしない
- 既定の設定は、合格の目安(S2・S3 の誤差が PD より小さい、S1 の指令の変化が PD の 2 倍以内、見失い 0)をすべて満たした

## コードの場所

| 場所 | 中身 |
| --- | --- |
| `src/px2/include/control/predictive_pd.hpp` | 等速度のカルマンフィルタ(軸ごと)と、補正を出す `PredictivePd`。ROS にも OpenCV にも依存しない |
| `src/px2/include/control/tracking_controller.hpp` | 1 フレーム分の制御。DETECT に入るときの初期化、補正を誤差に足してから死帯の判定と PD へ、検出しないフレームで `onMiss` |
| `src/px2/src/px2_params.cpp` | パラメータの宣言(`predict_*`、`servo_lag_ms`) |
| `src/px2/src/px2_node.cpp` | 撮影時の指令角を履歴から引いて制御に渡す。CSV の `pred_off_x_deg` / `pred_off_y_deg`(`io/timing_csv.hpp`) |
| `src/px3_launch/launch/px3_system_launch.py` | launch 引数(`predict_*`) |
| `launch_px.sh` | `PREDICT`、`PREDICT_LEAD_S`、`PREDICT_PITCH`、`PREDICT` に合わせた `KD`・`DEAD_ZONE`・`SERVO_LAG_MS` の既定 |
| `src/px2/tests/` | Python の実装との一致テスト(`predictive_pd_parity.cpp`、正解データ 3 つ、作り直しの `gen_predictive_pd_golden.py`) |

## 確かめていること

- 一致テスト: シミュレーター(px-mujoco)の Python の実装との差は最大 3.8e-14(3 ケース、各 600 周期。見失いでの初期化、補正の上限、片軸だけ有効を含む)。手順は `docs/03_commands.md`
- `ci_checks/check_px_parameter_contract.py`(launch と C++ の宣言の一致)、clang-format 14.0.6、ruff

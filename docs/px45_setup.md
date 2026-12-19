# PX4.5 の作り方と、ビルド・テストのコマンド

> **2026-12-19: px-mujoco(シミュレーターと学習のコード)を、このリポジトリから外して非公開のリポジトリに分けた。**
> 下の px-mujoco の記述は分ける前の記録。px2 のテストに要る正解データ(`SeamlessTrack/src/px2/tests/data/policy_*`)と方策の ONNX はここに残っているので、
> px2 のビルドとテストは px-mujoco が無くても動く。px-mujoco のコマンドは、非公開のリポジトリの作業コピーで実行する。

PX4.5 は、PX4.4 の今の `main`(2026-12-12 の px2 の整理を含む)を写し、px-mujoco(pxsim と pxrl)を入れたリポジトリ。
RL の段階 4(`px-mujoco/docs/RL-Todo.md`)の 4-3(リポジトリを作る)、4-4(px2 に方策を動かす仕組み)、
4-5(C++ と Python の一致)をここで行った。作成 2026-12-16。
**テストの手順とコマンドは [px45_test_todo.md](px45_test_todo.md)**(To-do の形)。

実行する場所の印は `03_commands.md` と同じ: 🖥 Mac、🟩 Jetson(コンテナの外)、🐳 コンテナの中。

## 1. PX4.4 から変えたこと

4-3 では px2 と px3 の動きを何も変えていない。4-4 で方策を動かす仕組みを足したが、**方策を指定しなければ(既定)PX4.4 と同じ動き**(launch の既定値は予測つき PD のまま。Docker も同じ)。

| 変えたもの | 中身 |
| --- | --- |
| `px-mujoco/`(新規) | px-mujoco(`px-mujoco-2026-12-15b.zip`)をそのまま入れた。pxsim、pxrl、configs、data、docs、tests、tools、scripts |
| `px-mujoco/runs/` | 次のものだけ持ってきて git に入れる(`px-mujoco/.gitignore`)。ほかの runs は入れない |
| `.github/workflows/px-mujoco-tests.yaml`(新規) | px-mujoco の `pytest`(CPU。PyTorch は CPU 版) |
| `README.md`、`README_jp.md` | 題名を v4.5 にし、最初に「作業中」の注、構成・CI・文書の表に px-mujoco を足した。結果の表などは v4.4 のまま |
| `pyproject.toml`、`uv.lock` | 名前を `px4-5-rl-tracker` に。ruff の対象から `px-mujoco` を外した(別の Python 環境のため)。名前を変えたので `uv lock` で作り直した |
| `SeamlessTrack/src/px2/tests/gen_predictive_pd_golden.py` | 使い方の説明に、リポジトリの中の px-mujoco を使う書き方を足した(中身は同じ) |
| `px-mujoco/README.md` | 0 節の「今の状態」と runs の扱いを書き換えた |

`px-mujoco/runs/` に入れたもの:

| 場所 | 中身 |
| --- | --- |
| `runs/rl/lstm_distill_v2_s1/` | **実機に載せる方策**(生徒 v2 種 1)。`policy.pt`、`meta.json`、`metrics.csv` |
| `runs/rl/lstm_s0/`、`lstm_s1/` | その先生(PPO の LSTM)。蒸留のやり直しと、アンサンブルの評価に使う |
| `runs/baselines/pd_best.json` | 比べる相手(調整した PD、予測つき PD(シミュレーション最良))。評価に要る |
| `runs/eval/judge_v2/` | 判定用の評価(評価の種 10、2 m) |
| `runs/eval/judge_v2_d{1.5,3.0,4.0}/` | 距離を変えた評価(参考) |

### 4-4・4-5 で足したもの

| 場所 | 中身 |
| --- | --- |
| `px2/include/control/residual_obs.hpp`(新規) | 方策の観測(LSTM 14 個)。`pxrl/env.py` の `obs_spec()`・`ObsBuilder` と同じ並び・計算。ROS も ONNX Runtime も使わない |
| `px2/include/control/tracking_controller.hpp` | 観測に使う `previewPdDelta()`(状態を変えずに PD の増分を見る)と `lastDetectionTimeS()` を足した。制御そのものは変えていない |
| `px2/include/policy/policy_contract.hpp`(新規) | ONNX のメタデータと px2 の設定の照合。1 つでも違えば起動を止める(下の表) |
| `px2/include/policy/residual_policy.hpp`、`src/residual_policy.cpp`(新規) | ONNX Runtime(CPU、1 スレッド)で方策を動かす。LSTM の h, c を持ち、DETECT に入るたびに 0 に戻す |
| `px2/src/px2_node.cpp`、`px2_node.h` | 起動のときに方策を読み照合(`loadPolicy`)。毎フレーム、制御の前に観測を作って推論し、補正を `TrackingInput::residual_deg` に入れる(`applyPolicy`)。DETECT に入るたびに観測の履歴と LSTM の状態を消す |
| `px2/src/px2_params.cpp`、`px2_params.hpp` | パラメータ `policy_path`(空 = 使わない)、`policy_scale`(0〜1、既定 0.3) |
| `px2/include/io/timing_csv.hpp` | CSV の末尾に 9 列: `t_det_s`、`since_det_s`(この 2 つは秒の小数 6 桁)、`box_w_px`、`box_h_px`、`residual_x_deg`、`residual_y_deg`、`policy_ms`、`action_x`、`action_y`。前の 29 列はそのまま |
| `launch_px.sh`、`px3_system_launch.py` | 変数 `POLICY`、`POLICY_SCALE`。`POLICY` を指定して `PREDICT` を指定しなければ `PREDICT=false`(KD 0.3、DEAD_ZONE 1.0) |
| `px2/tests/policy_contract_check.cpp`、`policy_replay.cpp`(新規)と `tests/data/policy_*` | 4-4・4-5 のテスト。`policy_replay` は ONNX Runtime なし(観測と制御)でも、あり(推論も)でもビルドできる |
| `px2/CMakeLists.txt` | px2 に `residual_policy.cpp`。テストを 4 件足した(合わせて 10 件) |
| `px-mujoco/pxrl/export.py` | ONNX のメタデータに、学習したときの土台の値(下の表)と約束の版 `contract = px-residual-policy/1` を入れる。ONNX Runtime 1.14 で読めるよう IR を 8 以下、opset 17 以下にする |
| `px-mujoco/tools/gen_policy_golden.py`(新規) | 4-5 の正解データを作る。シミュレーターで方策を動かし、px2 の CSV と同じ列に観測・行動・補正を書く(S1、S2、S3、S6、REENTER、S2 の倍率 0.3) |
| `px-mujoco/tests/test_policy_golden.py`(新規) | 正解データが今の Python と合うか(Python を変えたときに気づくため) |

起動のときに比べる値(ONNX のメタデータ ⇔ px2 の設定。違えば理由をすべてログに出して止まる):

| メタデータ | px2 の設定 | 生徒 v2 種 1 の値 |
| --- | --- | --- |
| `contract` | — | `px-residual-policy/1` |
| `arch`、`state_dim`、`obs_spec` | `control/residual_obs.hpp` の並び | lstm、64、14 個 |
| `action_mode`、`residual_max_deg` | 残差型だけ、max_step 以下 | residual、1.5 |
| `deployable` | — | true(実機の計測で合わせたシミュレーションで学習) |
| `control.predict` | `predict_enable`(`PREDICT`) | false |
| `control.kp` / `control.kd` / `control.dead_zone_deg` | `KP` / `KD` / `DEAD_ZONE`(両軸) | 0.15 / 0.3 / 1.0 |
| `control.max_step_deg` / `control.lost_timeout_s` | `MAX_STEP` / `LOST_TIMEOUT` | 3.0 / 1.0 |
| `control.residual_in_dead_zone` | 案 A(px2 は常に false) | false |
| `control.yaw_target` | `YAW_TARGET` | principal |
| `rig.x_deg`、`rig.y_deg` | 可動範囲と中心 | 30〜150(90)、50〜130(90) |
| `camera.size_px` | `ACTIVE_W`、`ACTIVE_H` | 1920、1080 |

この照合は `RL_improvement_proposals.md` の改良 2c(メタデータの約束)の最小の形。4-4 の前の「決めること」だったが、PX4.4 の既定(Kd 0.10、死帯 1.2、予測あり)のまま方策を動かす事故を防ぐのに要るので入れた。道具でまとめて比べる 2d は入れていない。

そのまま残したもの:
- タグ `v4.4` と、PX4.4 のリポジトリ。PX4.4 は今のまま置いておく(`v4.4.1` のタグは付けない。2026-12-16 に決定)
- 実機の記録が 2 か所にある: `docs/data/real/`(px2 のテストが読む)と `px-mujoco/data/real/`(pxsim が読む)。中身は同じ(`docs/` の方にだけ README がある)。片方を変えたら、もう片方にも写す
- C++ のコメントにある「PX4.4 の既定」は、既定値が PX4.4 と同じという意味なので直していない

## 1b. px-mujoco を外した(2026-12-19、段階 5 のあと)

| ファイル | 変えたこと |
| --- | --- |
| `px-mujoco/` | 消した(非公開のリポジトリへ)。PX4.5 に残すのは、方策の ONNX とメタデータ、正解データ(`SeamlessTrack/src/px2/tests/data/policy_*`)、実機の記録(`docs/data/real/`) |
| `.github/workflows/px-mujoco-tests.yaml` | 消した。px2 のテスト(`colcon-build`)は Python を使わないので、そのまま動く |
| `pyproject.toml` | ruff の除外から `px-mujoco` を消した |
| `README.md`、`README_jp.md` | 「作業中」の注を、v4.5 の節(仕組みの図、実機の結果、結論)に置き換えた。構成・CI・文書の表から px-mujoco を消した |
| `SeamlessTrack/src/px2/tests/gen_predictive_pd_golden.py`、`SeamlessTrack/bench/px45_*` | 説明の中の px-mujoco の場所を直した(中身は同じ) |
| `SeamlessTrack/src/px2/CMakeLists.txt` | 段階 5 の記録(`docs/data/real/2026-12-19`)のテストを 5 件足した: PD・予測つき PD の流し直し、倍率 0.3・0.5・1.0 の方策の流し直し。CI の `colcon test` は 18 件(コンテナでは記録が見えないので 6 件のまま) |
| `docs/data/real/2026-12-19/`(新規) | 段階 5 の記録 33 本と、台が低かった 1 回目の 6 本(`rig_low/`) |

px-mujoco の正解データを作り直すとき(非公開の作業コピーで): `python tools/gen_policy_golden.py --out <PX4.5>/SeamlessTrack/src/px2/tests/data`。

## 2. git に入れる(🖥 Mac)

PX4.4 の履歴を残したまま、PX4.5 の新しいリポジトリにする。zip は `.git` を含まないので、PX4.4 を写してから中身を置き換える。

```bash
# 1) PX4.4 を写す(PX4.4 のフォルダはそのまま)
cd ~/work                                         # 置き場所は手元に合わせる
git clone git@github.com:madara-tribe/PX-v4.4-JetsonTracker.git PX-v4.5-RLTracker
cd PX-v4.5-RLTracker
git log --oneline -1                              # 今の main(2026-12-12 の整理のあと)であること

# 2) zip の中身で置き換える(.git は残す)
unzip -q ~/Downloads/PX-v4.5-RLTracker.zip -d /tmp/px45
rsync -a --delete --exclude .git /tmp/px45/PX-v4.5-RLTracker/ ./
git status --short | head -30                     # px-mujoco/ と、1 節の表のファイルだけが変わっていること

# 3) 1 回目のコミットを作り、GitHub の新しいリポジトリに送る
git add -A
git commit -m "PX4.5: start from PX4.4 main, add px-mujoco, run the residual RL policy in px2 (4-3, 4-4, 4-5)"
git remote set-url origin git@github.com:madara-tribe/PX-v4.5-RLTracker.git   # 先に GitHub で空のリポジトリを作る
git push -u origin main
```

- `rsync --delete` は、zip に無いファイルを消す。PX4.4 の `.gitignore` で除いていた重いファイル(`yolo11.onnx`、エンジン)はクローンには無いので消えない
- リポジトリの名前 `PX-v4.5-RLTracker` は仮。変えるなら、README の題名と、この文書の名前も合わせて変える

## 3. テスト

テストの手順・コマンド・合格の目安は **[px45_test_todo.md](px45_test_todo.md)**(A: 手元、B: Jetson、C: GitHub Actions、D: 終わったら)。
作業環境で確かめた結果も、その E 節にある。

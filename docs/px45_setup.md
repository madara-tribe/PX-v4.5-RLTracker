# PX4.5 で PX4.4 から変えたことと、ビルド・テストのコマンド

PX4.5 は、PX4.4 の `main`(2026-12-12 の px2 の整理を含む)に、学習した RL の方策を px2 で動かす仕組みを足したもの。作成 2026-12-16。
**テストの手順とコマンドは [px45_test_todo.md](px45_test_todo.md)**(To-do の形)。実機で方策を動かした記録と結論は [px45_stage5_todo.md](px45_stage5_todo.md)。

実行する場所の印は `03_commands.md` と同じ: 🖥 Mac、🟩 Jetson(コンテナの外)、🐳 コンテナの中。

## 1. PX4.4 から変えたこと

4-3 では px2 と px3 の動きを何も変えていない。4-4 で方策を動かす仕組みを足したが、**方策を指定しなければ(既定)PX4.4 と同じ動き**(launch の既定値は予測つき PD のまま。Docker も同じ)。

| 変えたもの | 中身 |
| --- | --- |
| `README.md`、`README_jp.md` | 題名を v4.5 にし、v4.5 の節(仕組みの図、実機の結果、結論、シミュレーションの再生の GIF)を足した。それより後は v4.4 の内容のまま |
| `pyproject.toml`、`uv.lock` | 名前を `px4-5-rl-tracker` に。名前を変えたので `uv lock` で作り直した |
| `docs/data/real/2026-12-16/`、`2026-12-19/` | 方策を動かした実機の記録(段階 4 の補正 0、段階 5) |

### 4-4・4-5 で足したもの

| 場所 | 中身 |
| --- | --- |
| `px2/include/control/residual_obs.hpp`(新規) | 方策の観測(LSTM 14 個)。学習のときと同じ並び・計算。ROS も ONNX Runtime も使わない |
| `px2/include/control/tracking_controller.hpp` | 観測に使う `previewPdDelta()`(状態を変えずに PD の増分を見る)と `lastDetectionTimeS()` を足した。制御そのものは変えていない |
| `px2/include/policy/policy_contract.hpp`(新規) | ONNX のメタデータと px2 の設定の照合。1 つでも違えば起動を止める(下の表) |
| `px2/include/policy/residual_policy.hpp`、`src/residual_policy.cpp`(新規) | ONNX Runtime(CPU、1 スレッド)で方策を動かす。LSTM の h, c を持ち、DETECT に入るたびに 0 に戻す |
| `px2/src/px2_node.cpp`、`px2_node.h` | 起動のときに方策を読み照合(`loadPolicy`)。毎フレーム、制御の前に観測を作って推論し、補正を `TrackingInput::residual_deg` に入れる(`applyPolicy`)。DETECT に入るたびに観測の履歴と LSTM の状態を消す |
| `px2/src/px2_params.cpp`、`px2_params.hpp` | パラメータ `policy_path`(空 = 使わない)、`policy_scale`(0〜1、既定 0.3) |
| `px2/include/io/timing_csv.hpp` | CSV の末尾に 9 列: `t_det_s`、`since_det_s`(この 2 つは秒の小数 6 桁)、`box_w_px`、`box_h_px`、`residual_x_deg`、`residual_y_deg`、`policy_ms`、`action_x`、`action_y`。前の 29 列はそのまま |
| `launch_px.sh`、`px3_system_launch.py` | 変数 `POLICY`、`POLICY_SCALE`。`POLICY` を指定して `PREDICT` を指定しなければ `PREDICT=false`(KD 0.3、DEAD_ZONE 1.0) |
| `px2/tests/policy_contract_check.cpp`、`policy_replay.cpp`(新規)と `tests/data/policy_*` | 4-4・4-5 のテスト。正解データ `tests/data/policy_golden_*.csv` は、学習に使ったシミュレーターで方策を動かし、px2 の CSV と同じ列に観測・行動・補正を書いたもの(S1、S2、S3、S6、追跡 2 回、S2 の倍率 0.3)。`policy_replay` は ONNX Runtime なし(観測と制御)でも、あり(推論も)でもビルドできる |
| `px2/CMakeLists.txt` | px2 に `residual_policy.cpp`。テストを足した(CI で 18 件、コンテナでは実機の記録が見えないので 6 件) |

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

この照合は、PX4.4 の既定(Kd 0.10、死帯 1.2、予測あり)のまま方策を動かす事故を防ぐために入れた。

そのまま残したもの:
- タグ `v4.4` と、PX4.4 のリポジトリ。PX4.4 は今のまま置いておく(`v4.4.1` のタグは付けない。2026-12-16 に決定)
- C++ のコメントにある「PX4.4 の既定」は、既定値が PX4.4 と同じという意味なので直していない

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
git status --short | head -30                     # 1 節の表のファイルだけが変わっていること

# 3) 1 回目のコミットを作り、GitHub の新しいリポジトリに送る
git add -A
git commit -m "PX4.5: start from PX4.4 main, run the residual RL policy in px2 (4-3, 4-4, 4-5)"
git remote set-url origin git@github.com:madara-tribe/PX-v4.5-RLTracker.git   # 先に GitHub で空のリポジトリを作る
git push -u origin main
```

- `rsync --delete` は、zip に無いファイルを消す。PX4.4 の `.gitignore` で除いていた重いファイル(`yolo11.onnx`、エンジン)はクローンには無いので消えない
- リポジトリの名前 `PX-v4.5-RLTracker` は仮。変えるなら、README の題名と、この文書の名前も合わせて変える

## 3. テスト

テストの手順・コマンド・合格の目安は **[px45_test_todo.md](px45_test_todo.md)**(A: 手元、B: Jetson、C: GitHub Actions、D: 終わったら)。
作業環境で確かめた結果も、その E 節にある。

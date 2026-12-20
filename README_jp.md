# PX v4.5 — RL Tracker

> **完了(タグ `v4.5`)。** PX にはこれ以上手を入れない。道具とやり方はほかのロボットに持っていく。

**v4.5 は、PX v4.4 に強化学習(RL)の制御を足したもの。** MuJoCo のシミュレーターで学習した小さな LSTM の方策が、
PD の動きに 1 フレーム最大 ±1.5° の補正を足す(残差型の RL)。方策は px2 の中で Jetson の CPU で動く(ONNX Runtime、1 フレーム 0.18 ms)。
`POLICY` を指定しなければ v4.4 と同じ動きで、既定は v4.4 の予測つき PD のまま。v4.5 の節のあとの内容は v4.4 のもの。

![シミュレーションの再生: 歩く人を追う RL(実線)と PD(点線・半透明)](docs/media/px_sim_S2M_rl_vs_pd.gif)

*シミュレーション(MuJoCo)の再生。場面 S2M: 人が 2 m 先の線の上を 0.74 m/s で往復する。
中央: パン・チルトの台、カメラの視野、人。実線が RL(実機に載せた方策)、点線・半透明が PD。
左: 横・縦の誤差、指令とサーボの角度、方策の補正。左下: カメラの画像(IR 風)と検出枠。
この 1 本の横のずれの平均は RL 2.91°、PD 4.04°(映していない予測つき PD は 1.13°)。
[動画(MP4)](https://github.com/madara-tribe/PX-v4.5-RLTracker/releases/download/v4.5/px_sim_S2M_rl_vs_pd.mp4)*

## v4.5: 実機で残差型の RL を動かす

```
MuJoCo のシミュレーター ──▶ PPO の先生 ──▶ 蒸留した LSTM の生徒 ──▶ ONNX と約束(メタデータ) ──▶ px2(C++、ONNX Runtime の CPU)
 実機の記録で合わせた       (PD に補正を     (入力 14 → 64 → LSTM 64     (PD の値、死帯、可動範囲、       起動のときに約束を照合し、
 (遅れ、検出の揺れ、          足す)           → 出力 2)                    カメラの大きさ)                  PD の 1 歩に補正を足す)
  歩く速さ)
                                  C++ と Python の一致のテスト: 観測、推論、補正、指令角
```

シミュレーターと学習のコード(MuJoCo、PPO、蒸留)は、別の非公開のリポジトリにある。このリポジトリにあるのは、実機で動くもの:
方策(`SeamlessTrack/src/px2/tests/data/policy_v2_s1.onnx` とメタデータ)、それを動かす C++、テスト、実機の記録。

実機での確かめ(2026-12-19、人まで 2.0 m。詳しくは [docs/px45_stage5_todo.md](docs/px45_stage5_todo.md)):

1. **補正の倍率を 0 → 0.3 → 0.5 → 1.0 と上げる。** 倍率ごとに、止まった人の前で揺れない、見失わない、S2 のずれが PD より悪くない、を確かめた。すべて合格
2. **性能テスト: 人にカメラを向け続けられるか。** できた。倍率 1.0 で 9 本(S1〜S3 を 3 回ずつ)、見失い 0、検出できたフレーム 100%、目で見ても問題なく追えた
3. **PD、v4.4 の既定と精度を比べる**(27 本、すべて同じ日):

| 制御 | S1 止まった人の前の指令の変化 | S2 普通に歩く(横のずれ) | S3 ゆっくり歩く(横のずれ) | 見失い |
|---|---|---|---|---|
| PD | 2.8 回/秒 | 4.35°(約 15 cm) | 3.44°(約 12 cm) | 0 |
| 予測つき PD(v4.4 の既定) | 3.7 回/秒 | **2.20°(約 8 cm)** | **2.20°(約 8 cm)** | 0 |
| **RL(v4.5、倍率 1.0)** | 3.7 回/秒 | 3.77°(約 13 cm) | 3.35°(約 12 cm) | 0 |

シミュレーション(同じ 2 m の場面、遅れ 140 ms、種 10)では、同じ方策が S2 2.61°・S3 1.93° で、PD は 6.92°・3.87° だった。
実機では、普通に歩く場面で PD より良く(−0.58°、−13%)、ゆっくり歩く場面では PD とほぼ同じ。予測つき PD には届かなかったので、既定は予測つき PD のままにする。

**シミュレーションとの差の原因。** 実機では、方策が学習で見たことのない入力を受けていた。

- 縦の角度は台の高さで変わる。台がシミュレーションより低いと(指令角 84〜90° のところが 97〜109°)、方策は下向きの補正を足し続けた(約 7.5° × 倍率)。台をシミュレーションと同じ 1.00 m にすると消えた
- 人の箱の幅が、シミュレーションの約 2 倍だった(画像の幅の 18%。シミュレーションは 9%。高さは合っている)。横の補正が小さいまま(行動の大きさの平均 0.20。シミュレーションは 0.68)。記録の箱の幅をシミュレーションの範囲に縮めて流し直すと 0.53〜0.63 に戻る(閉じたループではないので参考)

次の手は、人の幅、台の高さ、チルトをばらつかせて学習し直し、これらの入力が学習の範囲に入るようにすること。それで予測つき PD を超えられるかは、まだ試していない。

動かし方: `POLICY=policies/policy_v2_s1.onnx POLICY_SCALE=1.0 ./launch_px.sh`(コマンドとテスト: [docs/px45_setup.md](docs/px45_setup.md))。
px2 は方策のメタデータを自分の PD の設定と比べ、違えば起動を止める。

---

**Jetson Orin Nano で動く、夜間の人物追尾システム。** PIR センサーで起動し、IR カメラの映像から YOLO11n で人を見つけ
（TensorRT FP16、**前処理・後処理込みで 1 フレーム 10.3 ms、約 97 FPS**）、Arduino で動かすパン・チルトの台でカメラを人に向け続ける。
ROS 2 Humble を Docker で動かす。C++。


## 結果

Jetson Orin Nano 8GB（JetPack 6.2.1、TensorRT 10.3）、YOLO11n 640×640、オフライン計測。

| 推論 | 1 フレームの時間 | スループット | mAP50-95（COCO val の person） |
|---|---|---|---|
| CPU（ONNX Runtime 1.14） | 約 88 ms | 約 11 FPS | _未計測_ |
| TensorRT FP32 | GPU 計算 8.6 ms | — | _未計測_ |
| **TensorRT FP16** | **GPU 計算 5.4 ms、前処理・後処理込み 10.3 ms**（前処理 3.7 + 推論 6.6 + 後処理 0.02） | **約 97 FPS** | _未計測_ |
| TensorRT INT8 | _未計測_ | _未計測_ | _未計測_ |

カメラは 30 fps（1 フレーム 33 ms）なので、TensorRT にしてからはループの速さの上限を決めているのはカメラ。

実機での追尾（2026-12-11 に、2 つの制御を同じ日に計測。人まで 2.0 m、ループ 31 Hz）:

| 項目 | PD だけ（`PREDICT=false`） | 予測つき PD（既定） |
|---|---|---|
| カメラからサーボまでの遅延 | 約 200 ms（人が動いてからカメラが動き出すまで。その後は約 100 °/s） | 同じ |
| 横のずれの平均、S1 静止 | 0.66°（約 2 cm） | 0.65°（約 2 cm） |
| 横のずれの平均、S2 普通の歩行 | 4.27°（約 15 cm） | **2.18°（約 8 cm）、−49%** |
| 横のずれの平均、S3 ゆっくり歩行 | 3.15°（約 11 cm） | **1.51°（約 5 cm）、−52%** |
| 止まった人の前の指令の変化（S1） | 2.8 回/秒 | 4.4 回/秒 |
| 見失い（WATCH に戻ること） | 0 | 0 |

ずれは、px2 が計算する校正の主点（`YAW_TARGET=principal`）と枠の中心の横の角度を、検出できたフレームで平均したもの（S1 は立つ位置まで
歩いて来る部分を含む）。PD だけは S1 1 回、S2・S3 各 3 回。予測つき PD は各 1 回、先読み 0.12 秒、KD 0.10、死帯 1.2°、横だけ。

cm は 2 m 先での換算（[docs/CONVENTIONS.md](docs/CONVENTIONS.md)）。詳しい数値は [docs/02_experiment_data.md](docs/02_experiment_data.md)、生の CSV は [docs/data/real/](docs/data/real/README.md)、予測つき PD は [docs/predictive_pd.md](docs/predictive_pd.md)。

残っていること（詳しくは [docs/IDS.md](docs/IDS.md)）: ID 追跡（別の人に乗り換えない。段階 11）、720p を既定にする・person 専用モデル・シリアル受信の修正（段階 10）、配線の強化（段階 8）。

## システム構成

```
PIR (SB612B) ─▶ Arduino D2 ──Telemetrix──▶ px3 ──PIR の状態──▶ px2: WATCH ─(PIR が HIGH)─▶ DETECT_TRACK
IR カメラ 1920×1080 @ 30 fps ─▶ 読み取りスレッド（最新の 1 枚だけ）─▶ px2
px2: YOLO11n（TensorRT FP16 / FP32 または ONNX Runtime CPU）─▶ ずれ → 角度 ─▶ [予測（任意）] ─▶ 増分 PD ─▶ px3
px3 ──Telemetrix──▶ Arduino D10 / D9 ─▶ パン / チルトのサーボ
                    Jetson Orin Nano · ROS 2 Humble（Docker）
```

## v4.3 からの改良

| | v4.3 SensorField（Pattern-C） | v4.4 Jetson Tracker |
|---|---|---|
| 計算機 | Ubuntu PC、CPU で推論 | **Jetson Orin Nano 8GB**（エッジデバイス） |
| 推論 | ONNX Runtime CPU | **TensorRT FP16 / FP32**、または ONNX Runtime CPU を起動時に選べる（`PROVIDER`） |
| 1 フレームの時間 | — | FP16 で前処理・後処理込み 10.3 ms（CPU は約 88 ms） |
| カメラ | 制御ループの中で読む | 別スレッドで読み、最新の 1 枚だけを使う（遅延が減る）。暗くても 30 fps を保つ（`CAM_FIXED_FPS`、`CAP_BUFFER=2`） |
| 予測 | — | 予測つき PD（`PREDICT`、既定）：軸ごとの等速度のカルマンフィルタで人の角速度を推定し、`PREDICT_LEAD_S` だけ先読みした分を誤差に足して、カメラからサーボまでの遅れを補う。Python の実装との一致をテストで確認 |
| PIR での起動 | 立ち上がりで判定（取りこぼすことがあった） | 今の値で判定し、HIGH の間は起動する（F25）。再起動までの待ち時間あり |
| WATCH に戻る条件 | 検出なしが N フレーム続いたら | 検出なしが `LOST_TIMEOUT` 秒続いたら |
| ROS 2 / コンテナ | Foxy、x86 の Docker | Humble、L4T（JetPack r36.4）の Docker |
| 計測 | — | ベンチマーク（`SeamlessTrack/bench/`）と、フレームごとの時間を記録する CSV（`TIMING_CSV`） |
| 修正 | — | コードレビューで見つけた課題 28 個のうち 23 個を修正し、実機で確認（F01〜F27） |

以前のバージョン: [v4.3](https://github.com/madara-tribe/PX-v4.3-SensorField) ·
[v4.2](https://github.com/madara-tribe/PX-v4.2-SeamlessTrack) ·
[v4.1](https://github.com/madara-tribe/PX-v4.1-SmoothTrack) ·
[v4.0](https://github.com/madara-tribe/PX-v4.0-DeepTrack)

## PX evolution

| Version | What changed | Hardware |
|---|---|---|
| v4.0 DeepTrack | First end-to-end pipeline: YOLOv7-tiny + MiDaS depth → 1-axis servo | PC, USB camera, Arduino |
| v4.1 SmoothTrack | Pixel-to-angle control (no depth model), SORT tracker, ACK handshake | PC, Logitech Brio, Arduino |
| v4.2 SeamlessTrack | 2-axis pan-tilt, servo node rewritten in C++, WATCH ↔ DETECT_TRACK state machine | PC, Logitech Brio, Arduino |
| v4.3 SensorField | PIR wake-up, day/night patterns (A/B/C), CI and simulation tests | PC, Brio or IR camera, Arduino, PIR |
| v4.4 Jetson Tracker | Runs on Jetson Orin Nano, TensorRT FP16 (about 10 ms per frame) | Jetson Orin Nano, IR camera, Arduino, PIR |
| **v4.5 RL Tracker (this repo)** | MuJoCo で学習した残差型の RL の方策(LSTM)を PD に足す。Jetson の CPU で 0.18 ms | v4.4 と同じ |

- 配線は [docs/WIRING.md](docs/WIRING.md) · English: [README.md](README.md)

---
## 構成

```
Docker/            Docker イメージ（Dockerfile, docker_enter.sh, Makefile, pir_setup_udev/）
SeamlessTrack/     ROS 2 ワークスペース（コンテナ内で /ros2_ws/work）
  src/             システム本体（px2: 推論・制御 / px3: サーボ・PIR / px3_launch / custom_msgs）
  build_px.sh      ビルド
  launch_px.sh     起動
  make_engines.sh  TensorRT エンジンを作る
  bench/           推論速度の計測
  engines/         TensorRT エンジン（git に入れない）
scripts/           Jetson 本体で使うスクリプト（初期設定、性能モード、イメージ保存 など）
calibration/       PIR・サーボの確認と、カメラの内部パラメータ（calib_result_ir.yaml）を作る道具（Jetson 本体で実行。run_camera_calib.sh）
ci_checks/         CI のチェック（run_local.sh で手元でも実行できる）
docs/              配線、実験データ、コマンド集、決まりごと、番号の一覧、実機の記録（data/real/）、過去の記録
```

---

## 動作環境

| 項目 | 値 |
|---|---|
| ボード | Jetson Orin Nano 開発キット（8GB） |
| JetPack | 6.2.x（L4T R36、Ubuntu 22.04） |
| Docker イメージ | `px-jetson:latest`（l4t-jetpack r36.4.0 + ROS 2 Humble + OpenCV 4.5.4 + ONNX Runtime 1.14.1 CPU + TensorRT 10.3） |
| カメラ | ELP IR USB カメラ（32e4:9230）、1920x1080 @ 30 fps |
| マイコン | Arduino（Telemetrix）、USB シリアル `/dev/ttyACM0` |
| センサー | PIR（SB612B）、サーボ 2 個（パン・チルト） |

---

## 構築（初回だけ）

### 1. Jetson 本体の準備
```bash
git clone https://github.com/madara-tribe/PX-v4.4-JetsonTracker.git ~/PX4 && cd ~/PX4
./scripts/jetson_setup.sh        # 時刻、Docker・シリアル・カメラの権限、カメラの udev
# 一度ログアウトして入り直す
./scripts/check_devices.sh       # カメラ・Arduino・権限の確認
```

### 2. 重いファイルを置く
git には入れていないので、手元から cp する（下の「重いファイル」参照）。
最低限必要なのは **`SeamlessTrack/src/px2/weights/yolo11.onnx`**。

### 3. Docker イメージを作る
```bash
cd Docker && make                # px-jetson:latest
```
ONNX Runtime 1.14.1（CPU、aarch64）は、`Docker/third_party/onnxruntime-1.14.1-aarch64.tgz` があればそれを使う
（既存のイメージから取り出す: `./scripts/export_ort_from_image.sh`）。無ければ Microsoft の NuGet パッケージ
`Microsoft.ML.OnnxRuntime` から取る（github.com/microsoft/onnxruntime は 2026-11-17 ごろから 404）。

### 4. ビルド（コンテナ内）
```bash
./Docker/docker_enter.sh         # コンテナに入る（/ros2_ws/work = SeamlessTrack/）
./build_px.sh
source install/setup.bash
```

### 5. TensorRT エンジンを作る（GPU を使う場合、1 回だけ）
```bash
# Jetson 本体（別の端末）: 性能を最大にしてメモリを空ける
./scripts/perf_mode.sh --free-mem
# コンテナ内: FP32 と FP16 のエンジンを作る（約 10 分）
./make_engines.sh                # → engines/yolo11_fp16.engine, yolo11_fp32.engine
```

---

## 動かす

```bash
# Jetson 本体（再起動のたびに 1 回。docker_enter.sh が起動後の最初の 1 回だけ自動で実行する。PERF_MODE=0 で飛ばす）
./scripts/perf_mode.sh

# コンテナに入る
./Docker/docker_enter.sh

# コンテナ内
source install/setup.bash
PROVIDER=cpu ./launch_px.sh                   # CPU
PROVIDER=trt ./launch_px.sh                   # GPU: TensorRT FP16（既定）
PROVIDER=trt TRT_FP16=false ./launch_px.sh    # GPU: TensorRT FP32
```

- 止めるときは **Ctrl+C**（Ctrl+Z は使わない。プロセスが残ってカメラを掴んだままになる）
- PIR が人を検知するまでは待機（WATCH）。検知すると推論・追尾（DETECT）に入る
- 検出画像は `SAVE_FRAMES=true` のときだけ `SeamlessTrack/frames/` に保存される（`SAVE_DIR` で変えられる）
- ログに `px2: inference provider = trt` と、1 秒ごとの `px2[timing] ... infer=...ms` が出る

| 変数 | 意味 | 既定 |
|---|---|---|
| `PROVIDER` | `trt`（TensorRT）/ `cpu`（ONNX Runtime） | `trt` |
| `TRT_FP16` | `true`=FP16 / `false`=FP32 | `true` |
| `TRT_ENGINE` | 使うエンジン（空なら `engines/` を自動で使う） | 空 |
| `SAVE_FRAMES` | 検出したフレームを PNG で保存する（1 フレーム 1 枚。ループが遅くなる） | `false` |
| `TIMING_CSV` | 1 フレームごとの時間・誤差・指令角を CSV に書く | 空 |
| `KP` / `KD` | PD ゲイン（両軸共通）。`KP` は実質的に積分、`KD` は実質的に比例として効く。`KP` の効き方は fps に比例する（30 fps で 0.15 = 15 fps で 0.3 と同じ）。`KP` を上げる前に遅延を測ること | `0.15` / `0.10`（`PREDICT=false` なら `0.3`） |
| `MAX_STEP` | 1 フレームで動かす最大量（度） | `3.0` |
| `DEAD_ZONE` | 死帯（度）。指令が整数のうちは 1.0 未満にしない | `1.2`（`PREDICT=false` なら `1.0`） |
| `LOST_TIMEOUT` | 見失ってから WATCH に戻るまでの時間（秒） | `1.0` |
| `ACTIVE_W` / `ACTIVE_H` / `ACTIVE_FPS` | カメラの取り込み | `1920` / `1080` / `30.0` |
| `CAP_BUFFER` | カメラ側に溜めるフレーム数（0 = 指定しない）。1 だとこのカメラは 1 フレームおき（約 15 fps）になる | `2` |
| `CAM_FIXED_FPS` | `true` = 起動前に `v4l2-ctl` で `exposure_dynamic_framerate=0`（暗いときに fps が落ちないように） | `true` |
| `CAMERA_DEV` | カメラのデバイス | `/dev/video/pir_camera` |
| `SAVE_DIR` | 検出画像の保存先 | `SeamlessTrack/frames` |
| `MODEL_PATH` / `CALIB_PATH` | モデルと校正ファイル（空なら `install/px2/share/px2/weights/`） | 空 |
| `SERVO_LAG_MS` | 撮影からサーボが動くまでの遅れ（ms）。CSV の `servo_at_capture_*` に使う | `167.0`（`PREDICT=false` なら `0.0`） |
| `REWAKE_DELAY_MS` | WATCH に戻ってから、PIR が HIGH のままでも再起動しない時間（ms） | `1000` |
| `YAW_TARGET` | 横の目標。`principal` = 校正の主点（光軸）、`image` = 画像の中心（旧の動き）。今の校正では主点は中心より約 57 px 右（約 2.8°）。追従の速さや揺れは変わらない | `principal` |
| `PREDICT` | `true` = 予測つき PD。人の角速度を推定し、先読みした分を誤差に足す（[docs/predictive_pd.md](docs/predictive_pd.md)）。`false` = PD だけ | `true` |
| `PREDICT_LEAD_S` | 先読みの時間（秒）。シミュレーションの調整値は 0.18 だったが、実機（2026-12-11）で止まった人の前の横の揺れが消える 0.12 にした | `0.12` |
| `PREDICT_PITCH` | `true` = 縦の軸にも先読みを足す。実機で縦に足すと、止まった人の前で縦の指令が揺れた | `false` |

PIR を使わずにカメラ・推論・サーボだけ確かめるときは、[docs/WIRING.md](docs/WIRING.md) の「配線の確認手順」を参照。

---

## 計測

```bash
./SeamlessTrack/bench/host_monitor.sh cpu_base                 # Jetson 本体
TAG=cpu_base ./bench/1_baseline_cpu.sh                          # コンテナ内: CPU の基準値
TAG=trt_day1 BASELINE=cpu_base ./bench/2_3_trt_compare.sh       # コンテナ内: TensorRT と比較
```
詳しくは [SeamlessTrack/bench/README.md](SeamlessTrack/bench/README.md)。

---

## 重いファイル（git に入れない。手元から cp する）

| ファイル | 置き場所 | 大きさ | 作り方 / 入手先 |
|---|---|---|---|
| `yolo11.onnx` | `SeamlessTrack/src/px2/weights/` | 約 10 MB | **必須**。YOLO11n（出力 `[1,84,8400]`、COCO 80 クラス） |
| `yolo11_fp16.engine` | `SeamlessTrack/engines/` | 約 8 MB | `./make_engines.sh`（Jetson ごと・TensorRT の版ごとに作り直し） |
| `yolo11_fp32.engine` | `SeamlessTrack/engines/` | 約 12 MB | 同上 |
| `onnxruntime-1.14.1-aarch64.tgz` | `Docker/third_party/` | 数 MB | `./scripts/export_ort_from_image.sh`（イメージを作り直すときだけ必要） |
| `px-jetson_latest.tar.gz` | `~/`（リポジトリの外） | 数 GB | `./scripts/image_backup.sh save`（イメージのバックアップ） |

---

## リモート操作

Tailscale と SSH で、どのネットワークからでも入れる。VNC は SSH トンネル経由。
手順は [docs/03_commands.md](docs/03_commands.md) の「SSH・Tailscale・VNC」。

---

## CI

| ワークフロー | 内容 |
|---|---|
| `cpp-ci` | clang-format（14）のチェック |
| `python-lint` | ruff の整形・lint と unit test |
| `px-parameter-contract` | launch と C++ のパラメータが一致しているか。`launch_px.sh` が渡す既定値が launch ファイルの既定と同じか |
| `colcon-build` | ROS 2 全体のビルドと `colcon test`（ONNX Runtime の C++ SDK は NuGet から取る。CI には TensorRT が無いので `trt` は自動で外してビルド）。テスト: 予測つき PD の Python との一致、実機の記録（`docs/data/real/`）を制御に流し直して同じ指令角が出るか、計測 CSV の形。v4.5: RL の方策のメタデータの照合と、C++（観測、ONNX Runtime の推論、補正、指令角）が Python のシミュレーターと同じか(正解データは `SeamlessTrack/src/px2/tests/data/policy_*`) |

手元で同じチェック: `./ci_checks/run_local.sh`（`--fix` で整形を自動修正）。uv だけが必要（clang-format は `pyproject.toml` の dev に CI と同じ 14.0.6 で固定してあり、`uv run` で使う）。

---

## ドキュメント

| ファイル | 内容 |
|---|---|
| [docs/system_overview.md](docs/system_overview.md) | 全体の流れ(英語): PIR・Arduino・px3・watch_node・px2 の受け持ち、起動の順番、WATCH と DETECT の切り替え、毎フレームのループ、遅れ、うまく動かないときに見るところ |
| [docs/WIRING.md](docs/WIRING.md) | 配線図と接続表 |
| [docs/02_experiment_data.md](docs/02_experiment_data.md) | 環境・計測結果（推論の速さ、実機の追従）・エラー一覧 |
| [docs/03_commands.md](docs/03_commands.md) | 用途別のコマンド集（実機の追従の記録のとり方を含む） |
| [docs/predictive_pd.md](docs/predictive_pd.md) / [predictive_pd_explained.pdf](docs/predictive_pd_explained.pdf) | 予測つき PD（動き、パラメータ、値を決めた比較、テスト） |
| [docs/CONVENTIONS.md](docs/CONVENTIONS.md) | 決まりごと: 制御の呼び方（PD / 予測つき PD）、座標と符号、単位（度と cm の換算）、使う校正ファイル |
| [docs/IDS.md](docs/IDS.md) | 番号の一覧（修正 F01〜F27、課題 1〜28、段階 1〜13、レビューの指摘、計測の場面）と今の状態 |
| [docs/data/real/](docs/data/real/README.md) | 実機の生の記録（CSV。2026-12-01〜2026-12-19）とファイル名の対応 |
| [docs/px45_setup.md](docs/px45_setup.md) | v4.5: v4.4 からの作り方、ビルドとテストのコマンド |
| [docs/px45_test_todo.md](docs/px45_test_todo.md) / [docs/px45_stage5_todo.md](docs/px45_stage5_todo.md) | v4.5: px2 で方策を動かすテストと、実機で方策を動かした記録(結果と結論) |
| [docs/ARCHIVE.md](docs/ARCHIVE.md) | 過去の記録（構築ログ、修正記録、レビュー、ロードマップなど）。中身は当時のまま |

v4.3 にあって v4.4 で使わなくなったファイルは [PX-v4.3-SensorField（night/pattern-C）](https://github.com/madara-tribe/PX-v4.3-SensorField/tree/night/pattern-C) を参照。

---

## ライセンス

MIT。[LICENSE](LICENSE) を参照。Arduino で使う Telemetrix4Arduino（GNU AGPL v3、https://github.com/MrYsLab/Telemetrix4Arduino）は同梱していない。
YOLO11 は Ultralytics のもの（AGPL-3.0）で、重みは同梱していない。

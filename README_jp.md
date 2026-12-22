# PX v4.5 — RL Tracker

[![colcon-build](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/colcon-build.yaml/badge.svg)](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/colcon-build.yaml)
[![cpp-ci](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/cpp-ci.yaml/badge.svg)](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/cpp-ci.yaml)
[![python-lint](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/python-lint.yaml/badge.svg)](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/python-lint.yaml)
[![parameter-contract](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/px-parameter-contract.yml/badge.svg)](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/px-parameter-contract.yml)

**夜でも人を見つけ、カメラを向け続ける自律パン・チルトカメラ。**
すべて Jetson Orin Nano(ROS 2、C++)で動く。赤外線の画像から YOLO11(TensorRT)で人を見つけ、約 200 ms の遅れを補う予測つきの制御で追い、
v4.5 では MuJoCo で学習した強化学習の制御も載せた。

> **完了(タグ `v4.5`)。** PX の最新版。v4.0〜v4.4 は過去の版([版の歴史](#版の歴史))。
> English: [README.md](README.md)

![シミュレーションの再生: 歩く人を追う RL(実線)と PD(点線・半透明)](docs/media/px_sim_S2M_rl_vs_pd.gif)

*シミュレーション(MuJoCo)の再生: 2 m 先を人が往復する。実線が RL の制御、点線がふつうの PD。
左: 追尾の誤差、指令とサーボの角度、方策の補正。左下: カメラの画像と検出枠。
[動画(MP4)](https://github.com/madara-tribe/PX-v4.5-RLTracker/releases/download/v4.5/px_sim_S2M_rl_vs_pd.mp4)*

## ひと目で

| エッジで実時間 | 実機で追尾が良くなった | 実機で RL |
|:---:|:---:|:---:|
| 1 フレーム **10.3 ms**(YOLO11n、TensorRT FP16)<br>ループはカメラの 30 fps で回る | 追尾の誤差 **−49%**<br>(予測つきの制御と PD、普通に歩く場面) | 1 回 **0.18 ms**<br>(LSTM の方策、Jetson の CPU) |

## 作ったもの

- **エッジでの認識。** PIR センサーで起動し、1080p の赤外線の画像から YOLO11n で人を見つける(TensorRT FP16 で前処理・後処理込み
  10.3 ms。CPU では約 88 ms)。読み取りスレッドが常に最新の 1 枚を渡すので、ループの速さを決めるのは推論ではなくカメラ。
- **予測つきの制御(v4.4)。** 軸ごとのカルマンフィルタで人の角速度を推定して誤差を先読みし、カメラからサーボまでの約 200 ms の遅れを
  補う。実機で追尾の誤差が半分になり、既定の制御にした。
- **強化学習(v4.5)。** 小さな LSTM の方策が、PD の動きに 1 フレーム最大 ±1.5° の補正を足す(残差型の RL)。実機の記録に合わせた
  MuJoCo のシミュレーターで PPO で学習し、1 つのネットワークに蒸留して ONNX にし、C++ のノードの中で動かす。ONNX には学習したときの
  制御の設定が入っていて、ノードの設定と違えば起動を止める。
- **作り方。** 制御のコードを ROS から切り離し、単体でテストする。実機の記録を流し直す回帰テストで、C++ が実機と同じサーボの指令と、
  学習したときと同じ方策の出力を出すことを確かめる。CI で整形、パラメータの一致、ROS 2 全体のビルドとテストを回す。

## 実機での結果

同じ日(2026-12-19)に 27 本。人まで 2.0 m。誤差はカメラの軸と人の横の角度の平均(2 m 先で 1° ≒ 3.5 cm)。

| 制御 | 止まった人の前の指令の変化 | 普通に歩く: 誤差 | ゆっくり歩く: 誤差 | 見失い |
|---|---|---|---|---|
| PD | 2.8 回/秒 | 4.35°(約 15 cm) | 3.44°(約 12 cm) | 0 |
| **予測つき PD(既定)** | 3.7 回/秒 | **2.20°(約 8 cm)** | **2.20°(約 8 cm)** | 0 |
| RL(v4.5) | 3.7 回/秒 | 3.77°(約 13 cm) | 3.35°(約 12 cm) | 0 |

- **RL の制御は実機で動く:** どの回もカメラを人に向け続けた。補正の倍率を 0 → 30% → 50% → 100% と、確かめながら上げて安全に載せた
- **普通に歩く場面では PD より良い(−13%)が、予測つきの制御には届かない。** 既定は予測つき PD のまま
- **理由:** 実機では、方策が学習で見たことのない入力を受けていた。カメラの台が低くて縦の角度がずれていた(台の高さを合わせて直した)。
  人の枠の幅がシミュレーションの約 2 倍だった。次に進めるなら、これらの入力をばらつかせて学習し直す

詳しくは [docs/px45_stage5_todo.md](docs/px45_stage5_todo.md)(実機での試験と結論)、[docs/predictive_pd.md](docs/predictive_pd.md)(予測つきの制御)、
[docs/data/real/](docs/data/real/README.md)(生の記録)。

## 仕組み

```
PIR (SB612B) ─▶ Arduino ──Telemetrix──▶ px3 ──PIR の状態──▶ px2: WATCH ─(PIR が HIGH)─▶ DETECT_TRACK
IR カメラ 1920×1080 @ 30 fps ─▶ 読み取りスレッド(最新の 1 枚だけ)─▶ px2
px2: YOLO11n(TensorRT FP16)─▶ ずれ → 角度 ─▶ 予測つき PD(または PD + RL の方策の補正)─▶ px3
px3 ──Telemetrix──▶ Arduino ─▶ パン / チルトのサーボ
                    Jetson Orin Nano · ROS 2 Humble(Docker)
```

RL の方策を実機に載せるまで:

```
MuJoCo のシミュレーター ──▶ PPO の先生 ──▶ 蒸留した LSTM ──▶ ONNX + 制御の設定 ──▶ px2(C++、ONNX Runtime、CPU)
実機の記録に合わせた        (PD に補正を   (入力 14 → 64 →     (ゲイン、死帯、可動範囲、   起動のときに設定を照合し、
(遅れ、検出の揺れ、          足す)          LSTM 64 → 出力 2)    カメラの大きさ)             PD の 1 歩ごとに補正を足す
 歩く速さ)
                          テスト: C++ と学習のコードが、同じ入力・出力・サーボの指令を出す
```

もっと詳しく: [docs/system_overview.md](docs/system_overview.md)(全体を 1 か所で、英語)、[docs/WIRING.md](docs/WIRING.md)(配線)。

## テストのしかた

| 確かめ | わかること |
|---|---|
| 実機の記録の流し直し(`docs/data/real/`) | C++ の制御が、実機と同じサーボの指令を出す(PD、予測つき PD、RL の記録) |
| 方策のテスト(`SeamlessTrack/src/px2/tests/`) | C++ の入力、ONNX の推論、補正、指令が学習のコードと一致する。設定の違う方策や壊れたファイルは起動を止める |
| 予測つき PD のテスト | C++ のフィルタが基準の実装と一致する(差 1e-13 未満) |
| CI(GitHub Actions) | clang-format、ruff と unit test、launch と C++ のパラメータの一致、ROS 2 全体のビルドと `colcon test`(18 件) |

手元で同じチェック: `./ci_checks/run_local.sh`(`--fix` で整形を直す。uv だけが必要)。

## すぐ動かす

配線した Jetson Orin Nano で([docs/WIRING.md](docs/WIRING.md))。全部の手順は[構築](#構築初回だけ)。

```bash
./Docker/docker_enter.sh                  # コンテナに入る(ROS 2 Humble、TensorRT)
./build_px.sh && source install/setup.bash
./launch_px.sh                            # 予測つき PD(既定)、TensorRT FP16(エンジンは構築の 5)

# v4.5: RL の方策で動かす
mkdir -p policies && cp src/px2/tests/data/policy_v2_s1.onnx policies/
POLICY=$PWD/policies/policy_v2_s1.onnx POLICY_SCALE=1.0 ./launch_px.sh
```

## 版の歴史

| 版 | 変えたこと | ハードウェア |
|---|---|---|
| [v4.0 DeepTrack](https://github.com/madara-tribe/PX-v4.0-DeepTrack) | 最初の一連の流れ: YOLOv7-tiny + MiDaS の深度 → 1 軸のサーボ | PC、USB カメラ、Arduino |
| [v4.1 SmoothTrack](https://github.com/madara-tribe/PX-v4.1-SmoothTrack) | 画素から角度への制御(深度のモデルなし)、SORT、ACK の受け渡し | PC、Logitech Brio、Arduino |
| [v4.2 SeamlessTrack](https://github.com/madara-tribe/PX-v4.2-SeamlessTrack) | 2 軸のパン・チルト、サーボのノードを C++ に、WATCH ↔ DETECT_TRACK | PC、Logitech Brio、Arduino |
| [v4.3 SensorField](https://github.com/madara-tribe/PX-v4.3-SensorField) | PIR での起動、昼と夜のパターン、CI とシミュレーションのテスト | PC、Brio か IR カメラ、Arduino、PIR |
| v4.4 Jetson Tracker | Jetson Orin Nano で動く。TensorRT FP16(1 フレーム約 10 ms)、予測つき PD | Jetson Orin Nano、IR カメラ、Arduino、PIR |
| **v4.5 RL Tracker(このリポジトリ)** | MuJoCo で学習した残差型の RL の方策(LSTM)を PD に足す。Jetson の CPU で 0.18 ms | v4.4 と同じ |

## ドキュメント

| ファイル | 内容 |
|---|---|
| [docs/system_overview.md](docs/system_overview.md) | 全体の流れ(英語): PIR・Arduino・px3・watch_node・px2 の受け持ち、起動の順番、WATCH と DETECT、毎フレームのループ、遅れ、うまく動かないときに見るところ |
| [docs/WIRING.md](docs/WIRING.md) | 配線図と接続表 |
| [docs/02_experiment_data.md](docs/02_experiment_data.md) | 環境・計測結果(推論の速さ、実機の追従)・エラー一覧 |
| [docs/03_commands.md](docs/03_commands.md) | 用途別のコマンド集(実機の追従の記録のとり方を含む) |
| [docs/predictive_pd.md](docs/predictive_pd.md) / [predictive_pd_explained.pdf](docs/predictive_pd_explained.pdf) | 予測つき PD(動き、パラメータ、値を決めた比較、テスト) |
| [docs/px45_setup.md](docs/px45_setup.md) | v4.5: v4.4 から変えたこと、ビルドとテストのコマンド |
| [docs/px45_test_todo.md](docs/px45_test_todo.md) / [docs/px45_stage5_todo.md](docs/px45_stage5_todo.md) | v4.5: px2 で方策を動かすテストと、実機で方策を動かした記録(結果と結論) |
| [docs/data/real/](docs/data/real/README.md) | 実機の生の記録(CSV。2026-12-01〜2026-12-19) |
| [docs/CONVENTIONS.md](docs/CONVENTIONS.md) / [docs/IDS.md](docs/IDS.md) | 決まりごと(制御の呼び方、符号、単位、校正)/ 番号の一覧と今の状態 |
| [docs/ARCHIVE.md](docs/ARCHIVE.md) | 過去の記録(構築ログ、修正記録、レビュー、ロードマップ)。中身は当時のまま |

---

## 参考

### 推論の速さ(v4.4)

Jetson Orin Nano 8GB(JetPack 6.2.1、TensorRT 10.3)、YOLO11n 640×640、オフライン計測。

| 推論 | 1 フレームの時間 | スループット |
|---|---|---|
| CPU(ONNX Runtime 1.14) | 約 88 ms | 約 11 FPS |
| TensorRT FP32 | GPU 計算 8.6 ms | — |
| **TensorRT FP16** | **GPU 計算 5.4 ms、前処理・後処理込み 10.3 ms**(前処理 3.7 + 推論 6.6 + 後処理 0.02) | **約 97 FPS** |

カメラは 30 fps(1 フレーム 33 ms)なので、ループの速さの上限を決めているのはカメラ。

### v4.3 から v4.4 で変えたこと

| | v4.3 SensorField(Pattern-C) | v4.4 Jetson Tracker |
|---|---|---|
| 計算機 | Ubuntu PC、CPU で推論 | **Jetson Orin Nano 8GB**(エッジデバイス) |
| 推論 | ONNX Runtime CPU | **TensorRT FP16 / FP32**、または ONNX Runtime CPU を起動時に選べる(`PROVIDER`) |
| カメラ | 制御ループの中で読む | 別スレッドで読み、最新の 1 枚だけを使う。暗くても 30 fps を保つ |
| 予測 | — | 予測つき PD(`PREDICT`、既定): 軸ごとの等速度のカルマンフィルタ、先読み `PREDICT_LEAD_S` |
| PIR での起動 | 立ち上がりで判定(取りこぼすことがあった) | 今の値で判定し、HIGH の間は起動する。再起動までの待ち時間あり |
| WATCH に戻る条件 | 検出なしが N フレーム続いたら | 検出なしが `LOST_TIMEOUT` 秒続いたら |
| ROS 2 / コンテナ | Foxy、x86 の Docker | Humble、L4T(JetPack r36.4)の Docker |
| 修正 | — | コードレビューで見つけた課題 28 個のうち 23 個を修正し、実機で確認(F01〜F27) |

残っていること(詳しくは [docs/IDS.md](docs/IDS.md)): ID 追跡(別の人に乗り換えない)、720p を既定にする・person 専用モデル・シリアル受信の修正、
配線の強化。

### 構成

```
Docker/            Docker イメージ(Dockerfile, docker_enter.sh, Makefile, pir_setup_udev/)
SeamlessTrack/     ROS 2 ワークスペース(コンテナ内で /ros2_ws/work)
  src/             px2(推論・制御・RL の方策)、px3(サーボ・PIR)、px3_launch、custom_msgs
  build_px.sh      ビルド
  launch_px.sh     起動
  make_engines.sh  TensorRT エンジンを作る
  bench/           計測と、実機の追従を記録・集計する道具(px45_record.sh、px45_compare.py)
  engines/         TensorRT エンジン(git に入れない)
scripts/           Jetson 本体で使うスクリプト(初期設定、性能モード、イメージ保存 など)
calibration/       PIR・サーボの確認と、カメラの校正の道具(Jetson 本体で実行)
ci_checks/         CI のチェック(run_local.sh で手元でも実行できる)
docs/              文書、実機の記録(data/real/)、画像・動画(media/)
```

### 動作環境

| 項目 | 値 |
|---|---|
| ボード | Jetson Orin Nano 開発キット（8GB） |
| JetPack | 6.2.x（L4T R36、Ubuntu 22.04） |
| Docker イメージ | `px-jetson:latest`（l4t-jetpack r36.4.0 + ROS 2 Humble + OpenCV 4.5.4 + ONNX Runtime 1.14.1 CPU + TensorRT 10.3） |
| カメラ | ELP IR USB カメラ（32e4:9230）、1920x1080 @ 30 fps |
| マイコン | Arduino（Telemetrix）、USB シリアル `/dev/ttyACM0` |
| センサー | PIR（SB612B）、サーボ 2 個（パン・チルト） |

### 構築（初回だけ）

#### 1. Jetson 本体の準備
```bash
git clone https://github.com/madara-tribe/PX-v4.5-RLTracker.git ~/PX4 && cd ~/PX4
./scripts/jetson_setup.sh        # 時刻、Docker・シリアル・カメラの権限、カメラの udev
# 一度ログアウトして入り直す
./scripts/check_devices.sh       # カメラ・Arduino・権限の確認
```

#### 2. 重いファイルを置く
git には入れていないので、手元から cp する（下の「重いファイル」参照）。
最低限必要なのは **`SeamlessTrack/src/px2/weights/yolo11.onnx`**。

#### 3. Docker イメージを作る
```bash
cd Docker && make                # px-jetson:latest
```
ONNX Runtime 1.14.1（CPU、aarch64）は、`Docker/third_party/onnxruntime-1.14.1-aarch64.tgz` があればそれを使う
（既存のイメージから取り出す: `./scripts/export_ort_from_image.sh`）。無ければ Microsoft の NuGet パッケージ
`Microsoft.ML.OnnxRuntime` から取る（github.com/microsoft/onnxruntime は 2026-11-17 ごろから 404）。

#### 4. ビルド（コンテナ内）
```bash
./Docker/docker_enter.sh         # コンテナに入る（/ros2_ws/work = SeamlessTrack/）
./build_px.sh
source install/setup.bash
```

#### 5. TensorRT エンジンを作る（GPU を使う場合、1 回だけ）
```bash
# Jetson 本体（別の端末）: 性能を最大にしてメモリを空ける
./scripts/perf_mode.sh --free-mem
# コンテナ内: FP32 と FP16 のエンジンを作る（約 10 分）
./make_engines.sh                # → engines/yolo11_fp16.engine, yolo11_fp32.engine
```

### 動かし方と起動の変数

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
| `POLICY` | v4.5: RL の方策(ONNX)。空なら使わない(v4.4 と同じ動き)。指定すると `PREDICT` の既定が `false` になる(方策を学習したときの PD: `KD` 0.3、`DEAD_ZONE` 1.0) | 空 |
| `POLICY_SCALE` | v4.5: 方策の補正の倍率(0〜1)。1.0 が学習どおり。実機では 0.3 → 0.5 → 1.0 と上げた | `0.3` |

PIR を使わずにカメラ・推論・サーボだけ確かめるときは、[docs/WIRING.md](docs/WIRING.md) の「配線の確認手順」を参照。

### 計測

```bash
./SeamlessTrack/bench/host_monitor.sh cpu_base                 # Jetson 本体
TAG=cpu_base ./bench/1_baseline_cpu.sh                          # コンテナ内: CPU の基準値
TAG=trt_day1 BASELINE=cpu_base ./bench/2_3_trt_compare.sh       # コンテナ内: TensorRT と比較
```
詳しくは [SeamlessTrack/bench/README.md](SeamlessTrack/bench/README.md)。

### 重いファイル（git に入れない。手元から cp する）

| ファイル | 置き場所 | 大きさ | 作り方 / 入手先 |
|---|---|---|---|
| `yolo11.onnx` | `SeamlessTrack/src/px2/weights/` | 約 10 MB | **必須**。YOLO11n（出力 `[1,84,8400]`、COCO 80 クラス） |
| `yolo11_fp16.engine` | `SeamlessTrack/engines/` | 約 8 MB | `./make_engines.sh`（Jetson ごと・TensorRT の版ごとに作り直し） |
| `yolo11_fp32.engine` | `SeamlessTrack/engines/` | 約 12 MB | 同上 |
| `onnxruntime-1.14.1-aarch64.tgz` | `Docker/third_party/` | 数 MB | `./scripts/export_ort_from_image.sh`（イメージを作り直すときだけ必要） |
| `px-jetson_latest.tar.gz` | `~/`（リポジトリの外） | 数 GB | `./scripts/image_backup.sh save`（イメージのバックアップ） |

### リモート操作

Tailscale と SSH で、どのネットワークからでも入れる。VNC は SSH トンネル経由。
手順は [docs/03_commands.md](docs/03_commands.md) の「SSH・Tailscale・VNC」。

## ライセンス

MIT。[LICENSE](LICENSE) を参照。Arduino で使う Telemetrix4Arduino（GNU AGPL v3、https://github.com/MrYsLab/Telemetrix4Arduino）は同梱していない。
YOLO11 は Ultralytics のもの（AGPL-3.0）で、重みは同梱していない。

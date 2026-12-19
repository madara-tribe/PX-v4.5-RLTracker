# 過去の記録(アーカイブ)

終わった作業の記録と手順を、日付の順に 1 つにまとめたもの。**中身は当時のまま**で、今の状態とは違うところがある(ファイル名、既定値、「次にやること」など)。
当時のファイル名で今は変わったもの: `docs/07_predictive_pd_2026-11-29.md` → `docs/predictive_pd.md`、`calibration/dual_calibrate.py` → `calibration/servo_check_gui.py`、`calib_new_stable.yaml`(シミュレーター側の名前)→ 今の `weights/calib_result_ir.yaml`。実機の記録の置き場所は、シミュレーターの `data/real/` から `docs/data/real/` に移した。

今の状態は README、決まりごとは `docs/CONVENTIONS.md`、番号の意味と今の状態は `docs/IDS.md` を見る。

| 章 | 中身 |
| --- | --- |
| 1 | 構築ログ(2026-11-08〜11-18) |
| 2 | PX4.4 移行後の動作確認(2026-11-18) |
| 3 | 修正記録 F01〜F27(2026-11-19) |
| 4 | 修正 F01〜F17 のレビュー(2026-11-19) |
| 5 | 改良ロードマップ(2026-11-19) |
| 6 | 予測つき PD を入れた直後の記録(2026-11-29〜12-01) |
| 7 | 構築のときの成果物(パッチ)とまだ取っていなかったデータ(2026-11-18) |

---

# 1. 構築ログ(2026-11-08〜11-18)

> 旧 `docs/01_conversation_log.md`。Jetson の準備から TensorRT 対応までの、質問と回答の記録。

## 01. 構築ログ（prompt と回答の記録）— PX on Jetson Orin Nano

> **注**: この記録は PX4.3 のフォルダ構成（`Docker/docker_enter_jetson.sh`、`Dockerfile.jetson`、`bench/convert_trt.sh`、`setup_serial.sh` など）の時点で書いたもの。
> PX4.4 で使わなくなった v4.3 のファイルは [PX-v4.3-SensorField（night/pattern-C）](https://github.com/madara-tribe/PX-v4.3-SensorField/tree/night/pattern-C)、今のコマンドは [03_commands.md](03_commands.md) を参照。

new-px-rep（Jetson GPU 版 PX）の構築記録。日付は JST。
各項目は「自分の prompt → 回答の要点 → 重要なデータ / コマンド」の順。
コマンドの最新・完全版は `03_commands.md`、計測値は `02_experiment_data.md` を参照。

---

### A. ハードウェア準備・JetPack（11/08〜11/17）

#### A-1. セットアップ用パーツの確認（11/08）
- **prompt**: Jetson Orin のセットアップに、写真のパーツ（電源コード 2 種、DP→HDMI 変換、ケース）で足りるか。
- **回答**:
  - 電源は日本プラグ付き AC アダプタ（DC バレルジャック、付属品は 19V）を使う。米国 3 ピンコードは不要。
  - Orin Nano の映像出力は DisplayPort のみ。DP→HDMI 変換（サンワ AD-DPHD04、パッシブ）で HDMI モニタに出せる。映らなければアクティブ変換。
  - キーボード・マウスは USB-A 有線なら手持ちのもので可。microSD は 64GB 以上（UHS-1）。Wi-Fi は内蔵。
- **データ**: 開発キットの USB-A は 4 ポート。初期設定後は SSH で操作できるのでモニタは最初だけ。

#### A-2. JetPack の版とダウンロード先（11/09）
- **prompt**: Jetson Orin 用の JetPack の版とダウンロードサイトを調べて。
- **回答**: 最新は 7.2.1（Ubuntu 24.04、SD イメージ廃止）だが、PX には **JetPack 6.2.x（Ubuntu 22.04、SD イメージ）** を推奨（ROS 2 Humble と合う）。
- **データ / URL**:
  - 6.2.1 SD イメージ: https://developer.nvidia.com/embedded/jetpack-sdk-621
    （直リンク `jp62-r1-orin-nano-sd-card-image.zip`）
  - 5.1.3（ファームウェア更新用）: https://developer.nvidia.com/embedded/jetpack-sdk-513
    （「JETSON ORIN NANO DEVELOPER KIT」ボタン → `JP513-orin-nano-sd-card-image_b29.zip`）
  - 手順: https://docs.nvidia.com/jetson/orin-nano-devkit/user-guide/latest/update_firmware.html
  - 起動時に Esc で UEFI。ファームウェアが 36.0 より新しければ 6.x を直接起動できる。

#### A-3. 5.1.3 で起動したら画面が暗くなった（11/17）
- **prompt**: 5.1.3 の SD で起動したら NVIDIA ロゴの後すぐ暗くなった。原因は？
- **回答**: 画面のファームウェアが **36.4.0（2024-09-13）** ＝すでに JetPack 6 世代。5.1.3 とは世代が合わず起動しない。**5.1.3 の手順は不要。6.2.1 の SD を直接使う。**

#### A-4. Ubuntu Pro は必要か（11/17）
- **回答**: 不要。Skip for now でよい（後から `sudo pro attach` で有効化可）。

#### A-5. 起動後にやること（11/17）
- **prompt**: Jetson が起動した。次は PX の Dockerfile 起動と、リモート PC から SSH ログインを考えている。
- **回答**: 順番は **SSH → 基本設定（apt upgrade、電源モード、jtop、Docker の nvidia ランタイム確認）→ PX の Docker**。x86 用 Dockerfile（Ubuntu 20.04 / Foxy）はそのまま動かないので作り直しが必要。

---

### B. SSH・ネットワーク・リモート操作

#### B-1. `ip a` / ssh の状態確認と Mac からの接続（11/17）
- **回答**: SSH は active（port 22、自動起動）。Wi-Fi `wlP1p1s0` の IP は <WIFI_IP>（DHCP なので変わる）。タイムゾーンが EST になっている。
- **コマンド**: `ssh <user>@<WIFI_IP>`、`ssh-copy-id`、`~/.ssh/config` に `Host ori`。

#### B-2. テザリング中の SSH（11/17）
- **データ**: テザリング時の IP は <TETHERING_IP>。Mac からの ping が全て timeout。
- **回答**: Mac が同じテザリングにいるか確認。端末間通信が止められている場合は **Tailscale** か **USB-C 直結（`ssh <user>@192.168.55.1`）**。

#### B-3. Tailscale・VNC の常時接続設定（11/17）
- **prompt**: 起動と同時に VNC、IP を常に同じに、Mac の ssh/config を設定。
- **回答**: `login_ori.txt` を作成。
  - IP 固定は Tailscale の IP / 名前で代替（Wi-Fi の IP はこちらで固定できない）。管理画面で Disable key expiry。
  - x11vnc を systemd サービス化（自動ログイン必須、`-localhost`）。
  - Mac 側は別のトンネル（15900）と被らないよう `LocalForward 15901`。
  - モニタを外す場合は DP ダミープラグ推奨。
- **途中のつまずき**: heredoc 貼り付けで `>` が出て止まった → 続きを貼り、行頭に `EOF` だけを書く。
- **結果**: x11vnc は active（127.0.0.1:5900）。Tailscale 上の名前は `ori` ではなく **<jetson-hostname>（<TAILSCALE_IP>）**。

#### B-4. Wi-Fi の IP で SSH できない（11/18）
- **回答**: Wi-Fi の IP はネットワークごとに変わる（Wi-Fi A → テザリング → Wi-Fi B）。**`ssh <user>@<TAILSCALE_IP>`（Tailscale）を使う。**

---

### C. Docker（Jetson 用 PX 環境）

#### C-1. Dockerfile と起動コマンドの書き換え（11/17、px_jetson.zip）
- **回答**:
  | 項目 | x86 PC | Jetson |
  |---|---|---|
  | ベース | ubuntu:20.04 | nvcr.io/nvidia/l4t-jetpack:r36.4.0 |
  | ROS 2 | Foxy | Humble |
  | ONNX Runtime | 1.14.1 ソースビルド | 1.14.1 aarch64 の配布版（CPU） |
  | OpenCV | 4.7 ビルド + apt 4.5.4 | Ubuntu の 4.5.4 のみ（cv_bridge と同じ） |
  - `docker_enter_jetson.sh`: SSH 経由（DISPLAY なし）で止まらないよう X11 を任意に、`--runtime nvidia` を自動付与。
- **確認**: Ubuntu 22.04.5 jammy で問題なし。`cat /etc/nv_tegra_release` が R36 であること。

#### C-2. ビルド失敗: `UID 0 is not unique`（11/17）
- **原因**: `sudo make jetson` で `$(id -u)` が 0 になった。
- **対処**: sudo なしで実行（docker グループ）、または `--build-arg USER_UID=1000`。Makefile と Dockerfile を sudo でも動くよう修正。

#### C-3. コンテナに入れない（11/17）
- **原因 1**: x86 用の `docker_enter.sh` を実行していた → `docker_enter_jetson.sh` を使う。
- **原因 2**: `/dev/video/pir_camera` が無い。`setup_udev.sh` の `rm` がファイル未作成でエラー → `rm -f` に修正して実行。
- **原因 3**: `sudo bash docker_enter_jetson.sh` で `$HOME=/root` → sudo なしで実行、`WORK_DIR` を自動判定に修正。

#### C-4. colcon build で `failed to create symbolic link`（11/18）
- **原因**: `--symlink-install` 有り（build_px.sh）と無し（colcon build）を同じ build/ で混ぜた。
- **対処**: `rm -rf build install log && ./build_px.sh`。以後は build_px.sh だけ使う。

#### C-5. GPU 版 ONNX Runtime（make jetson-gpu）が作れない（11/18）
- `git clone` で `could not read Username` → tar.gz ダウンロードに変更 → `wget` が 404。
- 確認すると **microsoft/onnxruntime のリポジトリ自体が GitHub から消えていた**（API も Not Found。Wi-Fi / テザリング / Mac すべて同じ。Hacker News でも報告あり）。
- **結論**: GPU 版 ORT はビルドしない。**TensorRT を直接使う方針に変更。** CPU 版イメージは中に ORT 1.14 があるので使える（作り直すと失敗するので `docker save` で保存）。

---

### D. ハードウェア（配線・モデル・キャリブレーション）

#### D-1. 配線図（11/17）
- **回答**: PC を Jetson に置き換えるだけ。Arduino は USB で Jetson に接続し、サーボ・PIR の配線は今のまま（5V/GND → ブレッドボード、PIR→D2、サーボ1→D9、サーボ2→D10）。カメラは Jetson の USB-A。
- 理由: Jetson の GPIO は 3.3V、サーボのパルス生成は Arduino が得意、コード変更不要。

#### D-2. 配線の強化（11/17）
- ネジ端子シールド、レバー式コネクタ（WAGO 221）/ ユニバーサル基板、JST-XH ロックコネクタ、USB のケーブルクランプ、可動部の余裕、サーボ用の別 5V 電源（2A 以上、GND 共通）。応急処置はホットボンド。

#### D-3. yolo11.onnx にあたるファイル（11/17）
- 候補 1: `acceralation/YOLO11/training/yolo11_output/llvip/yolo11n_llvip_ir/weights/best.onnx`（LLVIP 赤外線、1 クラス）
- 候補 2: `acceralation/YOLO11/training/yolo11n.pt`（COCO 80 クラス、要 ONNX 書き出し）
- `px/.../yolov7Tiny_640_640.onnx` は出力形式が違うので不可。ORT 1.14 は opset 18 まで。
- **実際に Jetson に置いたモデル**: 出力 `[1,84,8400]` ＝ COCO 80 クラス版（10,741,320 bytes）。

#### D-4. キャリブレーション用ライブラリ（11/18）
- スクリプト: `calibration/calibrate_pir_camera.py`（OpenCV 画面）、`dual_calibrate.py`（tkinter）、`pir_telemetrix_validate.py`（シリアル）。
- apt: `python3-opencv python3-tk python3-numpy`、pip: `telemetrix pyserial`。コンテナの PX を止めてから、画面のある環境（モニタ / VNC）で実行。

---

### E. GPU 化（計測の仕組み・TensorRT）

#### E-1. ONNX Runtime の GPU 対応コード（11/17、px_gpu_patch.zip）
- `ort_provider`（tensorrt / cuda / cpu、自動フォールバック）、TensorRT エンジンのキャッシュ、起動時ウォームアップ、1 秒ごとの timing ログ。`Dockerfile.jetson.gpu`（ORT 1.20.1 をソースビルド）。
- → C-5 のとおり ORT が入手できず、GPU 版 ORT は未使用。

#### E-2. 計測の仕組み（11/17、px_bench_patch.zip）
- **prompt**: 1（CPU 基準値）用、2・3（GPU / FP16 比較）用のスクリプトを作って。2・3 と 4 は同時がいいか？
- **回答**: **2・3 と 4 は別々に**（比較の基準が要る、不具合の切り分け、4 の方針は 3 の結果で決まる）。
  - px2 に `timing_csv`（1 フレーム 1 行）。
  - `bench_yolo`（ROS 不要、同じ画像で N 回推論）。
  - `bench/1_baseline_cpu.sh`、`2_3_gpu_compare.sh`、`convert_trt.sh`（trtexec、独立）、`host_monitor.sh`（電源モード固定 + tegrastats）、`summarize.py`。

#### E-3. TensorRT を直接使う実装（11/18、px_trt_patch.zip）
- `trt_engine.cpp`（TensorRT 10 API。.engine を読み込み、無ければ ONNX から作って保存）。
- `PROVIDER=trt`（CPU 版イメージのまま動く）、`TRT_FP16`、`TRT_ENGINE`。
- `bench_yolo --provider trt --engine ...`、内訳 h2d / gpu / d2h を記録。
- `bench/2_3_trt_compare.sh`。CMake は TensorRT が見つかったときだけ有効（`px2: TensorRT enabled` を確認）。
- **px_trt_patch.zip が最新で、px_gpu_patch / px_bench_patch の内容をすべて含む。**

#### E-4. `malformed launch argument 'timing_csv:='`（11/18）
- **原因**: ros2 launch は空の値を受け付けない。→ launch_px.sh を値があるときだけ渡すよう修正。

#### E-5. カメラが動かない・大量の `Skipping tactic ... insufficient memory`（11/18）
- **原因**: px2 は最初に TensorRT エンジンを作る（数分）→ その後にカメラが動く。さらに **Ctrl+Z でプロセスが一時停止のまま残り**、カメラ・シリアル・メモリを使い続けていた。
- **対処**: Ctrl+C で止める、`kill -9 %1 %2`。エンジンは `bench_yolo` で先に作る。メモリは `drop_caches` で空ける。

#### E-6. 計測結果の分析（11/18）
- px2 が作ったエンジン: GPU 17.8 ms（遅い）。trtexec: FP16 GPU 5.1 ms、FP32 8.6 ms。
- **trtexec のエンジンを px2 で読むと GPU 5.4 ms、合計 10.3 ms（97 FPS）** → 遅さの原因は px2 がメモリ不足の中で作ったエンジン。
- 実機は `TRT_ENGINE=/ros2_ws/work/engines/yolo11_fp16.engine PROVIDER=trt ./launch_px.sh`。

---

### F. 現在の状態と次の作業（11/18 10:00 時点）

- **確認済み**: Jetson の環境、リモート操作、パッチ前の CPU 版 PX の実機動作、オフラインの推論計測（CPU / TensorRT）。
- **未確認**: **パッチ後の PX の実機動作（cpu / trt とも）**、CPU 基準値（Step 1）。
- **次の順番**:
  1. `PROVIDER=cpu ./launch_px.sh` で実機の動作確認
  2. `TRT_ENGINE=... PROVIDER=trt ./launch_px.sh` で実機の動作確認
  3. `TAG=cpu_base ./bench/1_baseline_cpu.sh`
  4. `TAG=trt_day1 BASELINE=cpu_base ./bench/2_3_trt_compare.sh`（engines/ のエンジンを自動で使うよう修正済み。px_trt_patch.zip を再展開）
  5. Step 4: 前処理の GPU 化、CPU⇔GPU コピーの削減、INT8

---

# 2. PX4.4 移行後の動作確認(2026-11-18)

> 旧 `docs/operational_check.md`。PX4.3 のフォルダから移したときの確認手順。

## PX4.4 移行後の動作確認手順（2026-11-18 実施・確認済み）

PX4.3 のフォルダ（`~/PX-v4.3-SensorField`）から PX4 リポジトリに移したときの確認手順。
CPU / TensorRT FP16 / FP32 の 3 モードで動作を確認した。

```bash
# 🟩 Jetson：重いファイルを旧フォルダからコピー
cd ~/PX4
OLD=~/PX-v4.3-SensorField/SeamlessTrack
cp $OLD/src/px2/weights/yolo11.onnx SeamlessTrack/src/px2/weights/
cp $OLD/engines/yolo11_fp16.engine $OLD/engines/yolo11_fp32.engine SeamlessTrack/engines/

# 🟩 イメージの保存と ONNX Runtime の取り出し（1 回）
./scripts/image_backup.sh save
./scripts/export_ort_from_image.sh

# 🟩 確認と性能モード
./scripts/check_devices.sh
./scripts/perf_mode.sh

# 🟩 コンテナに入る
./Docker/docker_enter.sh

# 🐳 コンテナ内：ビルドして 3 モードで起動（それぞれ Ctrl+C で止める）
rm -rf build install log && ./build_px.sh && source install/setup.bash
./kill_camera_users.sh
PROVIDER=cpu ./launch_px.sh
PROVIDER=trt ./launch_px.sh                   # 「INFO: TensorRT engine = .../engines/yolo11_fp16.engine」
PROVIDER=trt TRT_FP16=false ./launch_px.sh    # fp32 のエンジンが選ばれる
```

---

# 3. 修正記録 F01〜F27(2026-11-19)

> 旧 `docs/04_fix_log_2026-11-19.md`。一覧は `docs/IDS.md`。

## 04. 修正記録（2026-11-19）— 修正 F01〜F27

2026-11-18 時点の PX4.4 のコードに入れた修正 27 件の記録です。2 回に分けて入れた修正（r1：F01〜F17、r2：F18〜F27）を、この 1 つの文書にまとめました。

- **状態：27 件とも、2026-11-19 に実機で動作を確認済みです（報告：問題なし）。** 追従誤差がどれだけ減ったか（S1〜S3）は、まだ測っていません
- 変更したファイル：23 個。新しいファイル：8 個。改名：1 個（一覧は 8 章）
- 差分：`docs/04_fix_patch_2026-11-19.patch`（2026-12-01 にリポジトリから削除。git の履歴（v4.3 タグの前のコミット）にある）（2026-11-18 のコードに対する差分。当て方は 7 章）
- 行番号は、すべて修正後（F27 まで入れたあと）のコードのものです。パスは、断りがなければ `SeamlessTrack/` からの相対です
- まだ入れていない修正は 6 章、レビュー結果への対応は 9 章にあります
- 全体の状態と今後の段階は `docs/05_roadmap_2026-11-19.md`（ロードマップ）にあります

---

### 1. 動きが変わった点（2026-11-18 のコードとの違い）

#### 1.1 制御

| 変わった点 | 以前 | 今 | 変え方 |
|---|---|---|---|
| D ゲイン `kd_*` の意味 | 誤差の変化を dt で割った値に掛ける | 1 フレームあたりの誤差の変化に掛ける（dt で割らない） | 下の「Kd の換算」 |
| D ゲインの既定値 | 0.2（30 Hz で実質 6.0） | 0.3 | `KD=...` |
| 死帯 | 2.0°（コードに固定） | 1.0°（パラメータ） | `DEAD_ZONE=...` |
| 1 回の最大量の既定値 | コード 1.2°、launch 3.0° | どちらも 3.0° | `MAX_STEP=...` |
| 角度の整数化 | 切り捨て | 四捨五入 | なし |
| 再検出時の位置 | 中央（0）に戻す | 今のサーボ角から再開 | なし |
| 見失いの判定 | `lost_max_frames`（フレーム数） | `lost_timeout_s`（秒）。**パラメータ名が変わった** | `LOST_TIMEOUT=...` |

**Kd の換算**：新しい Kd = 以前の Kd ÷ dt（秒）。30 Hz なら dt ≒ 0.033 秒です。

| 以前の Kd（dt で割る） | 30 Hz での新しい Kd |
|---|---|
| 0.2（以前の既定） | 6.0 |
| 0.02（ロードマップ初版の案） | 0.6 |
| 0.01 | 0.3（今の既定） |

**Kp と Kd の実質的な意味**：この制御は「位置に足していく」形（`pos += Kp×誤差 + Kd×誤差の変化`）です。位置で見ると、Kp は実質的に**積分**のゲイン、Kd は実質的に**比例**のゲインとして効きます。Kp は、遅延が長いほど行き過ぎます。調整の順番と目安は 5 章にあります。

#### 1.2 カメラと PIR

| 変わった点 | 以前 | 今 | 変え方 |
|---|---|---|---|
| カメラの読み方 | 処理スレッドが 1 枚ずつ読む | 別スレッドが読み続け、処理は最新の 1 枚だけを使う | `LATEST_FRAME=false` で以前の読み方 |
| WATCH 中のカメラ | `watch_fps` で読み捨て | 取り出すだけ（JPEG の展開はしない）。起動要求は 50 ms ごとに確かめる | `LATEST_FRAME=false` |
| DETECT に入るときのカメラの再設定 | する | しない（読み取りスレッドがカメラを使っているため）。`LATEST_FRAME=false` のときはする | `LATEST_FRAME=false` |
| カメラのバッファ | 指定なし | 1 枚を要求 | `CAP_BUFFER=...`（0 = 指定しない） |
| `/pir/state` の意味 | 変化したときだけ送る | 今の値。変化したとき + 200 ms ごとに送る。QoS は `transient_local` | なし |
| PIR での起動 | 立ち上がり（LOW → HIGH の瞬間） | 今 HIGH なら起動 | なし |
| WATCH に戻った直後の再起動 | Arduino が値を報告し直した場合だけ | 1 秒待ってから。PIR が HIGH のままなら必ず再起動する | `REWAKE_DELAY_MS=...` |

`ros2 topic echo /pir/state` は、200 ms ごとに今の値が流れます。

#### 1.3 ファイル、ログ、計測

| 変わった点 | 以前 | 今 | 変え方 |
|---|---|---|---|
| モデルと校正ファイルの場所 | `/ros2_ws/work/src/px2/weights/` に固定 | `install/px2/share/px2/weights/`（ビルドで置かれる） | `MODEL_PATH=...` `CALIB_PATH=...` |
| 検出画像の保存 | 既定で保存（検出 1 フレームに PNG 2 枚） | 既定で保存しない。保存するときは 1 フレーム 1 枚 | `SAVE_FRAMES=true` |
| 検出画像の保存先 | `src/px2/data/` に固定 | `SeamlessTrack/frames/` | `SAVE_DIR=...` |
| 毎フレームのログ | INFO | DEBUG（INFO は 1 秒に 1 行） | 4.3 節 |
| 計測 CSV の列 | 14 列 | 27 列（後ろに 13 列追加。前の列の並びは同じ） | なし |
| CSV の `first_frame` | 最初に検出するまで 1 | DETECT に入った最初の 1 フレームだけ 1 | なし |
| CSV の `capture_ms` | フレームを読むのにかかった時間 | 前の処理が終わってから次のフレームを受け取るまでの時間 | なし |
| ノードを作る順番 | px3 → px2 | px2 → px3（px3 のパラメータを px2 から渡すため） | なし |
| `/px3_ack` トピック | px3 が送っていた（受け取るノードなし） | 廃止 | なし |

ノードを作る順番を変えたので、px2 の初期化（カメラ、モデル、エンジン）で失敗すると px3 は作られず、サーボは中央に動きません。「サーボが動かない」ときは、まず px2 の起動ログを見てください。

---

### 2. 修正の一覧

「課題」はロードマップの課題番号です。R と C は、修正 F01〜F17 のレビュー結果（`docs/06_review_of_fixes_F01-F17.md`）の番号です。

#### 2.1 制御

| ID | 課題 | 直した内容 | 修正箇所 |
|---|---|---|---|
| F01 | 1 | D 項を dt で割らない形に変更。`commit(err, use_d)` に変えた | `src/px2/include/control/axis_pd_controller.hpp:94-104` |
| F02 | 17 | 死帯の中でも誤差を覚える `observe()` を追加。直前のフレームで検出が無いときは D 項を使わない | `axis_pd_controller.hpp:77-79`、`src/px2/src/inference.cpp:474-496, 511` |
| F03 | 2、19 | 死帯をパラメータ `dead_zone_yaw_deg` / `dead_zone_pitch_deg` にした（既定 1.0） | `inference.cpp:144-147`、`src/px2/include/inference.h`、launch、`launch_px.sh` |
| F04 | 2 | サーボへの角度を四捨五入（`std::lround`）。NaN / inf は送らない | `src/px3/src/px3_servo_node.cpp:316, 322, 381-390` |
| F05 | 6 | 再検出時に今のサーボ角から再開する `resetAtServoDeg()` を追加。初期値も中心角に合わせた | `axis_pd_controller.hpp:61-64`、`inference.cpp:120-121, 283-284` |
| F06 | 16 | 位置 `pos_deg` を可動範囲に収める（端で溜まり続けない） | `axis_pd_controller.hpp:101` |
| F07 | 4 | `max_step_deg` の既定を 3.0 に統一。CI の除外（`--allow-default-override px2.max_step_deg`）を削除 | `inference.cpp:138`、`.github/workflows/px-parameter-contract.yml`、`ci_checks/run_local.sh`（リポジトリの一番上から） |
| F08 | 15 | launch の値を px2 経由で px3 に渡す。対象は `serial_port`、`baudrate`、`x_center_deg`、`y_center_deg`、`pir_pin` | `inference.cpp:130-132, 248-256, 568-578`、`px3_servo_node.cpp:286-289`、launch |
| F20 | C1 | 「Kp は実質的に積分、Kd は実質的に比例」と遅延の目安を、コメントと変数の説明に追加。動きは同じ | `axis_pd_controller.hpp:84-89`、`launch_px.sh:14-31`、`README.md`、`README_jp.md`、`docs/03_commands.md` |

#### 2.2 計測

| ID | 課題 | 直した内容 | 修正箇所 |
|---|---|---|---|
| F09 | 10 | 計測 CSV に 6 列を追加：`detected`、`yaw_err_deg`、`pitch_err_deg`、`cmd_x_deg`、`cmd_y_deg`、`published` | `inference.cpp:90-109, 527-551` |
| F10 | 10 | 集計（`summarize.py`）に「追従」の表を追加。`--distance-m` で cm 換算の距離を指定 | `bench/summarize.py:81-153, 208-210, 268-309` |
| F21 | C3 | CSV に `session_id`（DETECT に入るたびに 1 増える）と `to_watch`（WATCH に戻ったフレームで 1）を追加。`first_frame` を「最初の 1 フレームだけ 1」に修正 | `inference.cpp:94-109, 277, 441, 506-509, 541`、`inference.h:151` |
| F22 | C3 | 集計に「検出率」「DETECT に入った回数」「WATCH に戻った回数」「フレームの古さ」を追加。指令変化は横と縦の両方。「見失い」を「取りこぼし」に改名。追従の集計では `first_frame=1` の行を除外しない | `bench/summarize.py:40-47, 81-153, 268-309` |
| F27 | 段階 11 の準備 | 指令角の履歴を残す。フレームを撮った時刻の指令角（`servo_at_capture_x_deg` / `y`）と、人の絶対角（`target_abs_x_deg` / `y` = 撮影時の指令角 + 誤差）を CSV に記録。**記録するだけで、制御には使っていない**。`servo_lag_ms` でサーボの遅れを補える | 新しいファイル `src/px2/include/control/command_history.hpp`、`inference.cpp:122-127, 322-325, 463-471, 541-548`、`inference.h:129-132`、launch、`launch_px.sh:52, 96` |

#### 2.3 遅延とカメラ

| ID | 課題 | 直した内容 | 修正箇所 |
|---|---|---|---|
| F11 | 12 | `undetect_` の保存を削除（検出 1 フレームに 1 枚）。`SAVE_FRAMES` の既定を `false` に | `inference.cpp:499-501`、`launch_px.sh` |
| F12 | 13 | `/inference` の受信キューを 10 → 1。1 件ごとの 30 ms の待ちと `/px3_ack` を削除 | `px3_servo_node.cpp:355-361, 379-390`、`src/px3/include/px3/px3_servo_node.h` |
| F13 | 8 | カメラのバッファを 1 枚に（`capture_buffer_size`）。解像度は `ACTIVE_W` / `ACTIVE_H` で切り替えられる（既定は 1920×1080 のまま） | `src/px2/include/vision/capture_settings.hpp:8-45`、`inference.cpp:41, 206, 290`、launch、`launch_px.sh` |
| F14 | 11 | 毎フレームの INFO ログを DEBUG に。1 秒に 1 行の INFO に誤差・指令角・フレームの古さを追加。検出ごとの `std::cout` を削除。起動用タイマーを 1 回で止める | `inference.cpp:306, 312, 321, 350, 357, 455-458, 514-520`、`src/px2/src/yolo_inference.cpp:258-259` |
| F15 | 11 | 前処理が元のフレームを書き換えないようにした（保存画像の赤と青が入れ替わらない）。引数の順（幅、高さ）も直した | `yolo_inference.cpp:273-277`、`src/px2/include/yolo_inference.h`、`inference.cpp:445`、`src/px2/src/tools/bench_yolo.cpp:136` |
| F16 | 18、20 | 見失いを秒で判定。GPU を要求したのに CPU で動いているときは、起動時に ERROR、追跡中は 10 秒ごとに WARN | `inference.cpp:61-63, 230-238, 503-510, 521-525`、`yolo_inference.cpp:54-62` |
| F26 | 8 | 別スレッドでカメラを読み続け、最新の 1 枚だけを使う（`capture_thread`、既定 true）。CSV に `frame_age_ms`（撮ってから処理を始めるまで）を追加 | 新しいファイル `src/px2/include/vision/latest_frame_grabber.hpp`、`inference.cpp:43, 266-268, 286-293, 360-436, 516`、`inference.h:48-52, 81-84, 167-169`、launch、`launch_px.sh:51, 94` |

#### 2.4 PIR

| ID | 課題 | 直した内容 | 修正箇所 |
|---|---|---|---|
| F25 | 14 | PIR の起動を「今 HIGH かどうか」で判定する形に変更。px3 は今の値を 200 ms ごとに送る。WATCH に戻ったときに値を false に書き換えない。watch_node は値を覚え、条件がそろったら起動する（px3 の準備待ち、再起動待ち `rewake_delay_ms`）。px2 は px3 の準備前に来た起動要求を消さない | `px3_servo_node.cpp:296-300, 346-353, 392-433`、`px3_servo_node.h:32-34, 139-141`、`src/px3/src/watch_node.cpp:20, 37-40, 54-121`、`src/px3/include/px3/watch_node.h:49-51, 65, 70-74`、`inference.cpp:411-416`、launch |

#### 2.5 ファイルの場所、リポジトリ、CI、文書

| ID | 課題 | 直した内容 | 修正箇所 |
|---|---|---|---|
| F17 | 5、CI | 校正と取り込みの縦横比が違うときに起動時に WARN。CI のパラメータ照合が名前付き定数の既定値（`PIR_PIN`）を読めるようにした | `src/px2/include/vision/camera_calibration.hpp:14-16, 49-50`、`inference.cpp:214-219`、`ci_checks/check_px_parameter_contract.py:37-54, 249-292`、`ci_checks/tests/test_check_px_parameter_contract.py`（リポジトリの一番上から） |
| F18 | R1 | `.clang-format` と `.gitignore` を追加。**どちらも推定・新規に作ったもの。以前作ったファイルが手元にあれば、それで置き換える（そちらが正）** | リポジトリの一番上 |
| F19 | R2 | `.geek` を `.gitkeep` に改名 | `src/px2/data/` |
| F23 | C4 | トラブル対応の表に 3 行追加（サーボが中央に動かない、ループが約 15 Hz、`model not found`） | `docs/03_commands.md` 13 章 |
| F24 | C5 | `kPkgPath` を廃止。パラメータ `model_path`、`calib_path`、`save_dir` を追加。空なら `share/px2/weights/` と `/tmp/px2_frames`。`launch_px.sh` は `save_dir` に `frames/` を渡す。モデルが無いときは `model not found: <パス>` で止まる | `inference.cpp:19-22, 45-59, 64-67, 211, 225-227, 348`、`inference.h:73-78`、`src/px3_launch/launch/px3_system_launch.py`、`launch_px.sh:53-57, 76-77, 95` |

文書の更新：`README.md`、`README_jp.md`、`docs/03_commands.md`、`docs/WIRING.md`（変数の表、保存先、`/pir/state` の説明）。

#### 2.6 計測 CSV の列（27 列）

| 列 | 意味 | 追加 |
|---|---|---|
| `time_s` 〜 `box_area`（14 列） | 時刻、フレーム番号、推論デバイス、区間ごとの時間、検出数など | 以前から |
| `detected` | このフレームで人を検出したか（1 / 0） | F09 |
| `yaw_err_deg`、`pitch_err_deg` | 画像中心からのずれ（度）。検出なしのときは 0 | F09 |
| `cmd_x_deg`、`cmd_y_deg` | px2 が持っている指令角（px3 が四捨五入してサーボに送る） | F09 |
| `published` | このフレームで `/inference` を送ったか（1 / 0） | F09 |
| `session_id` | DETECT に入るたびに 1 増える番号 | F21 |
| `to_watch` | このフレームで見失いと判定し、WATCH に戻ったか（1 / 0） | F21 |
| `frame_age_ms` | フレームを撮ってから処理を始めるまでの時間。`LATEST_FRAME=false` のときは、ほぼ 0 と出る（撮った時刻が分からないため） | F26 |
| `servo_at_capture_x_deg`、`servo_at_capture_y_deg` | フレームを撮った時刻の指令角（整数） | F27 |
| `target_abs_x_deg`、`target_abs_y_deg` | 人の絶対角 = 撮影時の指令角 + 誤差。検出なしのときは空 | F27 |

---

### 3. 確かめたこと

#### 3.1 実機（Jetson、実物のカメラ・Arduino・サーボ）

| 対象 | 日付 | 結果 |
|---|---|---|
| F01〜F17 | 2026-11-19 | 動作確認済み。問題なし |
| F18〜F27 | 2026-11-19 | 動作確認済み。問題なし |

確認に使った項目は 4.2 節です。この文書には、項目ごとの結果は記録していません。次の 4 つは、数字や結果が分かったら書き足してください。

- カメラがバッファ 1 枚を受け付けたか（起動ログの `Camera buffer size: 1`）
- 追跡中のループ Hz と `frame_age_ms`
- ストップウォッチで測った遅延（ms）
- PIR の前に人が立ったまま起動したとき、DETECT に入ったか（Telemetrix が最初の値を報告するか）

#### 3.2 PC 上の代わりの環境（実機の前に確認）

環境：x86_64、Ubuntu 24.04、ROS 2 Jazzy、OpenCV 4.6、ONNX Runtime（CPU）。カメラの代わりに合成した動画、Arduino の代わりに仮想シリアル（pty）を使いました。

| 確かめたこと | 方法 | 結果 |
|---|---|---|
| ビルド | `colcon build`（4 パッケージ） | 成功。新しい警告なし |
| TensorRT 用の分岐の文法 | `-DPX_WITH_TENSORRT -fsyntax-only`（`yolo_inference.cpp`） | エラーなし |
| CI | `ruff check`、`ruff format --check`、パラメータ照合、単体テスト 13 件、clang-format 14 | すべて合格 |
| 制御の計算（F01、F02、F05、F06） | 単体テスト（D 項、範囲の端、再開、`observe`） | 合格 |
| 指令角の履歴（F27） | 単体テスト（履歴より前、間、後ろの時刻。古いものの削除） | 合格 |
| 読み取りスレッド（F26） | 単体テスト（動画 1000 フレーム、ThreadSanitizer 付き） | 合格。データ競合の報告なし |
| px3 の指令（F04、F08、F12） | 仮想シリアルに送られたバイト列を読む | 中心 95.6 → 96、84.6 → 85。`pir_pin=3` が届く |
| PIR（F25）。修正前 | 「HIGH を 1 回だけ報告し、再送には答えない Arduino」で起動 | 最初に WATCH に戻ったあと、75 秒間 1 度も起動しなかった（取りこぼしを再現） |
| PIR（F25）。修正後 | 同じ Arduino で起動 | WATCH に戻るたびに約 1.1 秒後に再起動。PIR を LOW にすると止まった。ノードの準備前に HIGH を報告しても、準備ができた時点で起動した |
| システム全体 | launch で px2 + px3 + watch_node を起動 | `x_center_deg:=95.0` が px3 に届く。再検出時に 150° → 147° と続く（中央へ飛ばない）。モデルと校正を `share/px2/weights/` から読む。PNG は検出 1 フレームに 1 枚で、色も元のまま。CSV は 27 列。`frame_age_ms` は 5〜24 ms |
| `LATEST_FRAME=false` | 同じ構成で `capture_thread:=false` | 動作した |
| 集計（F10、F22） | 新しい CSV と、列の少ない古い CSV | どちらも表が出る。無い列は「-」 |

システム全体のテストでは、テスト用に 2 か所だけ変えたビルドを使いました。`cv::CAP_V4L2` を `cv::CAP_ANY` に変え（動画ファイルを開くため）、読み取りスレッドに 33 ms の待ちを入れています（動画を 30 fps で流すため）。お渡ししたコードには、どちらも入っていません。

C++ の整形には、元のコード 15 ファイルが差分 0 になる設定を推定して使いました（F18 の `.clang-format`）。

#### 3.3 レビューの訂正

**課題 13（サーボ指令の遅れ）**：最初のレビューで「最大約 300 ms 遅れる」と書きましたが、測ると影響はもっと小さいものでした。

| 送る間隔 | 元のコード（キュー 10、30 ms 待ち） | 修正後（キュー 1、待ちなし） |
|---|---|---|
| 33 ms 均等（30 Hz） | 平均 0.4 ms、最大 3.9 ms | 平均 0.7 ms、最大 7.8 ms |
| 15、15、69 ms の繰り返し（平均は同じ 30 Hz） | 平均 12.9 ms、最大 28.4 ms | 平均 1.3 ms、最大 5.0 ms |

数字は、px2 が送ってからシリアルに書かれるまでの時間です（PC 上、仮想シリアルでの計測）。30 fps のカメラでは、指令が溜まり続けることはありません。

**集計の検出率**：F10 の時点の集計は、検出率を高めに出していました。同じ CSV（656 行）で、F10 の集計は 99%、F22 の集計は 89% です。

---

### 4. 実機での確認手順

#### 4.1 ビルドと起動

```bash
# コンテナ内
rm -rf build install log && ./build_px.sh && source install/setup.bash
./kill_camera_users.sh
PROVIDER=trt ./launch_px.sh
```

#### 4.2 確認に使った項目

起動ログ：

- `px2: model=/ros2_ws/work/install/px2/share/px2/weights/yolo11.onnx` と `px2: calib=.../calib_result_ir.yaml` が出る（F24）
- `px2: control kp=(0.30, 0.30) kd=(0.30, 0.30) per-frame, max_step=3.0 deg, dead_zone=(1.0, 1.0) deg, lost_timeout=1.00 s` が出る（F01、F03、F07、F16）
- `px3: params serial_port=/dev/ttyACM0 baudrate=115200 x_center_deg=90.0 y_center_deg=90.0 pir_pin=2` が出る（F08）
- `Camera buffer size: 1` が出る（F13）。`was not accepted by the driver` が出ても、読み取りスレッド（F26）があるので古いフレームは使われない
- `[px2] pipeline start. capture_thread=true` が出る（F26）
- `watch_node ready. pir_debounce_ms=200 rewake_delay_ms=1000` が出る（F25）
- `Calibration aspect ratio ... differs` の WARN が出ない（F17）
- `px2: inference provider = trt (requested trt)` が出て、`NOT in use` の ERROR が出ない（F16）

パラメータが px3 に届くこと（F08）：

- `launch_px.sh` の `x_center_deg:=90.0` を一時的に `95.0` に変えて起動すると、`px3: params ... x_center_deg=95.0` と出て、サーボが 95° に動く

PIR（F25）：

- 人が入ると `watch_node: PIR HIGH` → `watch_node: PIR is HIGH → /px_wakeup = true` → `px2: enter DETECT+TRACK mode` の順に出る
- 人がカメラの外にいて PIR だけが反応している間、約 2 秒おきに DETECT と WATCH を往復する。気になる場合は `REWAKE_DELAY_MS=3000` などに上げる
- PIR が LOW に戻ると `watch_node: PIR LOW` が出て、再起動が止まる
- PIR の前に人が立ったまま起動して、DETECT に入る

追跡：

- 人を追っている間、INFO のログが 1 秒に 1 行（`px2[timing] ... age=...ms | det=1 err=(...)deg cmd=(...)deg`）になっている（F14）
- `age` が、おおむね 33 ms 以下（F26）
- 人が画面から出て約 1 秒で `px2: enter WATCH mode` が出る（F16）
- 見失った向きのまま止まり、再び検出したときに中央へ飛ばない（F05）
- 止まっている人に対して、サーボが細かく震えない。震える場合は `DEAD_ZONE=1.5` や `KD=0` を試す（F01、F03）
- 可動範囲の端まで追ったあと、人が戻るとすぐに追い返す（F06）
- WATCH から DETECT に入った直後に、古い映像を掴んで、すぐ WATCH に戻ってしまわない（F26）

計測：

- `TIMING_CSV=/ros2_ws/work/bench/results/check/live_trt.csv PROVIDER=trt ./launch_px.sh` で CSV ができ、27 列ある（F09、F21、F26、F27）
- `python3 bench/summarize.py bench/results/check` で「追従」の表が出る（F10、F22）
- 「ループ Hz」が約 30。約 15 なら `CAP_BUFFER=2` と比べる
- 止まっている人を追っているとき、CSV の `target_abs_x_deg` がほぼ一定になる。大きく揺れるなら `SERVO_LAG_MS=50` などを試す（F27）

保存：

- `SAVE_FRAMES=true` で `SeamlessTrack/frames/` に `detect_<番号>.png` だけができる。画像の色が実物と同じ（F11、F15、F24）

#### 4.3 DEBUG ログの出し方

毎フレームのログ（誤差、bbox、publish した角度）を見たいときは、`px3_system_launch.py` の px2 の `Node(...)` に次の 1 行を足して起動します。確認が終わったら消してください。

```text
ros_arguments=["--log-level", "px2:=debug"],
```

---

### 5. 計測と調整のしかた（段階 7 の残り）

#### 5.1 順番

1. **遅延を測る。** カメラの前でストップウォッチを映し、画面に出た時刻との差を見る。CSV の `frame_age_ms` + `pre_ms` + `infer_ms` + `post_ms` は、そのうちソフトの分
2. **`KD` を 0、0.3、0.6 で比べる。** モデルでは差は小さい（1〜2 cm）
3. **遅延が 100 ms 以下なら `KP=0.4` を試す。** 165 ms を超えていたら `KP=0.2` を試す

#### 5.2 遅延と Kp の目安

モデルでの見積もりで、実測ではありません。Kd はどれも 0.3 です。

| 遅延 | Kp 0.2 | Kp 0.3（既定） | Kp 0.4 |
|---|---|---|---|
| 約 100 ms | 安定 | 安定 | 安定 |
| 約 130 ms | 安定 | 安定 | 揺れ始める |
| 約 165 ms | 安定 | 揺れ始める | 発振 |
| 約 200 ms | 安定 | 発振 | 発振 |

#### 5.3 集計の読み方

- 誤差は、検出できたフレームだけで計算している。見失っている間のずれは入らないので、必ず検出率と一緒に見る
- 「取りこぼし」は、1 フレームだけ検出が途切れた場合も 1 回と数える。「WATCH に戻った回数」とは別
- 「ループ Hz」は、DETECT に入った最初のフレームを除いて計算している

#### 5.4 修正前の数字を測る場合

評価シナリオ S1〜S3 の基準（段階 6 完了時）は、修正前のコード（2026-11-18）で測ります。そのとき `SAVE_FRAMES=false` を付けてください。付けないと、PNG の保存でループが遅くなった状態を測ることになります。修正前のコードの CSV には誤差の列が無いので、数字として取れるのはループ Hz と推論時間です。

修正後のコードで、以前に近い制御を再現して測ることもできます（角度の切り捨てと、再検出時の中央戻りは再現されません）。

```bash
KD=6.0 DEAD_ZONE=2.0 CAP_BUFFER=0 LATEST_FRAME=false TIMING_CSV=... ./launch_px.sh
```

---

### 6. まだ入れていない修正

| 課題 | 内容 | 理由 |
|---|---|---|
| 5 | IR カメラの再キャリブレーション | 実機の作業（2〜3 時間）。縦横比の不一致の警告だけ入れた（F17） |
| 8 | 取り込みを 1280×720 にする（既定の変更） | 再キャリブレーションのあとに行う。`ACTIVE_W=1280 ACTIVE_H=720` で試すことはできる |
| 3、7 | 予測（絶対角方式 + カルマンフィルタ）と ID 追跡 | 段階 11（2〜3 日）。F27 の記録はその準備 |
| 2 | 角度を 0.1° 刻みにする | 段階 12（マイコンのファーム） |
| — | person 専用モデルへの切り替え | モデルの用意が要る（半日） |
| — | シリアル受信のずれ、ピン設定の送信結果の確認（`px3_servo_node.cpp`） | 依頼の範囲外（30 分） |
| — | 校正と取り込みの解像度を CI で調べる | 解像度は起動時の変数で変わるので、起動時の警告（F17）にした |
| — | S1〜S3 の計測とゲイン調整 | 実機の作業（半日） |

---

### 7. 差分の当て方と戻し方

`docs/04_fix_patch_2026-11-19.patch` は、2026-11-18 のコードに対する差分です（30 ファイル）。コードのほか、`docs/` に足した文書（この修正記録、ロードマップ、レビュー結果）も入っています。パッチのファイル自身は入っていません。

```bash
# 2026-11-18 のリポジトリの一番上で（パッチは先に別の場所へコピーしておく）
patch -p1 < 04_fix_patch_2026-11-19.patch
git mv SeamlessTrack/src/px2/data/.geek SeamlessTrack/src/px2/data/.gitkeep

# 修正を外す（このリポジトリの一番上で）
patch -R -p1 < docs/04_fix_patch_2026-11-19.patch
```

空のファイルの改名（`.geek` → `.gitkeep`）は patch に入らないので、手で実行します。このリポジトリには反映済みです。

このリポジトリは、パッチを当てたあとの状態です。パッチは、何を変えたかを確かめるためと、元に戻すために置いています。

---

### 8. 変更したファイルの一覧

2026-11-18 のコードと比べた一覧です。パスはリポジトリの一番上からです。

#### 8.1 新しいファイル（8 個）

| ファイル | 中身 | 修正 |
|---|---|---|
| `.clang-format` | C++ の整形の設定（推定したもの。以前作ったファイルがあれば置き換える） | F18 |
| `.gitignore` | git に入れないファイルの一覧（新規。以前作ったファイルがあれば置き換える） | F18 |
| `SeamlessTrack/src/px2/include/vision/latest_frame_grabber.hpp` | 別スレッドでカメラを読み続け、最新の 1 枚を渡すクラス | F26 |
| `SeamlessTrack/src/px2/include/control/command_history.hpp` | サーボへの指令角の履歴 | F27 |
| `docs/04_fix_log_2026-11-19.md` | この修正記録 | — |
| `docs/04_fix_patch_2026-11-19.patch` | 2026-11-18 のコードに対する差分 | — |
| `docs/05_roadmap_2026-11-19.md` | 改良ロードマップ | — |
| `docs/06_review_of_fixes_F01-F17.md` | 修正 F01〜F17 のレビュー結果と、その対応 | — |

#### 8.2 改名（1 個）

| 以前 | 今 | 修正 |
|---|---|---|
| `SeamlessTrack/src/px2/data/.geek` | `SeamlessTrack/src/px2/data/.gitkeep` | F19 |

#### 8.3 変更したファイル（23 個）

| ファイル | 主な変更 | 修正 |
|---|---|---|
| `SeamlessTrack/src/px2/src/inference.cpp` | パラメータ、制御ループ、計測 CSV、カメラの読み方、見失いの判定、起動要求の扱い、px3 へのパラメータ渡し | F02、F03、F05、F07〜F09、F11、F13、F14、F16、F17、F21、F24〜F27 |
| `SeamlessTrack/src/px2/include/inference.h` | 上に合わせたメンバの追加と削除（`kPkgPath` の廃止など） | 同上 |
| `SeamlessTrack/src/px2/include/control/axis_pd_controller.hpp` | D 項を dt で割らない形に。`observe()`、`resetAtServoDeg()`、範囲の制限、コメント | F01、F02、F05、F06、F20 |
| `SeamlessTrack/src/px2/include/vision/capture_settings.hpp` | カメラのバッファ枚数の指定 | F13 |
| `SeamlessTrack/src/px2/include/vision/camera_calibration.hpp` | 縦横比の不一致の検出 | F17 |
| `SeamlessTrack/src/px2/src/yolo_inference.cpp` | 前処理が元のフレームを書き換えない。検出ごとの標準出力の削除。CPU に落ちたときのメッセージ | F14〜F16 |
| `SeamlessTrack/src/px2/include/yolo_inference.h` | `preprocess()` の引数を `const` に | F15 |
| `SeamlessTrack/src/px2/src/tools/bench_yolo.cpp` | `preprocess()` の変更に合わせた | F15 |
| `SeamlessTrack/src/px3/src/px3_servo_node.cpp` | 角度の四捨五入、受信キュー 1 件、待ちと `/px3_ack` の削除、PIR の今の値の定期送信 | F04、F08、F12、F25 |
| `SeamlessTrack/src/px3/include/px3/px3_servo_node.h` | 上に合わせた変更 | F12、F25 |
| `SeamlessTrack/src/px3/src/watch_node.cpp` | PIR の今の値で起動する形に。再起動待ち | F25 |
| `SeamlessTrack/src/px3/include/px3/watch_node.h` | 上に合わせた変更 | F25 |
| `SeamlessTrack/src/px3_launch/launch/px3_system_launch.py` | 引数の追加（死帯、見失いの秒数、バッファ、読み取りスレッド、パス、サーボの遅れ、再起動待ち、`pir_pin`）。既定値の変更 | F03、F07、F08、F13、F16、F24〜F27 |
| `SeamlessTrack/launch_px.sh` | 調整用の変数の追加と説明。`SAVE_FRAMES` の既定を `false` に | F03、F11、F13、F16、F20、F24〜F27 |
| `SeamlessTrack/bench/summarize.py` | 「追従」の表。検出率、WATCH に戻った回数など | F10、F22 |
| `ci_checks/check_px_parameter_contract.py` | 名前付き定数の既定値を読めるように | F17 |
| `ci_checks/tests/test_check_px_parameter_contract.py` | 上のテストを 2 件追加 | F17 |
| `ci_checks/run_local.sh` | `max_step_deg` の除外を削除。`pir_pin` を px3 への受け渡しに追加 | F07、F08 |
| `.github/workflows/px-parameter-contract.yml` | 同上 | F07、F08 |
| `README.md`、`README_jp.md` | 変数の表、保存先、CI の説明、文書の一覧 | F20、F24 ほか |
| `docs/03_commands.md` | 変数の表、トラブル対応の表、`/pir/state` の説明 | F20、F23、F25 |
| `docs/WIRING.md` | `/pir/state` の説明 | F25 |

---

### 9. レビュー結果への対応

修正 F01〜F17 を別のエージェントがレビューした結果（`docs/06_review_of_fixes_F01-F17.md`）への対応です。指摘 7 件と提案 1 件は、すべて妥当と判断しました。

| # | 指摘 | 対応 | 状態 |
|---|---|---|---|
| R1 | `.clang-format` と `.gitignore` がリポジトリにない | F18。2 ファイルを追加 | **仮対応。以前作った 2 ファイルが正なので、手元で置き換える** |
| R2 | `data/.geek` は `.gitkeep` の打ち間違い | F19。改名 | 完了 |
| C1 | Kp を上げる前に、遅延を測る | F20。コメント、変数の説明、調整の順番（5 章）に反映 | 完了。遅延の計測は残り |
| C2 | バッファ 1 枚で fps が半分になることがある | 変数の説明とトラブル対応の表に追記（F20、F23） | **未確認。実機のループ Hz を見て判断する** |
| C3 | 集計の数字の読み方 | F21、F22。CSV の列と集計を追加 | 完了 |
| C4 | 起動順を変えたことの副作用 | F23。トラブル対応の表に追記 | 完了 |
| C5 | パスがコンテナ内の絶対パスで固定 | F24。パラメータ化 | 完了 |
| 段階 11 への提案 | 絶対角方式を土台にする | F27。指令角の履歴を CSV に記録 | 準備は完了。本体は段階 11 |

手元で残っている作業は 2 つです。

- R1：以前作った `.clang-format` と `.gitignore` があれば、置き換える
- C2：段階 7 の計測でループ Hz を見る。約 15 Hz なら `CAP_BUFFER=2` と比べる

---

# 4. 修正 F01〜F17 のレビュー(2026-11-19)

> 旧 `docs/06_review_of_fixes_F01-F17.md`。指摘 R1、R2、C1〜C5。

## PX4.4 修正 F01〜F17 のレビュー結果

Nov 19, 2026 · @oga

### 概要

修正 F01〜F17 はどれも意図どおりで、動作を壊すバグは見つかりませんでした。この文書には、レビューで新たに見つかった点だけを載せています。内訳は、すぐ直すもの 2 件と、調整・計測で気をつける点 5 件です。

- 対象：`px4.4-jetson-tracker-fixed_2026-11-19.zip`、`px44_fixes_2026-11-19.patch`、`docs/04_fix_log_2026-11-19.md`
- 確かめたこと：パッチ全体を読んだ。`ci_checks/run_local.sh` を実行した。制御ループのモデルでゲインを比べた
- CI：`.clang-format` を足せば、すべて合格（ALL CHECKS PASSED）

**対応状況（2026-11-19 追記）**：指摘 7 件はすべて妥当と判断し、修正 F18〜F27 として反映しました。2026-11-19 に実機で動作を確認済みです。依頼事項 6 件のうち 4 件が完了、2 件（R1、C2）は手元での作業が残っています。詳しくは末尾の「対応結果」を参照してください。

### すぐ直すもの（リポジトリ）

どちらもファイルを足すか名前を変えるだけで、コードは変えません。

| # | 問題 | 影響 | 直し方 |
| --- | --- | --- | --- |
| R1 | `.clang-format` と `.gitignore` がリポジトリにない | GitHub の `cpp-ci` が全ファイルで失敗する。`yolo11.onnx`・engine・ONNX Runtime の tgz を誤ってコミットするおそれがある | 以前作った 2 ファイルをリポジトリの一番上に追加する。修正記録の「推定した設定」ではなく、このファイルを正とする |
| R2 | `SeamlessTrack/src/px2/data/.geek` | `.gitkeep` の打ち間違い。中身は空なので、今は困らない | `git mv .geek .gitkeep` |

### 調整と計測で気をつける点

#### C1. Kp を上げる前に、遅延を測る（最重要）

今の制御は「位置に足していく」形（`pos += Kp×誤差 + Kd×誤差の変化`）です。この形では、Kp は実質的に**積分**のゲイン、Kd は実質的に**比例**のゲインとして効きます。サーボが動き終わるまでの間、同じ誤差を毎フレーム足し続けるので、遅延が長いほど行き過ぎます。

モデル計算の結果です（30 Hz、5 m 先で 1.3 m/s で歩く。実測ではありません）。

| 設定 | 遅延 70 ms：S2 平均誤差 | 遅延 150 ms：S2 平均誤差 | 遅延 150 ms：S1 指令変化 / 秒 |
| --- | --- | --- | --- |
| Kp 0.3、Kd 0 | 15 cm | 17 cm | 11.6 |
| Kp 0.3、Kd 0.3（既定） | 14 cm | 16 cm | 9.6 |
| Kp 0.3、Kd 0.6 | 14 cm | 15 cm | 9.2 |
| Kp 0.4、Kd 0.3 | 11 cm | **43 cm（発振）** | **28.3** |

- Kd を 0〜0.6 で変えても、差は 1〜2 cm。修正記録の「KD=0 / 0.3 / 0.6 を比べる」はそのままでよい
- Kp 0.4 は遅延が短いときだけ効き、長いと発振する
- 順番は「ストップウォッチで遅延を測る → Kp 0.4 を試す」。遅延が 100 ms を超えていたら、Kp は 0.3 のままにする
- コードのコメントと文書で、この「実質的な意味」を一言書いておくと、調整する人が迷いません

#### C2. バッファ 1 枚で fps が半分になることがある

V4L2 のカメラでは、`CAP_PROP_BUFFERSIZE=1` にすると読み取りが 1 フレームおきになることがあります。計測 CSV の `loop_ms` が約 66 ms なら、`CAP_BUFFER=2` と比べてください。

#### C3. 集計（summarize.py）の数字の読み方

- 「見失い」は、1 フレームだけ取りこぼした場合も 1 回と数える。WATCH に戻った回数とは別物
- 誤差は検出できたフレームだけで計算している。見失っている間の大きなずれは平均に入らない
- 「指令変化 / 秒」は横（`cmd_x_deg`）だけ

提案：集計に「検出率（n\_det / n）」と「WATCH に戻った回数」の列を足す。誤差は、検出率と一緒に見る。

#### C4. 起動順を px2 → px3 に変えたことの副作用（軽微）

- px2 の初期化（カメラを開く、エンジンを読む）で失敗すると、px3 が作られない。そのためサーボが中央に動かない
- px3 の起動（4 秒待ち）が、エンジンを読み終わったあとになる
- 実害はほぼない。「サーボが動かない」ときは、まず px2 の起動ログを見る

#### C5. パスがコンテナ内の絶対パスで固定（以前から）

`inference.h` の `kPkgPath = "/ros2_ws/work/src/px2/"` で、モデル・校正ファイル・保存画像の場所が決まります。コンテナの外では動きません。段階 10 で、パラメータにするか `ament_index` で探す形にするとよいです。

### 段階 11 への提案

「撮影したときのサーボ角＋誤差＝人の絶対角」を出して、そこへ向ける方式も、同じモデルで試しました。

| 方式 | 遅延 150 ms：S2 平均誤差 | 遅延 150 ms：S1 指令変化 / 秒 |
| --- | --- | --- |
| 今の方式（既定のゲイン） | 16 cm | 9.6 |
| 絶対角方式（予測なし） | 28 cm | 0.4 |

- 遅延が長くても揺れない。ただし予測がないと、動く人には遅れる
- 段階 11 でカルマンフィルタを入れるときは、この方式を土台にするのがよい。人の絶対角を状態にして、遅延の分だけ先を狙う
- そのためには、「フレームを撮った時刻のサーボ角」が要る。今は指令角の履歴を持っていないので、履歴を残す仕組みを先に入れる

### 依頼事項

- [ ] R1：`.clang-format` と `.gitignore` をリポジトリに追加する — **仮のファイルを追加済み（F18）。以前作った 2 ファイルへの置き換えが残り**
- [x] R2：`.geek` を `.gitkeep` に名前を変える — 完了（F19）
- [x] C1：段階 7 の手順を「遅延を測る → KD を比べる → 遅延が 100 ms 以下なら KP=0.4 を試す」の順に書き換える — 完了（F20、ロードマップ 6.1 節）
- [ ] C2：`loop_ms` を見て、約 66 ms なら `CAP_BUFFER=2` と比べる — **未確認。段階 7 の計測で確かめる（ロードマップの課題 26）**
- [x] C3：`summarize.py` に検出率と WATCH に戻った回数を足す — 完了（F21、F22）
- [x] C5：段階 10 の作業に「`kPkgPath` を固定しない」を足す — 完了（F24。作業に足すだけでなく、コードも直した）

モデル計算の前提：1 軸（横）、サーボは速度上限 350°/s と遅れ 20 ms、検出の揺れ 0.3°、整数度の四捨五入、死帯 1°、5 通りの乱数の平均。実機では S1〜S3 の計測で確かめる。

### 対応結果（2026-11-19 追記）

指摘をコードと照らして確かめ、7 件とも妥当と判断しました。修正は F18〜F27 として入れ、2026-11-19 に実機で動作を確認しています。修正箇所（ファイルと行番号）は `docs/04_fix_log_2026-11-19.md`、全体の状態は「PX 改良ロードマップ（2026-11-19 改訂）」にあります。

| # | 判定 | 確かめたこと | 対応 | 状態 |
| --- | --- | --- | --- | --- |
| R1 | 妥当 | 受け取った zip にも、修正版の zip にも 2 ファイルは入っていなかった | F18。`.clang-format`（元のコード 15 ファイルが差分 0 になる設定を推定）と `.gitignore`（新規）を追加 | 仮対応。以前作った 2 ファイルが正なので、手元で置き換える |
| R2 | 妥当 | `.geek` は 0 バイト。`Docker/third_party/` には正しい `.gitkeep` がある | F19。改名した。patch には入らないので、patch を使う場合は `git mv` を手で実行する | 完了 |
| C1 | 妥当 | 別の簡易モデルでも同じ向きの結果になった | F20。コメント、変数の説明、README、修正記録、ロードマップの手順に反映 | 完了。遅延の計測は段階 7 に残る |
| C2 | 妥当 | V4L2 の UVC カメラで起きることがある挙動 | `launch_px.sh` の `CAP_BUFFER` の説明と、トラブル対応の表に追記（F20、F23） | 未確認。実機のループ Hz を見て判断する |
| C3 | 妥当 | 3 点ともコードのとおりだった | F21、F22。CSV に `session_id` と `to_watch` を追加。集計に検出率、DETECT に入った回数、WATCH に戻った回数を追加 | 完了 |
| C4 | 妥当（軽微） | px2 の初期化で例外が出ると px3 は作られない | F23。`docs/03_commands.md` のトラブル対応の表に追記 | 完了 |
| C5 | 妥当 | モデル・校正ファイル・保存先が同じ定数で決まっていた | F24。`kPkgPath` を廃止し、`model_path`、`calib_path`、`save_dir` をパラメータにした | 完了 |
| 段階 11 への提案 | 妥当 | 絶対角方式には、撮影時のサーボ角が要る | F27。指令角の履歴を残し、撮影時の指令角と人の絶対角を CSV に記録（制御にはまだ使っていない） | 準備は完了。本体は段階 11 |

指摘に関連して、あわせて入れた修正が 2 件あります。F25（PIR の起動を「今 HIGH かどうか」で判定する形に変更）と F26（別スレッドでカメラを読み続け、最新の 1 枚だけを使う）です。

#### レビューへの補足

確認の途中で分かったことが 3 つあります。

1. **C1：遅延がさらに長いと、既定の Kp 0.3 でも発振する。** 別の簡易モデルでは、Kp 0.4 は遅延 約 130 ms で揺れ始め、Kp 0.3 も約 165 ms で揺れ始め、約 200 ms で発振しました。Kp 0.2 は 200 ms でも安定でした（Kd はどれも 0.3。実測ではありません）。そのため手順に「遅延が 165 ms を超えていたら KP=0.2 を試す」を足しています。
2. **C1：S1 の指令変化の数は、2 つのモデルで合っていない。** 遅延 150 ms・既定のゲインで、このレビューのモデルは 9.6 回 / 秒、別の簡易モデルは 0.5〜1.9 回 / 秒です。サーボのモデルが違うためと考えます。どちらが近いかは、S1 の実測で分かります。
3. **C3：検出率が高めに出る原因が、もう 1 つあった。** 集計は `first_frame=1` の行を除いていましたが、px2 は「最初に検出するまで」の行をすべて `first_frame=1` にしていました。そのため、検出できなかった行が集計から落ちていました。同じ CSV（656 行）で、以前の集計は 99%、直したあとは 89% です。F21 で `first_frame` を「DETECT に入った最初の 1 フレームだけ 1」に直しています。

#### 対象のファイル（現在）

このレビューの対象だった 3 つのファイルは、リポジトリの中の次のファイルに置き換わっています。

- コード一式：このリポジトリ（修正 F01〜F27 を反映済み）
- `docs/04_fix_patch_2026-11-19.patch`（2026-12-01 にリポジトリから削除。git の履歴（v4.3 タグの前のコミット）にある）（2026-11-18 のコードに対する差分）
- `docs/04_fix_log_2026-11-19.md`（修正 F01〜F27 の記録）

全体の状態と今後の段階は `docs/05_roadmap_2026-11-19.md` にあります。

---

# 5. 改良ロードマップ(2026-11-19)

> 旧 `docs/05_roadmap_2026-11-19.md`。課題 1〜28 と段階 1〜13 の元の記録。今の状態は `docs/IDS.md`、今の結果は README。

## PX 改良ロードマップ（2026-11-19 改訂）

2026-11-19

### 1. 概要

次にやるべきことは、推論の高速化ではなく制御の修正と、その効果の計測です。課題 28 個のうち 23 個は修正が済み、2026-11-19 に実機で動作を確認しました。

PX は、夜間に人を見つけてカメラを向け続ける（pointing） 2 軸のトラッキング装置です。個人プロジェクトで、成果は GitHub で公開しています（リポジトリ名 PX4）。

この文書は 6 つの節に分かれています。

| 節 | 中身 |
| --- | --- |
| 1. 概要 | 方針と、この文書の読み方 |
| 2. 現状 | 今の構成、完了した段階、推論速度、コードに入れた修正 |
| 3. 課題 | 追いきれない症状と、課題 28 個の内訳 |
| 4. 修正箇所：対応済み | 修正が済んだ課題 23 個 |
| 5. 修正箇所：未対応 | 残っている課題 5 個と、番号のない修正 2 件 |
| 6. note | 今後の段階、計測のしかた、見積もり、訂正、対象外、用語、改訂履歴 |

次の作業は、遅延の計測、評価シナリオ S1〜S3 の計測、ゲインの調整です（6 節の「段階 7」）。

元にしたのは、元のロードマップ、2026-11-18 時点の PX4 のコード、2026-11-19 のコードレビュー、修正のレビュー結果（`docs/06_review_of_fixes_F01-F17.md`）、修正記録（`docs/04_fix_log_2026-11-19.md`）です。

### 2. 現状

段階 1〜6 と 9a は完了しています。段階 7 と 10 は、コードの修正が済み、計測と一部の作業が残っています。修正はすべて、2026-11-19 に実機で動作を確認しました。

| 層 | 中身 |
| --- | --- |
| 計算機 | Jetson Orin Nano 8GB（JetPack 6.2.1）。ROS 2 Humble を Docker で動かす |
| 起動 | PIR センサー（SB612B → Arduino D2）が HIGH の間、待機（WATCH）から検出・追跡（DETECT_TRACK）に移る。立ち上がりの瞬間ではなく、今の値で判定する |
| カメラ | ELP IR USB カメラ。1920×1080、30 fps。別スレッドで読み続け、最新の 1 枚だけを使う |
| 検出 | YOLO11n（COCO の person クラスだけ使う）。TensorRT FP16 / FP32 または ONNX Runtime CPU |
| 制御 | 画像中心とのずれ → 角度の誤差 → 増分 PD 制御。既定は Kp 0.3、Kd 0.3（1 フレームあたり）、死帯 1°、1 回の最大 3° |
| 駆動 | Arduino（Telemetrix）→ ホビーサーボ 2 軸（パン・チルト）。四捨五入した整数の角度で指令 |

#### 完了した段階

| # | 内容 | 結果 |
| --- | --- | --- |
| 1 | Jetson のセットアップ | JetPack 6.2.1（L4T R36.4） |
| 2 | ソフトウェアの再現 | Docker イメージ px-jetson:latest（ROS 2 Humble、TensorRT 10.3） |
| 3 | ハードウェアの再現 | PC を Jetson に置き換え。Arduino・サーボ・PIR の配線はそのまま |
| 4 | システム全体の再現 | ソフトとハードを合わせて動作確認 |
| 5 | リモート操作 | SSH、Tailscale、VNC（起動時に自動で立ち上がる） |
| 6 | TensorRT 対応 | 起動時に PROVIDER=cpu / trt を選べる。リポジトリを PX4 として整理 |
| 9a | PIR の取りこぼしをソフトで直す | 「今 HIGH かどうか」で起動する形に変更（F25） |

#### 推論速度（オフライン計測、2026-11-18）

| 方式 | 1 フレームの時間 |
| --- | --- |
| CPU（ONNX Runtime 1.14） | 約 88 ms |
| TensorRT FP32 | GPU 計算 8.6 ms |
| TensorRT FP16 | GPU 計算 5.4 ms。前処理・後処理を含めて 10.3 ms（約 97 FPS） |

FP16 の 10.3 ms の内訳は、前処理 3.7 ms、推論 6.6 ms、後処理 0.02 ms です。カメラは 30 fps（約 33 ms 間隔）なので、推論ではなくカメラが速度の上限を決めています。

#### コードに入れた修正（2026-11-19）

修正 27 件（F01〜F27）を入れました。変更したファイルは 23 個、新しいファイルは 8 個です。修正ごとの箇所、動きが変わった点、確認に使った項目は `docs/04_fix_log_2026-11-19.md` にあります。差分は `docs/04_fix_patch_2026-11-19.patch`（2026-12-01 にリポジトリから削除。git の履歴（v4.3 タグの前のコミット）にある） の 1 つにまとめています。

先に PC 上の代わりの環境（x86、ROS 2 Jazzy、動画ファイルをカメラの代わり、仮想シリアルを Arduino の代わり）で、ビルド、CI のチェック、3 ノードを通した動作を確かめました。そのあと 2026-11-19 に実機（Jetson、実物のカメラとサーボ）で動作を確認し、問題はありませんでした。追従誤差がどれだけ減ったか（S1〜S3）は、まだ測っていません。

### 3. 課題

普通に歩く人を追いきれず、中心から 20〜30 cm ほどずれます（体感）。原因と関連する問題は 28 個あり、23 個が対応済み、5 個が未対応です。

課題は 3 回に分けて見つかりました。番号はその順です。

| 番号 | 見つかった場所 | 個数 | 対応済み | 未対応 |
| --- | --- | --- | --- | --- |
| 1〜11 | 元のロードマップ（2026-11-19 初版） | 11 | 7 | 4（課題 3、5、7、8） |
| 12〜20 | 2026-11-19 のコードレビュー | 9 | 9 | 0 |
| 21〜28 | 修正 F01〜F17 のレビュー（別のエージェント）と、その確認 | 8 | 7 | 1（課題 26） |
| 合計 |  | 28 | 23 | 5 |

主な原因は 4 つに分けられます。

- **制御**：D 項が強すぎた、死帯が広い、角度を切り捨てていた、再検出で中央に戻っていた（課題 1、2、4、6、16、17、19、25）
- **遅延と古いフレーム**：PNG の二重保存、古いフレームの使用、遅延の補償がない（課題 3、8、12、13、26、28）
- **起動と追跡の取りこぼし**：PIR の取りこぼし、ID 追跡がない（課題 7、14）
- **設定・計測・リポジトリ**：パラメータが届かない、計測の列が足りない、パスの固定など（課題 5、9、10、11、15、18、20〜24、27）

4 節と 5 節の表の見方は次のとおりです。

- 「対応済み」は、コードに入れて、2026-11-19 に実機で動作を確認したという意味です。追従誤差がどれだけ減ったか（S1〜S3）は、まだ測っていません
- F の番号は修正の ID です。修正箇所（ファイルと行番号）は `docs/04_fix_log_2026-11-19.md` にあります
- 「段階」は、6 節の段階の番号です。R と C は、修正のレビュー結果の番号です

### 4. 修正箇所：対応済み

課題 23 個は修正が済み、2026-11-19 に実機で動作を確認しました。対応する修正は F01〜F27 の 27 件です。

| # | 原因 | 何が起きていたか | 影響・補足 | 対応（修正 ID） | 段階 |
| --- | --- | --- | --- | --- | --- |
| 1 | D 項が強すぎる（Kd 0.2、誤差の変化を dt で割る） | 検出枠の揺れを増幅して発振する。ループが速いほど強くなる | 元の記述より強い問題だった。30 Hz では Kd ÷ dt = 6.0 で、P 項（0.3）の約 20 倍。必要な量の約 6 倍を指令し、毎回 3° の上限に当たっていた | F01。dt で割らない形にし、既定を 0.3 に | 7 |
| 2 | 死帯 2° ＋ 整数の角度指令（切り捨て） | 最大約 3° の誤差が残る。5 m 先で約 26 cm | 0.1° 刻みにする作業は段階 12 に残る | F03、F04。死帯 1.0°、四捨五入 | 7 |
| 4 | 1 回の最大量の既定値が食い違う | launch は 3°、コードの既定値は 1.2° | — | F07。3.0° に統一し、CI の除外を外した | 7 |
| 6 | 再検出のたびに位置を 0 に戻す | 見失って再検出すると、サーボが中央へ飛ぶ | — | F05。今のサーボ角から再開 | 7 |
| 9 | 推論が遅い（CPU 約 88 ms） | 制御の周期が推論に縛られる | TensorRT が失敗すると黙って CPU に落ちる点は課題 20 | TensorRT 対応（段階 6） | 6 |
| 10 | 区間ごとの時間が分からない | どこが遅いか比べられない | — | F09、F10、F21、F22。CSV は 27 列。集計に追従の表 | 7 |
| 11 | 毎フレームのログが多い。前処理が元のフレームを上書きする | 余分な遅延とばらつき。保存画像の赤と青が入れ替わる | 検出ごとの標準出力も対象 | F14、F15 | 10 |
| 12 | 検出時に 1080p の PNG を 2 枚保存していた（既定で保存する設定） | ループが 30 Hz 出ない。PC 上の計測では PNG 1 枚に 22〜29 ms かかった | 影響：大。bench のスクリプトは保存なしで測るので、普段の起動と計測の条件が違っていた | F11。1 フレーム 1 枚、既定は保存なし | 7 |
| 13 | サーボ指令の受信キューが 10 件で、1 件ごとに 30 ms 待つ | 送る間隔がばらつくと、指令が最大で約 30 ms 遅れる | 影響：小。当初の見立て「最大約 300 ms」は誤り（6 節の訂正を参照） | F12。キュー 1 件、待ちなし | 7 |
| 14 | PIR の起動を取りこぼす経路がソフトにある | 人が来ても反応しないことがある。PIR 本体の問題と区別がつかない | 影響：大。経路は 3 つあった（6 節を参照） | F25。「今 HIGH かどうか」で起動する形に変更 | 9a |
| 15 | px3 に launch のパラメータが届かない | `x_center_deg` などを変えても px3 は既定値のまま | 影響：中。値がたまたま同じなので表に出ていなかった | F08。px2 経由で px3 に渡す | 7 |
| 16 | 可動範囲の端で位置が溜まり続ける | 端まで追ったあと、戻るのが遅れる | 影響：中 | F06 | 7 |
| 17 | 死帯の中では前回の誤差が更新されない | 死帯を出た瞬間の D 項が跳ねる | 影響：中 | F02 | 7 |
| 18 | 見失いの判定がフレーム数 | ループの速さで WATCH に戻るまでの時間が変わる | 影響：小 | F16。秒で判定。パラメータ名は `lost_timeout_s` | 10 |
| 19 | 死帯がコードに固定されていた | 調整のたびにビルドが必要 | 影響：小 | F03。`DEAD_ZONE` で変えられる | 7 |
| 20 | TensorRT が失敗すると黙って CPU に落ちる | 1 フレーム約 88 ms に戻っても、ログを見ないと気づかない | 影響：小 | F16。起動時に ERROR、追跡中は 10 秒ごとに WARN | 10 |
| 21 | `.clang-format` と `.gitignore` がリポジトリにない（R1） | GitHub の `cpp-ci` が全ファイルで失敗する。重いファイルを誤ってコミットするおそれがある | 影響：中。入れたのは推定・新規のファイル。以前作ったものがあれば置き換える | F18 | — |
| 22 | `data/.geek` は `.gitkeep` の打ち間違い（R2） | 今は困らない | 影響：小 | F19 | — |
| 23 | 集計の検出率が高めに出る。WATCH に戻った回数が分からない（C3） | 検出できなかった行が集計から落ちていた。同じ CSV で 99% と出ていたものが、正しくは 89% | 影響：中 | F21、F22 | 7 |
| 24 | モデル・校正ファイル・保存先がコンテナ内の絶対パスで固定（C5） | コンテナの外では動かない。検出画像がソースの中に溜まる | 影響：小 | F24。パラメータ化。既定は `share/px2/weights/` と `frames/` | 10 |
| 25 | Kp と Kd の実質的な意味が、コードにも文書にも書かれていない（C1） | Kp は実質的に積分、Kd は実質的に比例。遅延を測らずに Kp を上げると発振する | 影響：大。遅延の計測は段階 7 に残る | F20。コメントと変数の説明、調整の順番を追記 | 7 |
| 27 | 起動順を px2 → px3 に変えた副作用（C4） | px2 の初期化で失敗すると px3 が作られず、サーボが中央に動かない | 影響：小 | F23。トラブル対応の表に追記 | — |
| 28 | フレームを撮った時刻のサーボ角が分からない | 人の絶対角を出せないので、予測（段階 11）を組めない | 影響：中。制御にはまだ使っていない | F27。指令角の履歴を残し、CSV に記録 | 11 |

この表に出てこない修正が 3 件あります。F13（カメラのバッファ 1 枚の要求）と F26（別スレッドで最新の 1 枚を渡す）は課題 8 の一部、F17（縦横比が違うときの警告、CI の照合の拡張）は課題 5 の一部です。どちらの課題も作業が残っているので、5 節に載せています。

### 5. 修正箇所：未対応

残っているのは、課題 5 個と、課題の番号を付けていない修正 2 件です。次に着手するのは課題 26 の確認（段階 7 の計測と一緒に行う）です。

| # | 原因 | 何が起きるか | 済んでいること | 残っていること | 工数 | 段階 |
| --- | --- | --- | --- | --- | --- | --- |
| 3 | 遅延の補償がない | 動く人には「角速度 × 遅延」の分だけ必ず遅れる | 準備（指令角の履歴、F27） | 絶対角方式とカルマンフィルタで、遅延の分だけ先を狙う | 段階 11 全体で 2〜3 日 | 11 |
| 5 | カメラ校正の値が正しくない | 角度の換算がずれる。今のファイルは fx 1308、fy 1074、RMS 4.56 px で不自然 | 縦横比が違うときの警告（F17）。コードは IR 用のファイルを読んでいる | IR カメラを 1280×720 で取り直す。fx と fy がほぼ同じ、RMS 1 px 未満を確かめる | 2〜3 時間 | 8（段階 11 の前まで） |
| 7 | ID 追跡がない | 一番大きい枠を選ぶだけなので、別の人に乗り換える | なし | ID 追跡（ByteTrack など）を入れる | 段階 11 に含む | 11 |
| 8 | 古いフレームを使う | 「少し前の位置」を追う | バッファ 1 枚の要求（F13）、別スレッドで最新の 1 枚を渡す形（F26）、720p への切り替えの変数 | 取り込みの既定を 1280×720 にする。再キャリブレーションのあとに行う | 30 分 + 計測 | 10 |
| 26 | バッファ 1 枚で fps が半分になるカメラがある（C2） | ループが約 15 Hz になる | `CAP_BUFFER` で枚数を変えられる | 実機のループ Hz を見る。約 15 Hz（`loop_ms` が約 66 ms）なら `CAP_BUFFER=2` と比べ、既定を変える | 計測に含む | 7 |
| — | person 専用のモデルでない | COCO 80 クラスのモデルから person だけを使っている | なし | person だけを検出するモデルに切り替え、エンジンを作り直す | 半日 | 10 |
| — | シリアル受信の小さな不具合 | 長さの値が壊れると区切りがずれたままになる。ピン設定の送信に失敗しても気づけない | なし | `px3_servo_node.cpp` の `read_loop` と `send_set_pin_mode` を直す | 30 分 | 10 |

課題 2 のうち「角度を 0.1° 刻みにする」は、マイコンのファームを自作する作業です。段階 12（任意）として 6 節に載せています。

### 6. note

1〜5 節に入らないことをまとめています。今後の段階、計測のしかた、見積もり、訂正と補足、対象外、用語、改訂履歴の順です。

#### 6.1 今後の段階（7〜13）

次の作業は段階 7 の計測です。段階 1〜6 と 9a は完了しています（2 節）。

| 段階 | 内容 | 残りの目安 | 前提 | 状態 |
| --- | --- | --- | --- | --- |
| 7 | 計測と制御の修正 | 半日（遅延と S1〜S3 の計測、ゲインの調整） | なし（すぐ始められる） | コードの修正は済み。計測が残り |
| 8 | 配線強化とカメラの再キャリブレーション | 数日 | 9 と同時に決める | 未着手 |
| 9 | 起動センサーを安定した方式に変える | 数日 | 9a のあとも反応しないことが残る場合だけ。8 と同時 | 未着手（要否は様子を見て判断） |
| 10 | コードの整理 | 半日 + 再キャリブレーションのあとの 720p 化 | 720p 化は 8 のあと | 大部分は済み。5 節の 3 件が残り |
| 11 | 予測と追跡 | 2〜3 日 | 7 の計測、再キャリブレーション | 準備は済み（F27）。本体は未着手 |
| 12 | サーボ制御をマイコンに移す（任意） | 3〜5 日 | 8 の配線替えと時期を合わせる | 未着手 |
| 13 | 強化学習（シミュレーション → 実機） | 1〜2 週 | 7〜12 | 未着手 |

**段階 7：計測と調整（最優先）。** 今の誤差を数字で押さえ、制御の修正の効果を測ります。完了の目安は、S2 の平均誤差が直す前の半分前後になることです。

- [ ] 遅延を測る。カメラの前でストップウォッチを映し、画面に出た時刻との差を見る
- [ ] ループ Hz を見る。約 15 Hz（`loop_ms` が約 66 ms）なら `CAP_BUFFER=2` と比べる（課題 26）
- [ ] 直す前の基準を測る。修正前のコード（2026-11-18）で、`SAVE_FRAMES=false` を付けて S1〜S3 を測る
- [ ] 修正後のコードで S1〜S3 を測る
- [ ] `KD=0`、`KD=0.3`、`KD=0.6` を比べる。モデルでは差は 1〜2 cm
- [ ] 遅延が 100 ms 以下なら `KP=0.4` を試す。165 ms を超えていたら `KP=0.2` を試す
- [ ] 測ったループ周波数と遅延をモデル計算に入れ、モデルを答え合わせする。このモデルは 13 でも使う

調整の順番は「遅延を測る → KD を比べる → KP を試す」です。この制御は位置に足していく形なので、Kp は実質的に積分、Kd は実質的に比例として効きます。Kp は遅延が長いほど行き過ぎます。S1 で指令が細かく揺れる（ハンチング）なら、死帯を少し上げます（`DEAD_ZONE=1.5`）。

Kd の単位は以前と違います。新しい Kd = 以前の Kd ÷ dt です。元のロードマップの案「Kd 0.2 → 0.02」は、30 Hz では新しい単位で 0.6 に当たります。

**段階 8：配線強化とカメラの再キャリブレーション。** 線が抜けたり接触が悪くなったりするのをなくし、カメラの角度換算を正しくします。

- ネジ端子シールド、5V / GND の分配を基板かレバー式コネクタに、ロック付きコネクタ（JST-XH）
- サーボ用に別の 5V 電源（2A 以上、GND は共通）
- 3D プリンタでカメラとセンサーのマウントを作り、土台にネジ止め
- 付け直したら、IR カメラを 1280×720 でキャリブレーションし直す（課題 5）

再キャリブレーションは段階 11 の前までに済ませます。閉ループの追従では換算のずれはゲインのずれになるだけですが、角速度を使う予測（11）では誤差になります。

**段階 9：起動センサーを安定した方式に変える。** 9a（F25）のあともしばらく使って「反応しない」が残る場合だけ進みます。その場合の原因は、センサー本体か取り付けです。センサーが変わるとマウントの形も変わるので、8 と同時に決めます。

| 候補 | 良い点 | 気になる点 |
| --- | --- | --- |
| ミリ波レーダー | 止まっている人も検知でき、誤検知が少ない | 部品の追加と配線の変更が必要 |
| カメラの差分検知 | センサーを足さない。今の IR カメラで動きを見る | 待機中もカメラと Jetson が動き続ける |
| PIR の改善 | 部品はそのまま | 配線・取り付け・再検知の処理を見直しても限界がある |

**段階 10：コードの整理。** 残りは 5 節の 3 件（720p の既定化、person 専用モデル、シリアル受信の修正）です。前処理の GPU 化と INT8 化は後回しにします。ループはカメラの 30 fps で頭打ちで、推論はもう十分速いためです。

**段階 11：予測と追跡。** 遅延による追従遅れ（課題 3）と、人の乗り換え（課題 7）をなくします。

- 土台は「絶対角方式」にする。フレームを撮ったときのサーボ角 + 誤差 = 人の絶対角。これを状態にして、カルマンフィルタで角度と角速度を推定し、測った遅延の分だけ先を狙う。一瞬見失っても、予測でつなぐ
- 撮影時の指令角と人の絶対角は、もう CSV に記録している（`servo_at_capture_*`、`target_abs_*`、F27）。段階 7 の計測の CSV で、この方式を先に検討できる
- サーボは位置を読めないので、履歴にあるのは指令角。実際の角度との差は `SERVO_LAG_MS` で補う
- ID 追跡（ByteTrack など）で、同じ人を追い続ける
- 参考：rm_auto_aim（MIT）。「検出 → 追跡 → マイコンへ送信」という構成が PX と同じ
- ここでできた「PD 制御＋予測」を、13 の強化学習と比べるときの基準にする

**段階 12：サーボ制御をマイコンに移す（任意）。** 角度を 1° 刻みではなく 0.1° 刻みで、なめらかに動かします（課題 2 の残り）。

- 今は Arduino が「受け取った整数の角度をそのまま出すだけ」になっている
- 自作ファーム（RP2040 / STM32 / ESP32）に替える。Jetson は目標角と角速度を送り、マイコンが 200 Hz〜1 kHz で補間して動かす
- これで死帯を 0.5° まで下げられる
- 任意：位置を読めるシリアルサーボか、ジンバル用モーターに替える。段階 11 の「指令角と実際の角度の差」もなくなる

**段階 13：強化学習（シミュレーション → 実機）。** 制御を強化学習で学ばせ、シミュレーションで学んだものを実機で動かします（sim-to-real）。

- 保管してある MuJoCo のシミュレーションを戻し、学習環境（Gymnasium）にする
- 遅延・ノイズ・サーボの特性・歩き方をランダムに変えて、PPO で学習させる。ランダムにする範囲は 7 の実測値から決める
- GPU マシンで学習 → ONNX → TensorRT で Jetson に載せ、実機で低速から確かめる
- 11 の「PD 制御＋予測」と、同じシナリオ（S1〜S3）で比べる

#### 6.2 評価方法

どの段階も、同じ 3 つのシナリオで前後を測り、記録表に数字を残します。床の、カメラから 5 m の位置に、横 4 m の線を貼っておきます。

| シナリオ | やり方 | 見る数字 |
| --- | --- | --- |
| S1 静止 | 5 m 先に 30 秒立つ | 誤差の平均、1 秒あたりの指令の変化回数（ハンチングの有無） |
| S2 普通の歩行 | 線の上を約 1.3 m/s（4 m を約 3 秒）で 5 往復 | 誤差の平均と 95% 値（度と cm）、見失った回数 |
| S3 ゆっくり歩行 | 同じ線を約 0.7 m/s で 5 往復 | S2 と同じ |

数字は次の手順で取れます。

```bash
# コンテナ内。シナリオごとに CSV を分ける
TIMING_CSV=/ros2_ws/work/bench/results/stage7/live_s2.csv PROVIDER=trt ./launch_px.sh
python3 bench/summarize.py bench/results/stage7 --distance-m 5
```

集計の「追従」の表に、検出率、ループ Hz、横の誤差の平均と 95% 値（度と cm）、指令変化 / 秒（横と縦）、取りこぼしの回数、WATCH に戻った回数、フレームの古さが出ます。誤差は、検出できたフレームでの「画像の中心からのずれ」です。見失っている間のずれは入らないので、必ず検出率と一緒に見ます。

修正前のコードの CSV には誤差の列が無いので、基準（段階 6 完了時）で数字として取れるのはループ Hz と推論時間です。誤差は目視か、動画から測ります。

#### 6.3 記録表（測るたびに埋めていく）

| 段階 | ループ Hz | 推論 ms | S1 指令変化 / 秒 | S2 平均誤差 | S2 95% 値 | S3 平均誤差 | 見失い |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 6 完了時（基準、保存なし） |  |  |  |  |  |  |  |
| ＋7、9a、10 の修正（今のコード。2026-12-01、30 fps・Kp 0.15、人まで 2.0 m） | 31 | 6.2 | 2.4 | 3.9°（約 14 cm、0.74 m/s） | 7.6° | 2.7°（約 10 cm、0.52 m/s） | 0 / 9 回 |
| PD だけ、横の目標を主点に（2026-12-11） | 31 | 6.1 | 2.8 | 4.27°（約 15 cm） | 7.8° | 3.15°（約 11 cm） | 0 / 7 回 |
| ＋予測つき PD（既定。先読み 0.12 秒、横だけ。2026-12-11） | 31 | 6.2 | 4.4 | 2.18°（約 8 cm） | 5.2° | 1.51°（約 5 cm） | 0 / 3 回 |
| ＋10 720p を既定に |  |  |  |  |  |  |  |
| ＋11 予測 |  |  |  |  |  |  |  |
| ＋12 マイコン |  |  |  |  |  |  |  |
| 13 強化学習 |  |  |  |  |  |  |  |

2026-12-01 の計測について: 評価方法（6.2）の 5 m・1.3 m/s ではなく、2.0 m の線で測った（部屋の広さのため）。歩く速さは実際の値。
誤差は px2 の横の誤差（画像の中心と枠の中心の角度）の平均。遅延は、人が動いてからカメラが動き出すまで 約 200 ms。
記録は px-mujoco の `data/real/2026-12-01/`。

まだ記録していない実機の結果が 4 つあります。分かったら書き足します。
- 【2026-12-01】1 つ目と 2 つ目は済み: バッファ 1 枚ではこのカメラが 1 フレームおき（約 15 fps）になるため、既定を 2 枚にした。追跡中のループは 31 Hz、フレームの古さは 0.7 ms

- カメラがバッファ 1 枚を受け付けたか（起動ログの `Camera buffer size: 1`）
- 追跡中のループ Hz と、フレームの古さ（`frame_age_ms`）
- ストップウォッチで測った遅延（ms）
- PIR の前に人が立ったまま起動したとき、DETECT に入ったか（Telemetrix が最初の値を報告するか）

#### 6.4 モデル計算による見積もり（実測ではありません）

人が 5 m 先を横に 1.3 m/s で歩く場合の平均誤差です。元のロードマップの数字をそのまま載せています。`px_track_sim.py` を受け取っていないため、この数字は検証できていません。

| ケース | 平均誤差 |
| --- | --- |
| 以前（CPU、12 Hz、制御そのまま） | 約 79 cm |
| 今（TensorRT、30 Hz、制御そのまま） | 約 53 cm |
| ＋ 制御の修正（段階 7、12） | 約 11 cm |
| ＋ 速度の予測（段階 11） | 約 3 cm |

「今」の 53 cm は 30 Hz を前提にしています。修正前のコードを普段どおり起動すると PNG を 2 枚保存していたので（課題 12）、実際のループは 30 Hz より遅かった可能性があります。実測がこの見積もりと大きくずれたら、測った周波数と遅延でモデルの方を直してから次に進みます。

遅延と Kp の目安です。別の簡易モデルでの見積もりで、Kd はどれも 0.3 です。

| 遅延 | Kp 0.2 | Kp 0.3（既定） | Kp 0.4 |
| --- | --- | --- | --- |
| 約 100 ms | 安定 | 安定 | 安定 |
| 約 130 ms | 安定 | 安定 | 揺れ始める |
| 約 165 ms | 安定 | 揺れ始める | 発振 |
| 約 200 ms | 安定 | 発振 | 発振 |

修正のレビューのモデル計算では、絶対角方式（予測なし）は遅延 150 ms でも揺れません（S1 の指令変化 0.4 回 / 秒）。ただし動く人には遅れます（S2 平均誤差 28 cm）。予測と組み合わせる前提です。

#### 6.5 訂正と補足

**課題 13 の訂正。** 当初は「最大約 300 ms 古い角度を書く」と見立てましたが、測ると違いました。33 ms 均等で送ると、元のコードでも遅れは平均 0.4 ms でした。15・15・69 ms の繰り返し（平均は同じ 30 Hz）で送ると、元のコードは平均 12.9 ms、最大 28.4 ms、修正後は平均 1.3 ms、最大 5.0 ms です（PC 上、仮想シリアルでの計測）。30 fps のカメラでは、指令が溜まり続けることはありません。

**課題 5 の記述の訂正。** 元のロードマップは「別のカメラ（BRIO、720p）の値を流用」としていましたが、コードはすでに IR カメラ用のファイル（2026-07-19 撮影、63 枚）を読んでいます。問題は、そのファイルの値が不自然なことです。

**課題 14 の中身。** 取りこぼす経路は 3 つありました。

1. WATCH に戻った直後、PIR が HIGH のままだと新しい立ち上がりが来ない。コードはピン設定の再送で今の値が報告されることを期待していたが、Telemetrix が実際にそう動くかは未確認
2. 報告が来ても、watch_node のリセットより先に届くと捨てられる
3. px2 は、px3 の準備前に来た起動要求を消してしまう

F25 でこの 3 つを直しました。PC 上で「HIGH を 1 回だけ報告し、再送には答えない Arduino」を作って比べると、修正前は最初に WATCH に戻ったあと 75 秒間 1 度も起動せず、修正後は約 1.1 秒後に再起動しました。修正後は、WATCH に戻ってから 1 秒は再起動しません（`REWAKE_DELAY_MS`）。人がいないのに PIR が HIGH のままの間は、約 2 秒おきに DETECT と WATCH を往復します。

**リポジトリのファイル。** `.clang-format` と `.gitignore`（F18）は、推定・新規に作ったものです。以前作ったファイルが手元にあれば、それで置き換えます。

#### 6.6 対象外・保留

- RMVision（参考にした公開コード）は、コードを使いません。ライセンスの表記がなく、古いためです。「重い検出と軽い追跡を組み合わせる」考え方だけを 11 で使います
- VLA（言語で指示するロボット制御）は保留です
- 「検出を数フレームに 1 回にして、その間を追跡で埋める」は必須でなくなりました。TensorRT で毎フレーム検出できるからです
- 校正と取り込みの解像度を CI で調べる案は見送りました。解像度は起動時の変数で変わるので、起動時の警告にしました

#### 6.7 用語

| 用語 | 意味 |
| --- | --- |
| PD 制御 | 誤差に比例する量（P）と、誤差の変化に比例する量（D）を足して、動かす量を決める制御 |
| 増分 PD 制御 | PD 制御で決めた量を、今の位置に足していく形。PX はこの形。位置で見ると、Kp は実質的に積分、Kd は実質的に比例として効く |
| 死帯 | 誤差がこの値より小さければ動かさない範囲。小さな揺れでサーボが震えるのを防ぐ |
| ハンチング | 目標の周りを行ったり来たりして、指令が細かく揺れること |
| 絶対角方式 | フレームを撮ったときのサーボ角に誤差を足して、人の絶対角を出し、そこへ向ける方式。段階 11 の土台 |
| TensorRT | NVIDIA の GPU 向け推論エンジン。FP16 / FP32 は計算の精度（ビット数） |
| カルマンフィルタ | 揺れる測定値から、位置と速度を推定する方法。少し先の位置を予測できる |
| sim-to-real | シミュレーションで学習した制御を、実機で動かすこと |
| モデル計算 | 制御ループを簡単に模した計算（`px_track_sim.py`）。実測ではなく、改良の効果を比べるための見積もり |
| F01〜F27 | 2026-11-19 にコードへ入れた修正の ID。修正記録（`docs/04_fix_log_2026-11-19.md`）に箇所と確認項目がある |
| R、C | 修正 F01〜F17 のレビュー結果（`docs/06_review_of_fixes_F01-F17.md`）の指摘の番号 |

#### 6.8 改訂履歴

| 日付 | 内容 |
| --- | --- |
| 2026-11-19（リポジトリへの収録） | この文書を `docs/05_roadmap_2026-11-19.md` として収録。差分を `docs/04_fix_patch_2026-11-19.patch`、修正のレビュー結果を `docs/06_review_of_fixes_F01-F17.md` として `docs/` に追加 |
| 2026-11-19（構成の変更） | 6 つの節（概要、現状、課題、対応済み、未対応、note）に組み替えた。3 つに分かれていた課題の表を、対応済み（23 個）と未対応（5 個 + 2 件）の 2 つにまとめた。段階、評価方法、見積もりなどは note に移した |
| 2026-11-19（F18〜F27 の実機確認） | 修正 F18〜F27 を実機で動作確認し、問題なし。課題 14 と段階 9a を done に。修正のレビューで見つかった課題 21〜28 を追加。段階 7 の手順を「遅延を測る → KD → KP」の順に変更。段階 11 の土台を絶対角方式に。パッチと修正記録を F01〜F27 の 1 組にまとめた |
| 2026-11-19（F01〜F17 の実機確認） | 修正 F01〜F17 を実機で動作確認し、問題なし。課題と段階の状態を done に更新 |
| 2026-11-19（改訂） | コードレビューの結果で課題 1〜11 を更新。課題 12〜20 を追加。修正 F01〜F17 をコードに入れた。段階 9a を新設。課題 13 の影響を「大」から「小」に訂正 |
| 2026-11-19（初版） | 段階 1〜6 の完了と、段階 7〜13 の改良順をまとめた |

---

# 6. 予測つき PD を入れた直後の記録(2026-11-29〜12-01)

> 旧 `docs/07_predictive_pd_2026-11-29.md` のうち、今は当てはまらない部分。そのときの既定は無効(`PREDICT=false`)、`predict_lead_s` の既定は 0.1 だった。今の説明は `docs/predictive_pd.md`。

## 6.1 そのときのパラメータの目安

- `predict_lead_s` の既定は 0.1。シミュレーション(Optuna)の結果: 遅れ 60〜80 ms で 0.10、120 ms で 0.133、160 ms で 0.22
- Kp / Kd / 死帯は、遅れ 60〜80 ms では 0.3 / 0.3 / 1.0 のままで最良だった。120 ms 以上では Optuna が Kp を下げた(120 ms: Kp 0.22、160 ms: Kp 0.14、Kd 0.19)

## 6.2 まだ確かめていなかったこと

- **Jetson での colcon ビルドと実機の動作。** この環境には ROS 2、ONNX Runtime、TensorRT が無く、`inference.cpp` 全体はコンパイルしていない（ヘッダ単体と一致テストだけコンパイルした）。最初に Jetson で `./build_px.sh` が通ることを確かめる
- シミュレーションの結果（S2・S3 で今の PD より小さいずれ）が、実機でも出るか。シミュレーションは実機で照合していない
- `servo_lag_ms` と `predict_lead_s` の実機での値

## 6.3 2026-12-01 の追記

- 実機は 30 fps（ループ 31 Hz）になり、Kp の既定を 0.15 にした（0.3 では左右に揺れた）。Kd 0.3、死帯 1.0 はそのまま
- 実測の遅れ: STEP の遅れ合計 約 200 ms（シミュレーションは camera.latency_ms 140 で 210 ms）。上の表では 160 ms の行（lead 0.22、Kp 0.14）が近い
- `SERVO_LAG_MS` の既定（`PREDICT=true` のとき）を 87 → 167 にした（カメラの遅れ 60 → 140 に置き換え）
- `PREDICT=true` を実機で試すのは、px-mujoco で遅れ 140 ms の Optuna をやり直し、`PREDICT_LEAD_S` を決めてから

---

# 7. 構築のときの成果物とまだ取っていなかったデータ(2026-11-18)

> 旧 `docs/02_experiment_data.md` の 3-3 節と 7 節。

## 7.1 まだ取っていないデータ
- CPU（ONNX Runtime 1.14）の基準値：`bench/1_baseline_cpu.sh`
- 実機（カメラあり）の 1 フレームごとの時間：`TIMING_CSV` / `live_*.csv`
- 電力・温度：`bench/host_monitor.sh`（tegrastats）

## 7.2 成果物（パッチ）の対応

| ファイル | 内容 | 状態 |
|---|---|---|
| px_jetson.zip | Jetson 用 Dockerfile・起動スクリプト（最初の版） | 以下に統合 |
| px_gpu_patch.zip | ONNX Runtime GPU 対応（10 ファイル） | 以下に統合 |
| px_bench_patch.zip | 上 + 計測の仕組み（21 ファイル） | 以下に統合 |
| **px_trt_patch.zip** | **上 + TensorRT 直接版（24 ファイル）** | **最新。これだけ使えばよい** |
| login_ori.txt | Jetson への接続手順（Tailscale / VNC / ssh config） | 現役 |


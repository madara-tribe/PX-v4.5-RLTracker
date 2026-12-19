# 03. コマンド集 — PX4（Jetson Orin Nano）

用途別にまとめたコマンド。値の意味と座標・単位の決まりは [CONVENTIONS.md](CONVENTIONS.md)。
**どこで実行するか**を各見出しに書いている：

- 🖥 **Mac**：手元の Mac
- 🟩 **Jetson**：Jetson 本体（コンテナの外）
- 🐳 **コンテナ**：`./Docker/docker_enter.sh` で入ったコンテナ内（`/ros2_ws/work` = `SeamlessTrack/`）

```bash
# Jetson 上のリポジトリの場所（以降 $REPO）
REPO=~/PX4
```

---

## 0. よく使う流れ

```bash
# 🖥 Mac → Jetson にログイン（どのネットワークでも可）
ssh <user>@<TAILSCALE_IP>

# 🟩 Jetson：性能を最大に固定（再起動のたびに 1 回。docker_enter.sh が起動後の最初の 1 回だけ自動で実行する。PERF_MODE=0 で飛ばす）
cd $REPO && ./scripts/perf_mode.sh

# 🟩 Jetson：コンテナに入る
./Docker/docker_enter.sh

# 🐳 コンテナ：ビルド → 起動
./build_px.sh && source install/setup.bash
./kill_camera_users.sh
PROVIDER=trt ./launch_px.sh        # TensorRT FP16（engines/ のエンジンを自動で使う）
# 止めるのは Ctrl+C（Ctrl+Z は使わない）
```

---

## 1. スクリプトの一覧（用途別）

| 用途 | スクリプト | 実行場所 |
|---|---|---|
| Jetson の初期設定（時刻・権限・udev） | `scripts/jetson_setup.sh` | 🟩 |
| デバイス・イメージ・モデルの確認 | `scripts/check_devices.sh` | 🟩 |
| 性能を最大に固定（+ メモリを空ける） | `scripts/perf_mode.sh [--free-mem]` | 🟩 |
| Docker イメージの保存・復元 | `scripts/image_backup.sh save\|load` | 🟩 |
| ONNX Runtime をイメージから取り出す | `scripts/export_ort_from_image.sh` | 🟩 |
| キャリブレーション用ライブラリ | `scripts/install_calib_deps.sh` | 🟩 |
| カメラの udev | `Docker/pir_setup_udev/setup_udev.sh` | 🟩（sudo） |
| Docker イメージを作る | `cd Docker && make` | 🟩 |
| コンテナに入る | `Docker/docker_enter.sh` | 🟩 |
| ビルド | `SeamlessTrack/build_px.sh` | 🐳 |
| 起動 | `SeamlessTrack/launch_px.sh` | 🐳 |
| カメラを掴んでいるプロセスを止める | `SeamlessTrack/kill_camera_users.sh` | 🐳 / 🟩 |
| TensorRT エンジンを作る | `SeamlessTrack/make_engines.sh` | 🐳 |
| 計測 | `SeamlessTrack/bench/*.sh` | 🐳（`host_monitor.sh` は 🟩） |
| CI と同じチェック | `ci_checks/run_local.sh [--fix]` | 🖥 |

---

## 2. Jetson 本体の初期設定（1 回だけ）🟩

```bash
cat /etc/nv_tegra_release        # R36 = JetPack 6 系
cd $REPO
./scripts/jetson_setup.sh        # 終わったら一度ログアウトして入り直す
./scripts/check_devices.sh
sudo pip3 install jetson-stats   # 任意: jtop で GPU・温度を見る
```

ファームウェアの確認（SD カード作成前）: 電源を入れて NVIDIA ロゴで Esc 連打 → UEFI の版が 36.0 より新しければ JetPack 6.2.1 の SD をそのまま使う。

---

## 3. SSH・Tailscale・VNC

### 3-1. SSH 🟩 / 🖥
```bash
# 🟩
sudo systemctl status ssh
ip -4 a show wlP1p1s0 | grep inet
# 🖥 鍵でログイン
ls ~/.ssh/id_ed25519.pub || ssh-keygen -t ed25519
ssh-copy-id <user>@<TAILSCALE_IP>
```

### 3-2. Tailscale（IP を固定する代わり）🟩
```bash
curl -fsSL https://tailscale.com/install.sh | sh
sudo tailscale up                 # Mac と同じアカウントでログイン
sudo tailscale set --hostname=ori # 任意
tailscale ip -4                   # → <TAILSCALE_IP>
```
管理画面 https://login.tailscale.com/admin/machines で **Disable key expiry**。

### 3-3. VNC（起動と同時に x11vnc）🟩
```bash
sudo apt install -y x11vnc && x11vnc -storepasswd
# 自動ログイン: /etc/gdm3/custom.conf の [daemon] に
#   AutomaticLoginEnable=true
#   AutomaticLogin=<user>
sudo tee /etc/systemd/system/x11vnc.service >/dev/null <<'EOF'
[Unit]
Description=x11vnc for desktop :0 (localhost only, use SSH tunnel)
After=display-manager.service network-online.target
Wants=network-online.target

[Service]
User=<user>
ExecStartPre=/bin/sh -c 'for i in $(seq 1 60); do [ -e /run/user/1000/gdm/Xauthority ] && exit 0; sleep 2; done; exit 1'
ExecStart=/usr/bin/x11vnc -display :0 -auth /run/user/1000/gdm/Xauthority -rfbauth /home/<user>/.vnc/passwd -localhost -forever -shared -noxdamage -o /home/<user>/x11vnc.log
Restart=always
RestartSec=5

[Install]
WantedBy=graphical.target
EOF
sudo systemctl daemon-reload && sudo systemctl enable --now x11vnc
ss -ltnp | grep 5900              # 127.0.0.1:5900
export DISPLAY=:0 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus
gsettings set org.gnome.desktop.screensaver lock-enabled false
gsettings set org.gnome.desktop.session idle-delay 0
```

### 3-4. Mac 側 🖥
```bash
cat >> ~/.ssh/config <<'EOF'

Host ori
    HostName <TAILSCALE_IP>
    User <user>
    LocalForward 15901 127.0.0.1:5900
    ServerAliveInterval 30
EOF
ssh ori                           # ログイン
ssh -N ori                        # 端末A: VNC 用トンネル
open vnc://127.0.0.1:15901        # 端末B: 画面
pkill -f "ssh -N ori"             # 終了
```

### 3-5. つながらないとき 🖥
```bash
tailscale status | grep -E "<jetson-hostname>|ori"   # offline なら Jetson の電源・ネットを確認
ssh <user>@192.168.55.1                           # USB-C 直結（ネットワーク不要）
# ssh が固まったら: Enter → ~ → .
```

---

## 4. 重いファイルの転送 🖥

git に入れていないファイルは、手元から cp / scp する。

| ファイル | 置き場所（リポジトリからの相対パス） |
|---|---|
| `yolo11.onnx`（必須、約 10 MB） | `SeamlessTrack/src/px2/weights/yolo11.onnx` |
| `yolo11_fp16.engine`（約 8 MB） | `SeamlessTrack/engines/yolo11_fp16.engine` |
| `yolo11_fp32.engine`（約 12 MB） | `SeamlessTrack/engines/yolo11_fp32.engine` |
| `onnxruntime-1.14.1-aarch64.tgz` | `Docker/third_party/onnxruntime-1.14.1-aarch64.tgz` |

```bash
scp yolo11.onnx ori:~/PX4/SeamlessTrack/src/px2/weights/yolo11.onnx
scp yolo11_fp16.engine yolo11_fp32.engine ori:~/PX4/SeamlessTrack/engines/

# リポジトリを同期（生成物と重いファイルは送らない）
rsync -av --exclude build --exclude install --exclude log --exclude trt_cache \
  --exclude '*.engine' --exclude '*.onnx' --exclude results \
  PX4/ ori:~/PX4/

# 結果を持ってくる
scp -r ori:~/PX4/SeamlessTrack/bench/results ./px_results
```

🟩 同じ Jetson の中で古いフォルダからコピーする場合:
```bash
OLD=~/PX-v4.3-SensorField/SeamlessTrack
cp $OLD/src/px2/weights/yolo11.onnx $REPO/SeamlessTrack/src/px2/weights/
cp $OLD/engines/yolo11_fp16.engine $OLD/engines/yolo11_fp32.engine $REPO/SeamlessTrack/engines/
```

---

## 5. Docker 🟩

```bash
cd $REPO
./scripts/image_backup.sh save            # まずイメージを保存（作り直せないことがあるため）
./scripts/export_ort_from_image.sh        # ONNX Runtime を Docker/third_party/ に取り出す
cd Docker && make                         # px-jetson:latest（sudo なし）
cd $REPO && ./Docker/docker_enter.sh      # コンテナに入る
```
- 既存の `px-jetson:latest` はそのまま使える（作り直しは Dockerfile を変えたときだけ）。
- コードの場所は自動で判定（`Docker/` の隣の `SeamlessTrack/`）。
- 復元: `./scripts/image_backup.sh load`

---

## 6. カメラ・Arduino 🟩

```bash
./scripts/check_devices.sh
sudo ./Docker/pir_setup_udev/setup_udev.sh   # /dev/video/pir_camera が無いとき
v4l2-ctl --list-devices
```

---

## 7. ビルド 🐳

```bash
./build_px.sh                          # 常にこれを使う（--symlink-install 付き）
source install/setup.bash
grep -h "px2: TensorRT" log/latest_build/px2/stdout*.log   # TensorRT enabled
ls install/px2/lib/px2/                # px2, bench_yolo
rm -rf build install log && ./build_px.sh   # symlink エラーなどでおかしくなったら
```

---

## 8. PX を動かす 🐳

```bash
./kill_camera_users.sh
PROVIDER=cpu ./launch_px.sh                    # CPU
PROVIDER=trt ./launch_px.sh                    # TensorRT FP16
PROVIDER=trt TRT_FP16=false ./launch_px.sh     # TensorRT FP32
```

| 変数 | 意味 | 既定 |
|---|---|---|
| `PROVIDER` | `trt` / `cpu` | `trt` |
| `TRT_FP16` | `true`=FP16 / `false`=FP32 | `true` |
| `TRT_ENGINE` | 使う .engine（空なら `engines/yolo11_fp16.engine` か `fp32` を自動で使う） | 空 |
| `SAVE_FRAMES` | 検出したフレームを `frames/`（`SAVE_DIR`）に PNG で保存する（1 フレーム 1 枚。ループが遅くなる） | `false` |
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
| `SERVO_LAG_MS` | サーボが指令に追いつくまでの遅れ（ms）。CSV の `servo_at_capture_*` に使う。`PREDICT=true` のときは制御にも効く | `167.0`（`PREDICT=false` なら `0.0`） |
| `YAW_TARGET` | 横の目標。`principal` = 校正の主点（光軸）、`image` = 画像の中心（旧の動き）。主点は中心より約 57 px 右（約 2.8°） | `principal` |
| `PREDICT` | `true` = 予測つき PD（人の絶対角から速度を推定し、先読みした分を誤差に足す）。`false` = PD だけ | `true` |
| `PREDICT_LEAD_S` | 先読みの時間（秒）。シミュレーションの調整値は 0.18 だったが、実機（2026-12-11）で止まった人の前の横の揺れが消える 0.12 にした | `0.12` |
| `PREDICT_PITCH` | `true` = 縦の軸にも先読みを足す。実機で縦に足すと、止まった人の前で縦の指令が揺れた | `false` |
| `REWAKE_DELAY_MS` | WATCH に戻ってから、PIR が HIGH のままでも再起動しない時間（ms） | `1000` |
| `POLICY` | RL の方策の ONNX（PX4.5）。空なら使わない。指定して `PREDICT` を指定しなければ `PREDICT=false` になる。px2 は起動のときに ONNX のメタデータと `KP`・`KD`・`DEAD_ZONE` などを比べ、違えば止まる（[px45_setup.md](px45_setup.md)） | 空 |
| `POLICY_SCALE` | 方策の補正の倍率（0〜1）。実機では 0.3 → 0.5 → 1.0 と上げる。1.0 が学習どおり | `0.3` |

### 予測つき PD と PD

既定は予測つき PD。PD だけで動かすときは `PREDICT=false` を付ける（`KD`、`DEAD_ZONE`、`SERVO_LAG_MS` の既定も PD の値に変わる）。中身は [predictive_pd.md](predictive_pd.md)。

```bash
# 🐳
PROVIDER=trt ./launch_px.sh                        # 予測つき PD（既定）
PREDICT=false PROVIDER=trt ./launch_px.sh          # PD
```

- 起動ログに `px2: predictive PD ENABLED (lead=..., servo_lag=... ms)` が出る。`servo_lag_ms` が 0 のまま有効にすると警告が出る
- CSV の末尾の `pred_off_x_deg` / `pred_off_y_deg` は、誤差に足した先読みの補正。`yaw_err_deg` / `pitch_err_deg` は足す前の値
- シミュレーター（px-mujoco）の Python の実装と同じ値を出すことの確認: `colcon test --packages-select px2`、または下の手順

```bash
# 🖥 / 🐳 ROS なしで確認できる（場所: SeamlessTrack/src/px2）
g++ -std=c++17 -O2 -Iinclude tests/predictive_pd_parity.cpp -o /tmp/ppp
/tmp/ppp tests/data/predictive_pd_golden_*.csv                            # OK が 3 行出る
# Python の実装を変えたら、正解データを作り直す
python tests/gen_predictive_pd_golden.py /path/to/px-mujoco-main
```

### PIR を使わずに確認（別の端末から）
```bash
# 🟩
docker exec -it $(docker ps -q --filter ancestor=px-jetson:latest | head -1) bash
# 🐳（入った先）
source /opt/ros/humble/setup.bash && source /ros2_ws/work/install/setup.bash
ros2 topic echo /pir/state                         # 200 ms ごとに今の値が出る。手を振って true に変われば PIR は正常
ros2 topic pub --once --qos-durability transient_local --qos-reliability reliable \
  /px_wakeup std_msgs/msg/Bool "{data: true}"      # DETECT に強制的に入れる
```

### 止める・後片付け
```bash
# Ctrl+Z で止めてしまったら
jobs -l
kill -9 %1 %2 2>/dev/null; pkill -9 -f "px2|watch_node|ros2 launch"
```

---

## 9. TensorRT エンジンを作る

```bash
# 🟩 先に性能最大 + メモリを空ける（VNC・ブラウザも閉じる）
./scripts/perf_mode.sh --free-mem
# 🐳 FP32 と FP16 を作り、速度も測る（約 10 分）
./make_engines.sh
cat engines/summary.txt
```
エンジンは Jetson・TensorRT の版ごとに固有。JetPack を更新したら作り直す。

---

## 10. 計測

### 10-1. オフライン（カメラなし）🐳
```bash
B=install/px2/lib/px2/bench_yolo; M=src/px2/weights/yolo11.onnx
$B --model $M --provider cpu --iters 200
$B --model $M --provider trt --fp16 1 --engine /ros2_ws/work/engines/yolo11_fp16.engine --iters 200
$B --model $M --provider trt --fp16 0 --engine /ros2_ws/work/engines/yolo11_fp32.engine --iters 200
```

### 10-2. まとめて計測・比較
```bash
./SeamlessTrack/bench/host_monitor.sh cpu_base                 # 🟩 端末A（Ctrl+C で終了）
TAG=cpu_base ./bench/1_baseline_cpu.sh                          # 🐳 CPU の基準値
TAG=trt_day1 BASELINE=cpu_base ./bench/2_3_trt_compare.sh       # 🐳 TensorRT と比較
python3 bench/summarize.py bench/results/trt_day1 --baseline bench/results/cpu_base
```

### 10-3. 実機の追従を記録する（S1〜S3、STEP）🐳

結果は [02_experiment_data.md](02_experiment_data.md) の 3-3 節、生の CSV は [data/real/](data/real/README.md)、場面の決まりは [IDS.md](IDS.md) の「計測の場面」。

準備:
- 線: カメラから 2.0 m 先の、カメラと直角の線。床にテープで、正面の点と ±1.5 m の点に印
- 台の向き: 人が線の正面に立ったとき、止まった横の指令角が 90° 前後になるように台を回す
- Ctrl+C は、ログに `pipeline start` が出てから押す。px2 は起動のたびに CSV を空にするので、同じファイル名で起動し直さない
- ファイル名は `<設定>_<場面>_<回>.csv`（例: `live_s2_a.csv` = PD の S2 の 1 回目）
- PX4.5 の段階 5（RL）は `bench/px45_record.sh`・`bench/px45_session.sh` で撮り、`bench/px45_compare.py` で集計する（[px45_stage5_todo.md](px45_stage5_todo.md)）

```bash
# 🐳
cd /ros2_ws/work && source install/setup.bash
./kill_camera_users.sh
D=bench/results/$(date +%F); mkdir -p $D
# S1: 横（+1.2 m）から歩いて来て正面で止まり、20 秒立つ
PREDICT=false TIMING_CSV=$D/live_s1_a.csv PROVIDER=trt ./launch_px.sh
# S2: 線の上を普通の速さで ±1.5 m 往復（4 往復）。S3: ゆっくり（3 往復）
PREDICT=false TIMING_CSV=$D/live_s2_a.csv PROVIDER=trt ./launch_px.sh
PREDICT=false TIMING_CSV=$D/live_s3_a.csv PROVIDER=trt ./launch_px.sh
# 予測つき PD（既定）は PREDICT を付けない
TIMING_CSV=$D/fin_s2_a.csv PROVIDER=trt ./launch_px.sh
# STEP: 正面 2.0 m、横 1.0 m に動かずに立ち、PIR を手で反応させる。カメラが止まったら Ctrl+C
PREDICT=false TIMING_CSV=$D/live_step_a.csv PROVIDER=trt ./launch_px.sh
wc -l $D/*.csv                                      # 1 行（見出しだけ）のファイルがないこと
python3 bench/summarize.py $D --distance-m 2        # 集計（summary.md の「追従」の表）
```

```bash
# 🖥 記録を Mac に持ってきて、リポジトリに残す
scp -r <user>@<jetson>:$REPO/SeamlessTrack/bench/results/<日付> docs/data/real/<日付>
# docs/data/real/README.md に、ファイル名と設定の対応を書き足す
```

CSV の主な列: `detected`（検出したか）、`yaw_err_deg` / `pitch_err_deg`（誤差。符号は CONVENTIONS.md）、`cmd_x_deg` / `cmd_y_deg`（送った指令角）、`session_id`（DETECT に入るたびに 1 増える）、`to_watch`（WATCH に戻ったフレームで 1）、`frame_age_ms`（撮ってから処理を始めるまで）、`servo_at_capture_*`（撮影時の指令角）、`target_abs_*`（人の絶対角）、`pred_off_*`（先読みの補正）。

### 10-4. 状態の監視 🟩
```bash
free -h; jtop; sudo tegrastats --interval 500; sudo nvpmodel -q
```

---

## 11. キャリブレーション（コンテナの外）🟩

```bash
./scripts/install_calib_deps.sh
# PX を止めてから、モニタか VNC の画面で
python3 calibration/pir_telemetrix_validate.py     # PIR（SSH でも可）
python3 calibration/servo_check_gui.py             # サーボ 2 軸の動作確認 GUI（tkinter。画面が必要）
./calibration/run_camera_calib.sh                  # カメラの内部パラメータを作り直すとき（画面が必要。--model stable）
```

校正ファイルは `SeamlessTrack/src/px2/weights/calib_result_ir.yaml` の 1 つだけ。`run_camera_calib.sh` は `calibration/calib_result.yaml` を作るので、値を確かめてから `weights/` に置き換えて `./build_px.sh` する。詳しくは [CONVENTIONS.md](CONVENTIONS.md) の 4 節。

---

## 12. CI 🖥

```bash
./ci_checks/run_local.sh             # チェックだけ（clang-format は uv が CI と同じ 14.0.6 を入れて使う）
./ci_checks/run_local.sh --fix       # 整形を自動で直してからチェック
```

px2 の制御のテスト（ROS 不要。Mac でも Jetson でも動く。`colcon test --packages-select px2` でも同じものが走る）:

```bash
# 🖥 / 🐳 場所: SeamlessTrack/src/px2
g++ -std=c++17 -O2 -Iinclude tests/tracking_replay.cpp -o /tmp/tracking_replay
R=../../../docs/data/real
/tmp/tracking_replay --mode pd $R/2026-12-01/live_*.csv $R/2026-12-11/live_*.csv     # PD。全部 OK
/tmp/tracking_replay --mode pred --lead 0.12 --yaw-only $R/2026-12-11/fin_*.csv       # 予測つき PD（既定）
/tmp/tracking_replay --mode pred --lead 0.12 --yaw-only <新しく撮った CSV>            # 新しい記録を確かめる
g++ -std=c++17 -O2 -Iinclude tests/timing_csv_format.cpp -o /tmp/tcf && /tmp/tcf    # CSV の形
```

RL の方策のテスト（PX4.5。手順は [px45_test_todo.md](px45_test_todo.md)）:

```bash
# 🖥 / 🐳 場所: SeamlessTrack/src/px2。ONNX Runtime なしで動くもの
g++ -std=c++17 -O2 -Iinclude tests/policy_contract_check.cpp -o /tmp/pcc && /tmp/pcc tests/data/policy_v2_s1.meta.tsv
g++ -std=c++17 -O2 -Iinclude tests/policy_replay.cpp -o /tmp/prn && \
  /tmp/prn --meta tests/data/policy_v2_s1.meta.tsv tests/data/policy_golden_*.csv
# 方策の推論も C++ で（ONNX Runtime が要る。コンテナの中なら colcon test --packages-select px2 で走る）
```

- 実機の記録（`TIMING_CSV`）を、px2 の制御（`control/tracking_controller.hpp`）に流し直し、記録された指令角・`published`・`to_watch`・`pred_off` と同じになるかを見る。px2 の制御を書き換えたときに、動きが変わっていないことの確認に使う
- PD は差 1e-3° 以内（CSV の数が 6 桁なので 5e-4° ほど残る）。予測つき PD は、予測が使う時刻が CSV に無く近似するので、差が少し大きい

---

## 13. トラブル対応の早見表

| 症状 | 対処 |
|---|---|
| IP が分からない / 変わった | 🖥 `ssh <user>@<TAILSCALE_IP>` |
| `permission denied ... docker.sock` | 🟩 `./scripts/jetson_setup.sh` → ログインし直す |
| `/dev/video/pir_camera not found` | 🟩 `sudo ./Docker/pir_setup_udev/setup_udev.sh` |
| colcon の symlink エラー | 🐳 `rm -rf build install log && ./build_px.sh` |
| カメラが使用中 | 🐳 `./kill_camera_users.sh` |
| 起動しても何も起きない | PIR が反応していない → 8 章の「PIR を使わずに確認」、配線は docs/WIRING.md |
| 起動してもサーボが中央に動かない | px2 の初期化（カメラ、モデル、エンジン）で失敗すると px3 が作られない → px2 の起動ログで `Failed to open camera`、`model not found`、`[trt]` のエラーを探す。px3 の起動（4 秒待ち）はエンジンを読み終わったあとに始まる |
| ループが約 15 Hz しか出ない（`loop_ms` が約 66 ms） | カメラがバッファ 1 枚で 1 フレームおきになっている → `CAP_BUFFER=2 ./launch_px.sh` と比べる |
| `model not found` / `Calibration not loaded` | `./build_px.sh` をやり直す（`install/px2/share/px2/weights/` に置かれる）。または `MODEL_PATH=...` `CALIB_PATH=...` で場所を指定 |
| `Skipping tactic ... insufficient memory` | 🟩 `./scripts/perf_mode.sh --free-mem` → 🐳 `./make_engines.sh` |
| TensorRT が使えず CPU に落ちる | 🟩 `docker info \| grep -i runtime`（nvidia）、🐳 ビルドログの `px2: TensorRT enabled` |
| `make` で ONNX Runtime のダウンロードが 404 | 🟩 `./scripts/export_ort_from_image.sh` を先に実行 |

# PX v4.5 — RL Tracker

[![colcon-build](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/colcon-build.yaml/badge.svg)](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/colcon-build.yaml)
[![cpp-ci](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/cpp-ci.yaml/badge.svg)](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/cpp-ci.yaml)
[![python-lint](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/python-lint.yaml/badge.svg)](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/python-lint.yaml)
[![parameter-contract](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/px-parameter-contract.yml/badge.svg)](https://github.com/madara-tribe/PX-v4.5-RLTracker/actions/workflows/px-parameter-contract.yml)

**An autonomous pan-tilt camera that finds a person at night and keeps the camera on them.**
Everything runs on a Jetson Orin Nano (ROS 2, C++): infrared detection with YOLO11 on TensorRT, a predictive controller that
makes up for a ~200 ms delay, and — new in v4.5 — a reinforcement-learning controller trained in MuJoCo.

> **Status: complete (tag `v4.5`).** This is the latest version of PX; v4.0–v4.4 are earlier versions ([history](#version-history)).
> 日本語版: [README_jp.md](README_jp.md)

![Simulation replay: RL (solid) and PD (dashed, translucent) tracking a walking person](docs/media/px_sim_S2M_rl_vs_pd.gif)

*Simulation replay (MuJoCo): a person walks back and forth 2 m away. Solid: the RL controller; dashed: plain PD.
Left: tracking errors, commanded and servo angles, the policy's correction. Bottom left: the camera image with the detection box.
[Full video (MP4)](https://github.com/madara-tribe/PX-v4.5-RLTracker/releases/download/v4.5/px_sim_S2M_rl_vs_pd.mp4)*

## At a glance

| Real time on the edge | Better tracking on the real robot | RL on the robot |
|:---:|:---:|:---:|
| **10.3 ms** per frame (YOLO11n, TensorRT FP16)<br>full loop at the camera's 30 fps | **−49%** tracking error<br>(predictive control vs PD, normal walk) | **0.18 ms** per step<br>(LSTM policy, Jetson CPU) |

## What I built

- **Edge perception.** A PIR sensor wakes the system; YOLO11n finds the person in a 1080p infrared image (TensorRT FP16,
  10.3 ms per frame end-to-end against ~88 ms on the CPU). A capture thread always hands over the newest frame, so the camera, not inference, limits the loop.
- **Predictive control (v4.4).** A per-axis Kalman filter estimates the person's angular velocity and leads the error, making up for
  the ~200 ms between the camera and the servos. It halved the tracking error on the real robot and is the default.
- **Reinforcement learning (v4.5).** A small LSTM policy adds a correction of up to ±1.5° per frame on top of PD control
  ("residual RL"). It was trained with PPO in a MuJoCo simulator tuned to logs from the real robot, distilled into one network,
  exported to ONNX, and runs inside the C++ node. The ONNX file records the control settings it was trained with; the node
  refuses to start if they do not match.
- **Engineering.** The control code is separated from ROS and tested on its own. Regression tests replay real-robot logs and check
  that the C++ code reproduces the recorded servo commands and the policy's outputs from training. CI runs formatting, a
  parameter-consistency check and the full ROS 2 build with tests.

## Results on the real robot

27 runs on the same day (2026-12-19), person 2.0 m away; error is the mean horizontal angle between the camera axis and the person
(1° ≈ 3.5 cm at 2 m).

| Controller | Standing: command changes | Normal walk: error | Slow walk: error | Lost target |
|---|---|---|---|---|
| PD | 2.8 /s | 4.35° (~15 cm) | 3.44° (~12 cm) | 0 |
| **Predictive PD (default)** | 3.7 /s | **2.20° (~8 cm)** | **2.20° (~8 cm)** | 0 |
| RL (v4.5) | 3.7 /s | 3.77° (~13 cm) | 3.35° (~12 cm) | 0 |

- **The RL controller works on the real robot:** it kept the camera on the person in every run, and it was rolled out safely by
  raising its correction from 0 to 30%, 50% and 100%, checking at each step.
- **It beats PD on a normal walk (−13%) but not the predictive controller**, which stays the default.
- **Why:** on the robot the policy saw inputs it never saw in training. A lower camera mount shifted the tilt angle (fixed by
  matching the mount height), and the person's box was about twice as wide as in the simulator. The next step would be to train
  with more variation in these inputs.

Details: [docs/px45_stage5_todo.md](docs/px45_stage5_todo.md) (hardware runs and conclusion),
[docs/predictive_pd.md](docs/predictive_pd.md) (predictive control), [docs/data/real/](docs/data/real/README.md) (raw logs). The documents in `docs/` are in Japanese.

## How it works

```
PIR (SB612B) ─▶ Arduino ──Telemetrix──▶ px3 ──PIR state──▶ px2: WATCH ─(PIR HIGH)─▶ DETECT_TRACK
IR camera 1920×1080 @ 30 fps ─▶ capture thread (newest frame only) ─▶ px2
px2: YOLO11n (TensorRT FP16) ─▶ error → angle ─▶ predictive PD  (or PD + RL policy correction) ─▶ px3
px3 ──Telemetrix──▶ Arduino ─▶ pan / tilt servos
                    Jetson Orin Nano · ROS 2 Humble in Docker
```

How the RL policy gets onto the robot:

```
MuJoCo simulator ──▶ PPO teachers ──▶ distilled LSTM ──▶ ONNX + control settings ──▶ px2 (C++, ONNX Runtime, CPU)
tuned to real-robot      (correction      (14 inputs → 64 →     (gains, dead zone, axis          checks the settings at start-up,
logs: delay, detection    on top of PD)     LSTM 64 → 2 outputs)  ranges, camera size)             adds the correction to each PD step
noise, walking speed)
                          Tests: C++ and the training code give the same inputs, outputs and servo commands
```

More: [docs/system_overview.md](docs/system_overview.md) (the whole system in one place), [docs/WIRING.md](docs/WIRING.md) (wiring).

## How it is tested

| Check | What it proves |
|---|---|
| Replay of real-robot logs (`docs/data/real/`) | The controller in C++ gives the same servo commands as on the robot (PD, predictive PD and RL runs) |
| Policy tests (`SeamlessTrack/src/px2/tests/`) | The C++ inputs, ONNX inference, correction and commands match the training code; a policy with the wrong settings or a broken file is refused |
| Predictive PD test | The C++ filter matches the reference implementation (difference below 1e-13) |
| CI (GitHub Actions) | clang-format, ruff and unit tests, launch/C++ parameter consistency, full ROS 2 build and `colcon test` (18 tests) |

Run the same checks locally: `./ci_checks/run_local.sh` (`--fix` applies formatting; needs only uv).

## Quick start

On a Jetson Orin Nano with the hardware wired ([docs/WIRING.md](docs/WIRING.md)); full steps in [Setup](#setup-first-time-only).

```bash
./Docker/docker_enter.sh                  # enter the container (ROS 2 Humble, TensorRT)
./build_px.sh && source install/setup.bash
./launch_px.sh                            # predictive PD (default), TensorRT FP16 (engines: Setup step 5)

# v4.5: run with the RL policy
mkdir -p policies && cp src/px2/tests/data/policy_v2_s1.onnx policies/
POLICY=$PWD/policies/policy_v2_s1.onnx POLICY_SCALE=1.0 ./launch_px.sh
```

## Version history

| Version | What changed | Hardware |
|---|---|---|
| [v4.0 DeepTrack](https://github.com/madara-tribe/PX-v4.0-DeepTrack) | First end-to-end pipeline: YOLOv7-tiny + MiDaS depth → 1-axis servo | PC, USB camera, Arduino |
| [v4.1 SmoothTrack](https://github.com/madara-tribe/PX-v4.1-SmoothTrack) | Pixel-to-angle control (no depth model), SORT tracker, ACK handshake | PC, Logitech Brio, Arduino |
| [v4.2 SeamlessTrack](https://github.com/madara-tribe/PX-v4.2-SeamlessTrack) | 2-axis pan-tilt, servo node rewritten in C++, WATCH ↔ DETECT_TRACK state machine | PC, Logitech Brio, Arduino |
| [v4.3 SensorField](https://github.com/madara-tribe/PX-v4.3-SensorField) | PIR wake-up, day/night patterns, CI and simulation tests | PC, Brio or IR camera, Arduino, PIR |
| v4.4 Jetson Tracker | Runs on the Jetson Orin Nano; TensorRT FP16 (~10 ms per frame); predictive PD | Jetson Orin Nano, IR camera, Arduino, PIR |
| **v4.5 RL Tracker (this repo)** | Residual RL policy (LSTM, trained in MuJoCo) on top of PD; runs on the Jetson CPU in 0.18 ms | same as v4.4 |

## Documentation

| File | Contents |
|---|---|
| [docs/system_overview.md](docs/system_overview.md) | The whole system: who does what (PIR, Arduino, px3, watch_node, px2), start-up, WATCH ⇄ DETECT, the per-frame loop, the delays, troubleshooting (English) |
| [docs/WIRING.md](docs/WIRING.md) | Wiring diagram and pin tables |
| [docs/02_experiment_data.md](docs/02_experiment_data.md) | Environment, measurements (inference speed, tracking on the robot), error list |
| [docs/03_commands.md](docs/03_commands.md) | Command reference by task, including how to record tracking runs |
| [docs/predictive_pd.md](docs/predictive_pd.md) / [predictive_pd_explained.pdf](docs/predictive_pd_explained.pdf) | Predictive PD: how it works, parameters, the comparison that set the defaults, tests |
| [docs/px45_setup.md](docs/px45_setup.md) | v4.5: what changed from v4.4, build and test commands |
| [docs/px45_test_todo.md](docs/px45_test_todo.md) / [docs/px45_stage5_todo.md](docs/px45_stage5_todo.md) | v4.5: tests of the policy in px2; hardware runs with the policy (results and conclusion) |
| [docs/data/real/](docs/data/real/README.md) | Raw tracking logs from the robot (CSV, 2026-12-01 to 2026-12-19) |
| [docs/CONVENTIONS.md](docs/CONVENTIONS.md) / [docs/IDS.md](docs/IDS.md) | Conventions (controller names, signs, units, calibration) / index of IDs and their status |
| [docs/ARCHIVE.md](docs/ARCHIVE.md) | Past records (build log, fix log, review, roadmap), kept as written at the time |

---

## Reference

### Inference benchmark (v4.4)

Jetson Orin Nano 8 GB (JetPack 6.2.1, TensorRT 10.3), YOLO11n 640×640, offline benchmark.

| Backend | Time per frame | Throughput |
|---|---|---|
| CPU (ONNX Runtime 1.14) | ~88 ms | ~11 FPS |
| TensorRT FP32 | 8.6 ms GPU compute | — |
| **TensorRT FP16** | **5.4 ms GPU compute, 10.3 ms end-to-end** (pre 3.7 + infer 6.6 + post 0.02) | **~97 FPS** |

The camera runs at 30 fps (33 ms per frame), so the camera, not inference, limits the loop rate.

### What changed from v4.3 to v4.4

| | v4.3 SensorField (Pattern-C) | v4.4 Jetson Tracker |
|---|---|---|
| Computer | Ubuntu PC, CPU inference | **Jetson Orin Nano 8 GB** (edge device) |
| Inference | ONNX Runtime CPU | **TensorRT FP16 / FP32**, or ONNX Runtime CPU, chosen at launch (`PROVIDER`) |
| Camera | Frames read in the control loop | Separate capture thread; only the newest frame is used. Frame rate held at 30 fps in the dark |
| Prediction | — | Predictive PD (`PREDICT`, on by default): per-axis constant-velocity Kalman filter, lead `PREDICT_LEAD_S` |
| PIR wake-up | Rising edge (could be missed) | Current level: wakes while PIR is HIGH, with a re-wake delay |
| Return to WATCH | After N frames without detection | After `LOST_TIMEOUT` seconds |
| ROS 2 / container | Foxy, Docker on x86 | Humble, Docker on L4T (JetPack r36.4) |
| Fixes | — | 23 of 28 issues from a code review fixed and checked on the robot (F01–F27) |

Still open (see [docs/IDS.md](docs/IDS.md)): ID tracking so it does not switch to another person; 720p by default, a person-only model
and a serial-receive fix; sturdier wiring.

### Repository layout

```
Docker/            Docker image (Dockerfile, docker_enter.sh, Makefile, pir_setup_udev/)
SeamlessTrack/     ROS 2 workspace (mounted at /ros2_ws/work in the container)
  src/             px2 (inference + control + RL policy), px3 (servo + PIR), px3_launch, custom_msgs
  build_px.sh      Build
  launch_px.sh     Launch
  make_engines.sh  Build TensorRT engines
  bench/           Benchmarks and tracking-run tools (px45_record.sh, px45_compare.py)
  engines/         TensorRT engines (not tracked by git)
scripts/           Host-side helpers for the Jetson (setup, performance mode, image backup, ...)
calibration/       PIR / servo checks and camera calibration tools (run on the Jetson host)
ci_checks/         CI checks (run_local.sh runs them locally)
docs/              Documents (Japanese), raw logs (data/real/), media
```

### Requirements

| Item | Value |
|---|---|
| Board | Jetson Orin Nano Developer Kit (8 GB) |
| JetPack | 6.2.x (L4T R36, Ubuntu 22.04) |
| Docker image | `px-jetson:latest` — l4t-jetpack r36.4.0 + ROS 2 Humble + OpenCV 4.5.4 + ONNX Runtime 1.14.1 (CPU) + TensorRT 10.3 |
| Camera | ELP IR USB camera (32e4:9230), 1920x1080 @ 30 fps |
| Microcontroller | Arduino running Telemetrix, USB serial `/dev/ttyACM0` |
| Sensors / actuators | PIR sensor (SB612B), 2 servos (pan / tilt) |

### Setup (first time only)

#### 1. Prepare the Jetson
```bash
git clone https://github.com/madara-tribe/PX-v4.5-RLTracker.git ~/PX4 && cd ~/PX4
./scripts/jetson_setup.sh        # timezone, Docker / serial / camera permissions, camera udev rule
# log out and log back in
./scripts/check_devices.sh       # check camera, Arduino and permissions
```

#### 2. Copy the large files
They are not in git. Copy them from your local machine (see [Large files](#large-files)).
At minimum you need **`SeamlessTrack/src/px2/weights/yolo11.onnx`**.

#### 3. Build the Docker image
```bash
cd Docker && make                # builds px-jetson:latest
```
ONNX Runtime 1.14.1 (CPU, aarch64): if `Docker/third_party/onnxruntime-1.14.1-aarch64.tgz` exists, it is used
(extract it from an existing image with `./scripts/export_ort_from_image.sh`). Otherwise it is downloaded from
Microsoft's NuGet package `Microsoft.ML.OnnxRuntime`. (github.com/microsoft/onnxruntime has returned 404 since 2026-11-17.)

#### 4. Build the workspace (inside the container)
```bash
./Docker/docker_enter.sh         # enter the container (/ros2_ws/work = SeamlessTrack/)
./build_px.sh
source install/setup.bash
```

#### 5. Build TensorRT engines (GPU only, once)
```bash
# On the Jetson host (another terminal): max performance + free memory
./scripts/perf_mode.sh --free-mem
# In the container: build FP32 and FP16 engines (~10 min)
./make_engines.sh                # -> engines/yolo11_fp16.engine, yolo11_fp32.engine
```

### Usage and launch variables

```bash
# On the Jetson host: docker_enter.sh runs this automatically once per boot (PERF_MODE=0 to skip)
./scripts/perf_mode.sh

# Enter the container
./Docker/docker_enter.sh

# In the container
source install/setup.bash
PROVIDER=cpu ./launch_px.sh                   # CPU
PROVIDER=trt ./launch_px.sh                   # GPU: TensorRT FP16 (default)
PROVIDER=trt TRT_FP16=false ./launch_px.sh    # GPU: TensorRT FP32
```

- Stop with **Ctrl+C**. Do not use Ctrl+Z: the suspended process keeps the camera and serial port open.
- The system waits (WATCH) until the PIR sensor fires, then switches to detection and tracking (DETECT).
- Detection images are saved to `SeamlessTrack/frames/` only when `SAVE_FRAMES=true` (change with `SAVE_DIR`).
- The log shows `px2: inference provider = trt` and a per-second `px2[timing] ... infer=...ms` line.

| Variable | Meaning | Default |
|---|---|---|
| `PROVIDER` | `trt` (TensorRT) / `cpu` (ONNX Runtime) | `trt` |
| `TRT_FP16` | `true` = FP16 / `false` = FP32 | `true` |
| `TRT_ENGINE` | Engine file to use (empty = pick from `engines/` automatically) | empty |
| `SAVE_FRAMES` | Save each detected frame as a PNG (one per frame; slows the loop) | `false` |
| `TIMING_CSV` | Write per-frame timings, errors, and commanded angles to a CSV file | empty |
| `KP` / `KD` | PD gains (both axes). `KP` acts as an integral gain and `KD` as a proportional gain. Its effect scales with the frame rate (0.15 at 30 fps = 0.3 at 15 fps). Measure the delay before raising `KP` | `0.15` / `0.10` (`0.3` if `PREDICT=false`) |
| `MAX_STEP` | Largest move per frame (degrees) | `3.0` |
| `DEAD_ZONE` | Dead zone (degrees). Keep at 1.0 or more while commands are integers | `1.2` (`1.0` if `PREDICT=false`) |
| `LOST_TIMEOUT` | Seconds without a detection before returning to WATCH | `1.0` |
| `ACTIVE_W` / `ACTIVE_H` / `ACTIVE_FPS` | Camera capture mode | `1920` / `1080` / `30.0` |
| `CAP_BUFFER` | Frames buffered by the camera driver (0 = leave as is). With 1 this camera drops every other frame (about 15 fps) | `2` |
| `CAM_FIXED_FPS` | `true` = run `v4l2-ctl ... exposure_dynamic_framerate=0` before launch so the frame rate does not drop in the dark | `true` |
| `CAMERA_DEV` | Camera device | `/dev/video/pir_camera` |
| `SAVE_DIR` | Where detected frames are saved | `SeamlessTrack/frames` |
| `MODEL_PATH` / `CALIB_PATH` | Model and calibration files (empty = `install/px2/share/px2/weights/`) | empty |
| `SERVO_LAG_MS` | Delay from capture until the servo moves (ms), used for the `servo_at_capture_*` CSV columns | `167.0` (`0.0` if `PREDICT=false`) |
| `REWAKE_DELAY_MS` | After returning to WATCH, do not wake again for this long even if the PIR stays HIGH | `1000` |
| `YAW_TARGET` | Horizontal target: `principal` = calibrated principal point (optical axis), `image` = image centre (old behaviour). With the current calibration the principal point is about 57 px right of the centre (about 2.8°). Tracking speed and jitter do not change | `principal` |
| `PREDICT` | `true` = predictive PD: estimate the person's angular velocity and add the lead to the error ([docs/predictive_pd.md](docs/predictive_pd.md)). `false` = PD only | `true` |
| `PREDICT_LEAD_S` | Lead time (s). Simulation tuning gave 0.18; on the robot (2026-12-11) 0.12 removed the horizontal jitter in front of a standing person | `0.12` |
| `PREDICT_PITCH` | `true` = also add the lead on the vertical axis. On the robot this made the vertical command jitter in front of a standing person | `false` |
| `POLICY` | v4.5: the RL policy (ONNX). Empty = no policy, same behaviour as v4.4. When set, `PREDICT` defaults to `false` (the PD the policy was trained on: `KD` 0.3, `DEAD_ZONE` 1.0) | empty |
| `POLICY_SCALE` | v4.5: scale of the policy's correction, 0–1. 1.0 = as trained. On the robot it was raised 0.3 → 0.5 → 1.0 | `0.3` |

To test the camera, inference and servos without the PIR sensor, see "Checking the wiring" in [docs/WIRING.md](docs/WIRING.md).

### Benchmarks

```bash
./SeamlessTrack/bench/host_monitor.sh cpu_base                 # Jetson host
TAG=cpu_base ./bench/1_baseline_cpu.sh                          # container: CPU baseline
TAG=trt_day1 BASELINE=cpu_base ./bench/2_3_trt_compare.sh       # container: compare with TensorRT
```
See [SeamlessTrack/bench/README.md](SeamlessTrack/bench/README.md).

### Large files

Not tracked by git. Copy them from your local machine.

| File | Location | Size | How to get it |
|---|---|---|---|
| `yolo11.onnx` | `SeamlessTrack/src/px2/weights/` | ~10 MB | **Required.** YOLO11n (output `[1,84,8400]`, 80 COCO classes) |
| `yolo11_fp16.engine` | `SeamlessTrack/engines/` | ~8 MB | `./make_engines.sh` (rebuild per device and TensorRT version) |
| `yolo11_fp32.engine` | `SeamlessTrack/engines/` | ~12 MB | Same as above |
| `onnxruntime-1.14.1-aarch64.tgz` | `Docker/third_party/` | a few MB | `./scripts/export_ort_from_image.sh` (only needed to rebuild the image) |
| `px-jetson_latest.tar.gz` | `~/` (outside the repo) | a few GB | `./scripts/image_backup.sh save` (image backup) |

### Remote access

Use Tailscale + SSH to reach the Jetson from any network; VNC goes through an SSH tunnel.
See the "SSH / Tailscale / VNC" section of [docs/03_commands.md](docs/03_commands.md).

## License

MIT. See [LICENSE](LICENSE). The Arduino runs Telemetrix4Arduino (GNU AGPL v3, https://github.com/MrYsLab/Telemetrix4Arduino), which is not included here.
YOLO11 is by Ultralytics (AGPL-3.0); its weights are not included here.

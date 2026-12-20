# PX v4.5 — RL Tracker

> **Status: complete (tag `v4.5`).** No further changes are planned for PX; the tools and methods move on to other robots.

**v4.5 adds a reinforcement-learning (RL) controller to PX v4.4.** A small LSTM policy, trained in a MuJoCo simulator,
adds a correction of up to ±1.5° per frame on top of the PD controller ("residual RL"). The policy runs inside px2 on the
Jetson CPU (ONNX Runtime, 0.18 ms per frame). Without `POLICY`, v4.5 behaves exactly like v4.4, and the default is still
the predictive PD from v4.4. Everything after the v4.5 section describes v4.4.

![Simulation replay: RL (solid) and PD (dashed, translucent) tracking a walking person](docs/media/px_sim_S2M_rl_vs_pd.gif)

*Simulation replay (MuJoCo), scenario S2M: the person walks back and forth along a line 2 m away at 0.74 m/s.
Centre: the pan-tilt head, the camera's field of view and the person. Solid: RL (the deployed policy); dashed and translucent: PD.
Left: horizontal and vertical errors, commanded and servo angles, the policy's correction. Bottom left: the camera image (IR style)
with the detection box. Mean horizontal error in this run: RL 2.91°, PD 4.04° (the predictive PD, not shown, is 1.13°).
[Full video (MP4)](https://github.com/madara-tribe/PX-v4.5-RLTracker/releases/download/v4.5/px_sim_S2M_rl_vs_pd.mp4)*

## v4.5: residual RL on the hardware

```
MuJoCo simulator ──▶ PPO teachers ──▶ distilled LSTM student ──▶ ONNX + metadata contract ──▶ px2 (C++, ONNX Runtime CPU)
 fitted to hardware   (residual on     (14 inputs → 64 → LSTM 64   (PD gains, dead zone, axis      checks the contract at start-up,
 logs: delays,         top of PD)       → 2 outputs)                ranges, camera size)            adds the correction to the PD step
 detection noise,
 walking speed)                         C++ ⇄ Python parity tests: observation, inference, correction and commands
```

The simulator and the training code (MuJoCo, PPO, distillation) are in a separate, private repository. This repository
contains what runs on the robot: the policy (`SeamlessTrack/src/px2/tests/data/policy_v2_s1.onnx` and its metadata), the
C++ that runs it, the tests, and the hardware logs.

How it was checked on the hardware (2026-12-19, person 2.0 m away; details in [docs/px45_stage5_todo.md](docs/px45_stage5_todo.md), Japanese):

1. **Correction scale 0 → 0.3 → 0.5 → 1.0.** At each step: no jitter in front of a standing person, no lost target, and
   S2 error not worse than PD. All passed.
2. **Performance test: does it keep the camera on the person?** Yes. 9 runs with the policy at full scale (S1–S3, 3 runs
   each): 0 losses, a detection in 100% of frames, and it followed the person without visible problems.
3. **Accuracy against PD and the v4.4 default** (27 runs, all on the same day):

| Controller | S1 command changes, standing | S2 error, normal walk | S3 error, slow walk | Losses |
|---|---|---|---|---|
| PD | 2.8 /s | 4.35° (~15 cm) | 3.44° (~12 cm) | 0 |
| Predictive PD (v4.4 default) | 3.7 /s | **2.20° (~8 cm)** | **2.20° (~8 cm)** | 0 |
| **RL (v4.5, scale 1.0)** | 3.7 /s | 3.77° (~13 cm) | 3.35° (~12 cm) | 0 |

In the simulator (same 2 m scenarios, delay 140 ms, 10 seeds) the same policy had S2 2.61° and S3 1.93°, against 6.92° and
3.87° for PD. On the hardware it is better than PD on the normal walk (−0.58°, −13%) and about the same on the slow walk,
but it does not reach the predictive PD, so the default stays the predictive PD.

**Why the gap from the simulator.** On the hardware the policy sees inputs it never saw in training:

- The tilt angle depends on the height of the pan-tilt head. With the head lower than in the simulator (commands
  97–109° instead of 84–90°), the policy added a steady downward correction (about 7.5° × scale). Setting the head to
  1.00 m, as in the simulator, removed it.
- The person's box is about twice as wide as in the simulator (18% of the image width instead of 9%; the height matches).
  The horizontal correction stays small (mean |action| 0.20 instead of 0.68 in simulation). Replaying the logs with the box
  width scaled to the simulator's range brings it back to 0.53–0.63 (open loop, so only an indication).

The next step is to train with more variation (person width, head height and tilt), so that these inputs stay inside the
training range. Whether that is enough to beat the predictive PD has not been tested yet.

How to run it: `POLICY=policies/policy_v2_s1.onnx POLICY_SCALE=1.0 ./launch_px.sh` (commands and tests: [docs/px45_setup.md](docs/px45_setup.md), Japanese).
px2 compares the policy's metadata with its own PD settings and refuses to start on a mismatch.

---

**Night-time person tracking on a Jetson Orin Nano.** A PIR sensor wakes the system, YOLO11n finds the
person in an IR camera image (TensorRT FP16, **10.3 ms per frame end-to-end, ~97 FPS**), and a pan-tilt
head driven by an Arduino keeps the camera pointed at them. ROS 2 Humble in Docker, C++.


## Results

Inference on the Jetson Orin Nano 8 GB (JetPack 6.2.1, TensorRT 10.3), YOLO11n 640×640, offline benchmark.

| Backend | Time per frame | Throughput | mAP50-95, COCO val `person` |
|---|---|---|---|
| CPU (ONNX Runtime 1.14) | ~88 ms | ~11 FPS | _TBD_ |
| TensorRT FP32 | 8.6 ms GPU compute | — | _TBD_ |
| **TensorRT FP16** | **5.4 ms GPU compute, 10.3 ms end-to-end** (pre 3.7 + infer 6.6 + post 0.02) | **~97 FPS** | _TBD_ |
| TensorRT INT8 | _TBD_ | _TBD_ | _TBD_ |

The camera runs at 30 fps (33 ms per frame), so after the move to TensorRT the camera, not inference,
limits the loop rate.

Closed-loop tracking (measured on the hardware on 2026-12-11, both controllers on the same day; person 2.0 m away, 31 Hz loop):

| Metric | PD only (`PREDICT=false`) | Predictive PD (default) |
|---|---|---|
| Camera-to-servo latency | ~200 ms (from the person moving until the camera starts to turn; then ~100 °/s) | same |
| Mean horizontal error, S1 standing | 0.66° (~2 cm) | 0.65° (~2 cm) |
| Mean horizontal error, S2 normal walk | 4.27° (~15 cm) | **2.18° (~8 cm), −49%** |
| Mean horizontal error, S3 slow walk | 3.15° (~11 cm) | **1.51° (~5 cm), −52%** |
| Command changes in front of a standing person (S1) | 2.8 /s | 4.4 /s |
| Losses (return to WATCH) | 0 | 0 |

Errors are the horizontal angle px2 computes between the calibrated principal point (`YAW_TARGET=principal`) and the box
centre, averaged over all detected frames (S1 includes walking in to the standing position). PD only: S1 1 run, S2 and S3
3 runs each. Predictive PD: 1 run each, lead 0.12 s, KD 0.10, dead zone 1.2°, horizontal axis only.

Centimetres are at 2 m ([docs/CONVENTIONS.md](docs/CONVENTIONS.md)). Details: [docs/02_experiment_data.md](docs/02_experiment_data.md), raw CSV logs: [docs/data/real/](docs/data/real/README.md), predictive PD: [docs/predictive_pd.md](docs/predictive_pd.md) (Japanese).

Still open (see [docs/IDS.md](docs/IDS.md)): ID tracking so it does not switch to another person (stage 11); 720p by default, a person-only model and a serial-receive fix (stage 10); sturdier wiring (stage 8).

## System

```
PIR (SB612B) ─▶ Arduino D2 ──Telemetrix──▶ px3 ──PIR state──▶ px2: WATCH ─(PIR HIGH)─▶ DETECT_TRACK
IR camera 1920×1080 @ 30 fps ─▶ capture thread (newest frame only) ─▶ px2
px2: YOLO11n (TensorRT FP16 / FP32 or ONNX Runtime CPU) ─▶ error → angle ─▶ [optional prediction] ─▶ incremental PD ─▶ px3
px3 ──Telemetrix──▶ Arduino D10 / D9 ─▶ pan / tilt servos
                    Jetson Orin Nano · ROS 2 Humble in Docker
```

## What improved over v4.3

| | v4.3 SensorField (Pattern-C) | v4.4 Jetson Tracker |
|---|---|---|
| Computer | Ubuntu PC, CPU inference | **Jetson Orin Nano 8 GB** (edge device) |
| Inference | ONNX Runtime CPU | **TensorRT FP16 / FP32**, or ONNX Runtime CPU, chosen at launch (`PROVIDER`) |
| Time per frame | — | 10.3 ms end-to-end with FP16 (CPU: ~88 ms) |
| Camera | Frames read in the control loop | Separate capture thread; only the newest frame is used (less latency). Frame rate held at 30 fps in the dark (`CAM_FIXED_FPS`, `CAP_BUFFER=2`) |
| Prediction | — | Predictive PD (`PREDICT`, on by default): a per-axis constant-velocity Kalman filter estimates the person's angular velocity and leads the error by `PREDICT_LEAD_S`, to make up for the camera-to-servo delay. Matches the Python reference in unit tests |
| PIR wake-up | Rising edge (could be missed) | Current level: wakes while PIR is HIGH (F25), with a re-wake delay |
| Return to WATCH | After N frames without detection | After `LOST_TIMEOUT` seconds |
| ROS 2 / container | Foxy, Docker on x86 | Humble, Docker on L4T (JetPack r36.4) |
| Measurement | — | Benchmarks (`SeamlessTrack/bench/`) and a per-frame timing CSV (`TIMING_CSV`) |
| Fixes | — | 23 of 28 issues from a code review fixed and checked on the hardware (F01–F27) |

Earlier versions: [v4.3](https://github.com/madara-tribe/PX-v4.3-SensorField) ·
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
| **v4.5 RL Tracker (this repo)** | Residual RL policy (LSTM) trained in MuJoCo, on top of PD; runs on the Jetson CPU in 0.18 ms | same as v4.4 |

- Wiring: [docs/WIRING.md](docs/WIRING.md) · 日本語版: [README_jp.md](README_jp.md)

---
## Repository layout

```
Docker/            Docker image (Dockerfile, docker_enter.sh, Makefile, pir_setup_udev/)
SeamlessTrack/     ROS 2 workspace (mounted at /ros2_ws/work in the container)
  src/             Core packages: px2 (inference + control), px3 (servo + PIR), px3_launch, custom_msgs
  build_px.sh      Build
  launch_px.sh     Launch
  make_engines.sh  Build TensorRT engines
  bench/           Inference benchmarks
  engines/         TensorRT engines (not tracked by git)
scripts/           Host-side helpers for the Jetson (setup, performance mode, image backup, ...)
calibration/       PIR / servo checks and camera intrinsics (calib_result_ir.yaml) tools (run on the Jetson host; run_camera_calib.sh)
ci_checks/         CI checks (run_local.sh runs them locally)
docs/              Wiring, experiment data, command reference, conventions, ID index, raw logs (data/real/), archive
```

---

## Requirements

| Item | Value |
|---|---|
| Board | Jetson Orin Nano Developer Kit (8 GB) |
| JetPack | 6.2.x (L4T R36, Ubuntu 22.04) |
| Docker image | `px-jetson:latest` — l4t-jetpack r36.4.0 + ROS 2 Humble + OpenCV 4.5.4 + ONNX Runtime 1.14.1 (CPU) + TensorRT 10.3 |
| Camera | ELP IR USB camera (32e4:9230), 1920x1080 @ 30 fps |
| Microcontroller | Arduino running Telemetrix, USB serial `/dev/ttyACM0` |
| Sensors / actuators | PIR sensor (SB612B), 2 servos (pan / tilt) |

---

## Setup (first time only)

### 1. Prepare the Jetson
```bash
git clone https://github.com/madara-tribe/PX-v4.4-JetsonTracker.git ~/PX4 && cd ~/PX4
./scripts/jetson_setup.sh        # timezone, Docker / serial / camera permissions, camera udev rule
# log out and log back in
./scripts/check_devices.sh       # check camera, Arduino and permissions
```

### 2. Copy the large files
They are not in git. Copy them from your local machine (see [Large files](#large-files)).
At minimum you need **`SeamlessTrack/src/px2/weights/yolo11.onnx`**.

### 3. Build the Docker image
```bash
cd Docker && make                # builds px-jetson:latest
```
ONNX Runtime 1.14.1 (CPU, aarch64): if `Docker/third_party/onnxruntime-1.14.1-aarch64.tgz` exists, it is used
(extract it from an existing image with `./scripts/export_ort_from_image.sh`). Otherwise it is downloaded from
Microsoft's NuGet package `Microsoft.ML.OnnxRuntime`. (github.com/microsoft/onnxruntime has returned 404 since 2026-11-17.)

### 4. Build the workspace (inside the container)
```bash
./Docker/docker_enter.sh         # enter the container (/ros2_ws/work = SeamlessTrack/)
./build_px.sh
source install/setup.bash
```

### 5. Build TensorRT engines (GPU only, once)
```bash
# On the Jetson host (another terminal): max performance + free memory
./scripts/perf_mode.sh --free-mem
# In the container: build FP32 and FP16 engines (~10 min)
./make_engines.sh                # -> engines/yolo11_fp16.engine, yolo11_fp32.engine
```

---

## Usage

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

To test the camera, inference and servos without the PIR sensor, see "Checking the wiring" in [docs/WIRING.md](docs/WIRING.md).

---

## Benchmarks

```bash
./SeamlessTrack/bench/host_monitor.sh cpu_base                 # Jetson host
TAG=cpu_base ./bench/1_baseline_cpu.sh                          # container: CPU baseline
TAG=trt_day1 BASELINE=cpu_base ./bench/2_3_trt_compare.sh       # container: compare with TensorRT
```
See [SeamlessTrack/bench/README.md](SeamlessTrack/bench/README.md).

---

## Large files

Not tracked by git. Copy them from your local machine.

| File | Location | Size | How to get it |
|---|---|---|---|
| `yolo11.onnx` | `SeamlessTrack/src/px2/weights/` | ~10 MB | **Required.** YOLO11n (output `[1,84,8400]`, 80 COCO classes) |
| `yolo11_fp16.engine` | `SeamlessTrack/engines/` | ~8 MB | `./make_engines.sh` (rebuild per device and TensorRT version) |
| `yolo11_fp32.engine` | `SeamlessTrack/engines/` | ~12 MB | Same as above |
| `onnxruntime-1.14.1-aarch64.tgz` | `Docker/third_party/` | a few MB | `./scripts/export_ort_from_image.sh` (only needed to rebuild the image) |
| `px-jetson_latest.tar.gz` | `~/` (outside the repo) | a few GB | `./scripts/image_backup.sh save` (image backup) |

---

## Remote access

Use Tailscale + SSH to reach the Jetson from any network; VNC goes through an SSH tunnel.
See the "SSH / Tailscale / VNC" section of [docs/03_commands.md](docs/03_commands.md).

---

## CI

| Workflow | What it checks |
|---|---|
| `cpp-ci` | clang-format (v14) on `SeamlessTrack/src` |
| `python-lint` | ruff format / lint and unit tests |
| `px-parameter-contract` | Launch-file and C++ parameters stay in sync, and the values `launch_px.sh` passes by default equal the launch-file defaults |
| `colcon-build` | Full ROS 2 build and `colcon test` (ONNX Runtime C++ SDK from NuGet; TensorRT is not available in CI, so the `trt` provider is compiled out). Tests: predictive PD matches the Python reference, replaying the hardware logs in `docs/data/real/` through the controller gives the recorded commands, timing-CSV format; v4.5: the RL policy's metadata check, and C++ (observation, ONNX Runtime inference, residual, commands) matches the Python simulator (reference data in `SeamlessTrack/src/px2/tests/data/policy_*`) |

Run the same checks locally: `./ci_checks/run_local.sh` (`--fix` applies formatting). Requires only uv: clang-format is pinned to 14.0.6 (the CI version) in the `dev` group of `pyproject.toml` and run with `uv run`.

---

## Documentation

| File | Contents |
|---|---|
| [docs/system_overview.md](docs/system_overview.md) | The whole system in one place: who does what (PIR, Arduino, px3, watch_node, px2), start-up, WATCH ⇄ DETECT, the per-frame loop, the delays, troubleshooting |
| [docs/WIRING.md](docs/WIRING.md) | Wiring diagram and pin tables |
| [docs/02_experiment_data.md](docs/02_experiment_data.md) | Environment, measurements (inference speed, tracking on the hardware), error list |
| [docs/03_commands.md](docs/03_commands.md) | Command reference by task, including how to record tracking runs |
| [docs/predictive_pd.md](docs/predictive_pd.md) / [predictive_pd_explained.pdf](docs/predictive_pd_explained.pdf) | Predictive PD: how it works, parameters, the comparison that set the defaults, tests |
| [docs/CONVENTIONS.md](docs/CONVENTIONS.md) | Conventions: controller names (PD / predictive PD), coordinates and signs, units (degrees vs cm), which calibration file is used |
| [docs/IDS.md](docs/IDS.md) | Index of IDs (fixes F01–F27, issues 1–28, stages 1–13, review points, test scenarios) with their current status |
| [docs/data/real/](docs/data/real/README.md) | Raw tracking logs from the hardware (CSV, 2026-12-01 to 2026-12-19) and what each file name means |
| [docs/px45_setup.md](docs/px45_setup.md) | v4.5: how the repository was made from v4.4, and the build and test commands |
| [docs/px45_test_todo.md](docs/px45_test_todo.md) / [docs/px45_stage5_todo.md](docs/px45_stage5_todo.md) | v4.5: tests of the policy in px2, and the hardware runs with the policy (results and conclusion) |
| [docs/ARCHIVE.md](docs/ARCHIVE.md) | Past records (build log, fix log, review, roadmap), kept as written at the time |

The documents in `docs/` are written in Japanese. Files from v4.3 that are no longer used in v4.4 are in [PX-v4.3-SensorField (night/pattern-C)](https://github.com/madara-tribe/PX-v4.3-SensorField/tree/night/pattern-C).

---

## License

MIT. See [LICENSE](LICENSE). The Arduino runs Telemetrix4Arduino (GNU AGPL v3, https://github.com/MrYsLab/Telemetrix4Arduino), which is not included here.
YOLO11 is by Ultralytics (AGPL-3.0); its weights are not included here.

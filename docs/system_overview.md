# PX system overview: from power-on to the servo turning

This document shows the whole PX4.4 system in one place: which part does what, how it starts, how it switches between WATCH and DETECT, what happens in every frame, and where the delays come from.
Conventions (controller names, signs, units, calibration) are in [CONVENTIONS.md](CONVENTIONS.md). Commands are in [03_commands.md](03_commands.md).

Value sources are marked: **[M]** measured on the hardware, **[S]** a simulation setting (px-mujoco), **[E]** an estimate, **[P]** a parameter (set in `launch_px.sh`).

| Section | Content |
| --- | --- |
| 0 | The whole system in one picture |
| 1 | Who does what (PIR, Arduino, px3, watch_node, px2) and the topics between them |
| 2 | From power-on to WATCH |
| 3 | Switching between WATCH and DETECT |
| 4 | The per-frame loop ③–⑩ |
| 5 | The six "delays" |
| 6 | One timeline of a command |
| 7 | Notes on the delays |
| 8 | Troubleshooting: what to look at |
| 9 | Glossary |

## 0. The whole system in one picture

```
 Jetson Orin Nano — Docker container (./Docker/docker_enter.sh)
 ┌───────────────────────────────────────────────────────────────────────────────┐
 │  process "px2"  (src/px2/src/main.cpp)                    process "watch_node" │
 │  ┌──────────────────────────────┐  ┌───────────────────┐  ┌─────────────────┐ │
 │  │ px2  detection + control     │  │ px3  servo + PIR  │  │ watch_node      │ │
 │  │  ③④ frame grabber thread     │  │  ⑦ round, send    │  │  ① PIR HIGH and │ │
 │  │  ⑤ YOLO → error (deg)        │  │    over serial    │  │    px3 ready →  │ │
 │  │  ⑥ predictive PD             │──┤  /inference       │  │    wake px2     │ │
 │  │  WATCH ⇄ DETECT_TRACK        │  │                   │  │                 │ │
 │  └──────┬───────────────▲───────┘  └──┬──────▲─────┬───┘  └──▲──────┬───────┘ │
 │         │ /px_wakeup     │ /px3_ready   │      │     │ /pir/state   │          │
 │         │ (false, true)  └──────────────┘      │     └─────────────┘          │
 │         └───────────────────────────────────────────────── /px_wakeup (true) ─┘
 └─────────┼──────────────────────────────────────┼────────────────────────────────┘
           │ USB (UVC, MJPEG 1920x1080 @ 30 fps)  │ USB serial (Telemetrix, 115200)
   ┌───────┴────────┐                      ┌──────┴───────────────┐
   │ IR camera (ELP)│                      │ Arduino (Telemetrix) │
   │ ③ exposure     │                      │  D2  ← PIR (SB612B)  │ ①
   │ ④ USB transfer │                      │  D9  → servo Y (tilt)│ ⑧⑨⑩
   └───────▲────────┘                      │  D10 → servo X (pan) │
           │ the camera sits on the        └──────────────────────┘
           └──── pan-tilt; ⑩ turns it, the next ③ sees the result
```

- ① and ② happen once, when a person arrives. ③–⑩ repeat every frame (about every 33 ms) while tracking.
- ③–⑥ "see and decide" (camera, px2); ⑦–⑩ "move" (px3, Arduino, servos).
- Wiring: [WIRING.md](WIRING.md).

## 1. Who does what

| Part | Responsibility | Receives | Sends | Code |
| --- | --- | --- | --- | --- |
| PIR (SB612B) | Senses body heat; drives D2 HIGH while it detects | — | D2 level | — |
| Arduino | Runs the Telemetrix firmware: PWM for the two servos, reports D2 changes | serial commands | PWM, D2 reports | Telemetrix |
| px3 | Talks to the Arduino over serial. At start: attaches both servos, sends the centre angle (90°, 90°), enables PIR reporting, publishes `/px3_ready`. Publishes the PIR level on every change and every 200 ms. Rounds each command to an integer and writes it to the servos. When px2 goes back to WATCH, asks the Arduino to report D2 again and republishes the level | `/inference`, `/px_wakeup` | `/pir/state`, `/px3_ready` | `src/px3/src/px3_servo_node.cpp` |
| watch_node | Wakes px2: when the PIR is HIGH and px3 is ready, publishes `/px_wakeup=true` once. Re-arms when px2 publishes `/px_wakeup=false`, and wakes px2 again 1 s later if the PIR is still HIGH | `/pir/state`, `/px3_ready`, `/px_wakeup` | `/px_wakeup=true` | `src/px3/src/watch_node.cpp` |
| px2 | Camera, YOLO, error in degrees, predictive PD, WATCH ⇄ DETECT_TRACK, timing CSV | `/px_wakeup`, `/px3_ready` | `/inference`, `/px_wakeup` | `src/px2/src/px2_node.cpp` and the headers it lists |

px2 and px3 run in one process (one executable, one executor); watch_node is a separate process. px3 gets its parameters (serial port, baud rate, centre angles, PIR pin) from px2, because launch arguments reach px2 only.

### Topics

| Topic | Type | Publisher → subscriber | When | QoS |
| --- | --- | --- | --- | --- |
| `/pir/state` | `std_msgs/Bool` | px3 → watch_node | On every D2 change, every 200 ms, and when px2 returns to WATCH | transient_local (a late subscriber gets the last value) |
| `/px3_ready` | `std_msgs/Bool` | px3 → px2, watch_node | Once at start: `true` if the serial link and servos are set up, `false` if not | transient_local |
| `/px_wakeup` | `std_msgs/Bool` | watch_node → px2 (`true`); px2 → watch_node, px3 (`false` on WATCH, `true` on DETECT) | See section 3 | transient_local |
| `/inference` | `custom_msgs/AbsResult` (`x_angle`, `y_angle`, float degrees) | px2 → px3 | In DETECT, on frames where an axis moved | reliable, keep last 1 |

`transient_local` means the last message is kept and delivered to a node that subscribes later, so the start order of the nodes does not matter.

### How a command becomes an angle

px2 keeps the command as a decimal absolute angle (centre 90°, range pan 30–150°, tilt 50–130° **[P]**) → `/inference` (float) → px3 rounds it (`lround`) → Telemetrix servo write over serial → Arduino PWM at 50 Hz → servo. One frame moves the command by at most 3° (`MAX_STEP`) **[P]**, so the top speed is about 93°/s at 31 Hz.

## 2. From power-on to WATCH

| Step | What happens | Log line to look for |
| --- | --- | --- |
| 1 | `./Docker/docker_enter.sh` starts the container. On the first run after boot it applies the performance mode (MAXN + jetson_clocks); without it inference takes about 20 ms instead of 6 ms **[M]** | `INFO: applying perf_mode` or `perf_mode already applied` |
| 2 | `./launch_px.sh` sets `exposure_dynamic_framerate=0` on the camera (so auto-exposure cannot halve the fps in the dark), picks the TensorRT engine file, prints the settings | `INFO: control KP=...`, `INFO: predict=...` |
| 3 | `ros2 launch` starts the px2 process and the watch_node process | `watch_node ready. pir_debounce_ms=200 rewake_delay_ms=1000` |
| 4 | px2 reads its parameters, opens the camera, loads the calibration and the model | `px2: control kp=...`, `px2: range x=[30, 150] y=[50, 130]`, `px2: predictive PD ENABLED ...`, `px2: inference provider = trt` |
| 5 | px3 opens the serial port, attaches the servos, sends the centre angle, enables PIR reporting, publishes `/px3_ready` | `px3: serial OK (servo + PIR)`, `px2: received px3_ready=True`, `watch_node: px3_ready received` |
| 6 | 50 ms after the executor starts, px2 starts its processing thread, which starts the frame-grabber thread and enters WATCH | `[px2] pipeline start` |

If px3 cannot open the serial port it publishes `/px3_ready=false`; watch_node then never wakes px2 and px2 never enters DETECT.

## 3. Switching between WATCH and DETECT

```
                  ┌──────────────────────────────────────────────┐
                  │ WATCH                                         │
   start ───────▶ │  grabber thread keeps reading, does not decode│
                  │  px2 checks for a wake-up every 50 ms         │
                  └───────┬───────────────────────────▲───────────┘
   PIR HIGH  ──▶ px3 publishes /pir/state=true (at once, then every 200 ms)
             ──▶ watch_node: px3 ready, not already sent,          │
                 ≥200 ms since its last wake-up,                   │
                 ≥1 s since px2 returned to WATCH                  │
             ──▶ /px_wakeup=true                                   │
             ──▶ px2 sees it within 50 ms (and px3 is ready)       │
                          │ ② about 5–55 ms                        │ no detection for 1 s
                  ┌───────▼───────────────────────────┴───────────┐ (LOST_TIMEOUT)
                  │ DETECT_TRACK                                   │
                  │  session_id += 1; restart from the current     │
                  │  command (not the centre); reset the predictor │
                  │  grabber starts decoding; /px_wakeup=true      │
                  │  ③–⑩ every frame (section 4)                   │
                  └────────────────────────────────────────────────┘
   back to WATCH: stop decoding, publish /px_wakeup=false
             ──▶ watch_node re-arms; px3 asks the Arduino for D2 and republishes /pir/state
             ──▶ if the PIR is still HIGH, watch_node wakes px2 again 1 s later (REWAKE_DELAY_MS)
```

| Transition | Condition | Parameter |
| --- | --- | --- |
| WATCH → DETECT | `/px_wakeup=true` received and `/px3_ready=true` | watch_node: `pir_debounce_ms` 200, `rewake_delay_ms` 1000 **[P]** |
| DETECT → WATCH | No person detected for 1 s (counted from the last detection, or from entering DETECT) | `LOST_TIMEOUT` 1.0 s **[P]** |
| Re-wake | PIR still HIGH 1 s after px2 returned to WATCH | `REWAKE_DELAY_MS` 1000 **[P]** |

- `pir_debounce_ms` is the minimum gap between two wake-ups. It does **not** wait for the PIR to stay HIGH for 200 ms; the wake-up is sent on the first HIGH report.
- The PIR itself holds D2 HIGH for a while after the last motion (set on the sensor). While it stays HIGH, px2 keeps being woken every ~1 s after each loss.
- In WATCH the grabber keeps pulling frames from the camera without decoding them, so no stale frames pile up and the first DETECT frame is fresh.
- The CSV `session_id` counts DETECT entries; `to_watch=1` marks the frame where px2 went back to WATCH.

## 4. The per-frame loop ③–⑩

```
 ③ exposure ──▶ ④ transfer, decode ──▶ ⑤ YOLO + error ──▶ ⑥ control ──┐
   camera        USB, MJPEG decode,      px2, ~9 ms          px2, ~0.1 ms │ command angle
   ③④ 140 ms [S] buffer wait                                              ▼
 ⑩ servo turns ◀── ⑨ servo starts ◀── ⑧ wait for PWM ◀── ⑦ serial ◀──────┘
   up to 300°/s     PWM → servo          50 Hz frame          px3 → Arduino
   (time constant)  ~5 ms [E]            0–20 ms (avg 10) [E] ~2 ms [E]
   └── the camera turns; the next ③ sees the new direction
```

The loop runs every ~33 ms, but one command takes about 200 ms from ⑦ to ⑤ **[M]**, so about six frames overlap.

| Step | What happens | Where in the code | CSV column | Typical value |
| --- | --- | --- | --- | --- |
| ③④ | Exposure, USB transfer, MJPEG decode. A separate thread keeps reading and keeps only the newest frame | `vision/latest_frame_grabber.hpp`, `Px2Node::nextFrame()` | `frame_age_ms` (capture → processing start) | 0.7 ms **[M]** (the 140 ms before capture is not visible in the CSV) |
| ⑤ | YOLO pre-process, inference (TensorRT FP16), post-process; take the largest box | `vision/detection.hpp` | `pre_ms`, `infer_ms`, `post_ms`, `n_det`, `box_area`, `detected` | 3.0 / 6.2 / 0.03 ms **[M]** (YOLO total ~9 ms) |
| ⑤ | Box centre → error in degrees (target: principal point horizontally, half height vertically); servo angle at capture time from the command history | `vision/axis_error.hpp`, `control/command_history.hpp` | `yaw_err_deg`, `pitch_err_deg`, `servo_at_capture_*`, `target_abs_*` | — |
| ⑥ | Predictive offset (pan only by default), dead zone, PD, loss check | `control/tracking_controller.hpp` | `pred_off_*`, `cmd_x_deg`, `cmd_y_deg`, `published`, `to_watch`, `control_ms` | `control_ms` 0.05–0.15 ms **[M]** |
| ⑦ | Publish `/inference`; px3 rounds and sends over serial | `Px2Node::publishCommand()`, `Px3ServoNode::on_angle()` | `published` | ~2 ms **[E]** |
| ⑧⑨⑩ | Arduino PWM, servo starts and turns | Arduino, servo | — | see section 5 |
| loop | Time between DETECT iterations | `control/frame_clock.hpp` | `loop_ms` | 32 ms = 31 Hz **[M]** |

All CSV columns: `io/timing_csv.hpp`. Raw logs: [data/real/](data/real/README.md).

## 5. The six "delays"

Four are pure delays (a shift in time, no time constant): A, B, C, D. Two are the whole loop including the time the servo takes to finish turning: E, F. ① and ② happen once at start and are not part of any of them.

| | Delay | Value | Covers | Kind | Used for |
| --- | --- | --- | --- | --- | --- |
| A | Simulation camera delay `camera.latency_ms` | 140 ms **[S]** | ③④ | pure | From exposure until px2 has the frame. Tuned so that the simulated STEP matches E |
| B | Evaluation conditions | 120 / 140 / 160 ms **[S]** | ③④ | pure | Changes A to check that performance holds for other delays |
| C | Randomisation range | 100–180 ms **[S]** | ③④ | pure | Range of A per training episode |
| D | `SERVO_LAG_MS` | 167 ms **[P][E]** | ⑦⑧⑨ + start of ⑩ + ③④ | pure (estimate, no time constant) | Predictive PD looks up the servo angle at the moment of capture from the command history: 140 + 2 (⑦) + 10 (⑧ average) + 5 (⑨) + 10 (⑩ allowance). Used by the default (predictive PD). With `PREDICT=false` it is 0 and `servo_at_capture_*` in the CSV is not delay-compensated |
| E | STEP on the hardware | 190–200 ms **[M]** | ⑦⑧⑨⑩③④⑤ | whole loop (delay + time constant) | From sending a command until the camera's turn shows up in the error. The simulation gives 210 ms with A = 140. Logs: `data/real/2026-12-01/live_step_*` |
| F | "About 6 frames" | ~200 ms ÷ 33 ms | same as E | whole loop | E counted in frames: about six more commands are sent before the first one shows its effect |

Simulation values come from px-mujoco `configs/pipeline.yaml` and `configs/servo.yaml`.

## 6. One timeline of a command

Time 0 = the moment ⑥ issues a command. Simulation values; ⑩ is what remains of 210 ms (about 44 ms).

```
 ms     0    10   20   30   40   50   60  ...                         200  210
 steps  |⑦|⑧ |⑨|---- ⑩ servo turns ----|======== ③④ camera 140 ms ========|⑤|
 A,B,C                                  |---- ③④ only (A 140, B 120/140/160, C 100–180) ----|
 D      |- ⑦⑧⑨ 17 + ⑩ allowance 10 -|.... rest of ⑩ (not counted) ....|---- ③④ 140 ----|
 E      |====== STEP on hardware 190–200 ms (simulation 210 ms) = whole loop ======|
 F      |-33-|-33-|-33-|-33-|-33-|-33-|  about 6 frames
```

A, B, C cover ③④ only; D covers ⑦ to ④ (only the first 10 ms of ⑩); E and F cover ⑦ to ⑤.

## 7. Notes on the delays

- **A (140 ms) is a fitted value.** It was not measured for ③④ alone; it was chosen so that the simulated STEP matches E. Any error in the estimates for ⑦–⑩ is absorbed into A. To split it, film a phone stopwatch with the camera, show the camera image on a screen, photograph both together and read the difference (not a priority).
- **D does not include ⑤⑥.** It goes back in time from the moment px2 receives the frame (end of ④). E includes ⑤ (about 9 ms).
- **The ~30 ms between D and E is mostly ⑩'s time constant.** D counts only 10 ms of ⑩; E includes the whole turn.
- **Only D is a hardware setting** (`SERVO_LAG_MS` in `launch_px.sh`; breakdown in [predictive_pd.md](predictive_pd.md)). A–C are px-mujoco settings; E and F are measurements.

## 8. Troubleshooting: what to look at

| Symptom | Look at | Likely cause / fix |
| --- | --- | --- |
| A person walks in but nothing happens | `px3: serial OK`, `px2: received px3_ready=True`, `watch_node: PIR HIGH`, `watch_node: PIR is HIGH → /px_wakeup = true`, `px2: enter DETECT+TRACK mode` — the first missing line tells you where it stops | No `serial OK`: serial port / Arduino. No `PIR HIGH`: PIR wiring (D2) or sensitivity. No `enter DETECT`: px2 not running its loop (`[px2] pipeline start`) |
| Goes back to WATCH while the person is still there | CSV `detected` and `to_watch`; `best_conf` | No detection for 1 s: lighting, distance, `conf_threshold`, or the person left the field of view (moving faster than ~93°/s) |
| Starts again about 1 s after stopping | `watch_node: ... PIR monitoring resumed`, then `/px_wakeup = true` | Intended: the PIR is still HIGH, so watch_node wakes px2 again after `REWAKE_DELAY_MS` |
| Loop at ~15 Hz instead of ~31 Hz | CSV `loop_ms` (~67 ms), `summary.md` | `CAP_BUFFER=1` (use 2), or auto-exposure (`CAM_FIXED_FPS=true`) |
| Inference ~20 ms instead of ~6 ms | CSV `infer_ms` | Performance mode not applied (section 2, step 1) |
| Inference ~88 ms | `px2: requested provider 'trt' is NOT in use. Running on CPU` | TensorRT engine missing or not loadable; see the `[trt]` lines |
| Swings left and right in front of a still person | CSV `cmd_x_deg` changes per second (S1) | Prediction lead too long, `PREDICT_PITCH=true`, or Kp too high for 30 fps (keep 0.15) |
| Camera cannot be opened | `Failed to open camera` | Another process holds it: `./kill_camera_users.sh` |
| Servos do not move although tracking | CSV `published`; px3 log | `published` stays 0: error inside the dead zone. Otherwise the serial link |

More command-level fixes: [03_commands.md](03_commands.md).

## 9. Glossary

| Term | Meaning |
| --- | --- |
| WATCH | px2 waits for a wake-up; the camera is read but frames are not decoded |
| DETECT_TRACK | px2 runs YOLO and controls the servos every frame |
| Session | One stay in DETECT_TRACK (CSV `session_id`) |
| Wake-up | `/px_wakeup=true` from watch_node |
| Dead zone | If the error is smaller than this (1.2° default, 1.0° for PD), that axis does not move |
| Prediction lead | How far ahead predictive PD aims (0.12 s, pan only) |
| Principal point | Where the optical axis hits the image (x = 1016.7 px); the horizontal target |
| PD / predictive PD | The two controllers; values in [CONVENTIONS.md](CONVENTIONS.md) section 1 |

#!/usr/bin/env bash
# ============================================================
#  launch_px.sh — PX を起動する（コンテナ内 /ros2_ws/work で実行）
#
#    PROVIDER=cpu ./launch_px.sh                  # CPU（ONNX Runtime）
#    PROVIDER=trt ./launch_px.sh                  # TensorRT FP16（既定）
#    PROVIDER=trt TRT_FP16=false ./launch_px.sh   # TensorRT FP32
#  止めるときは Ctrl+C（Ctrl+Z は使わない）
#
#  WATCH        : PIR の検知（/px_wakeup）を待つ。カメラの映像は読み捨て
#  DETECT_TRACK : YOLO11 推論 → PD 制御 → サーボ指令。検出画像は
#                 frames/ に保存（SAVE_FRAMES=true のとき。SAVE_DIR で変えられる）
#
#  調整用の変数（どれも省略できる。例: KD=0 DEAD_ZONE=1.5 ./launch_px.sh）
#    KP / KD        PD ゲイン（両軸共通）。この制御は「位置に足していく」形なので、
#                   KP は実質的に積分、KD は実質的に比例のゲインとして効く。
#                   KP は遅延が長いほど行き過ぎる。上げる前に遅延を測ること
#                   （目安: 遅延 100 ms 以下なら 0.4 まで。165 ms を超えるなら 0.2）
#                   KD は 1 フレームあたりの誤差の変化に掛ける。0〜0.6 では差が小さい
#    MAX_STEP       1 フレームで動かす最大量（度）
#    DEAD_ZONE      死帯（度、両軸共通）
#    LOST_TIMEOUT   見失ってから WATCH に戻るまでの時間（秒）
#    ACTIVE_W / ACTIVE_H / ACTIVE_FPS   カメラの取り込み（例: ACTIVE_W=1280 ACTIVE_H=720）
#    CAP_BUFFER     カメラ側に溜めるフレーム数（既定 2。0 = 指定しない）
#                   1 にすると fps が半分になる（2026-12-01 の計測: ELP の IR カメラ、1920x1080 MJPG で
#                   buffer=1 は loop 約 67 ms = 15 Hz、buffer=2 は約 32 ms = 30 Hz。age はどちらも 0.7 ms）。
#                   px2 が 1 つのバッファを使っている間に届いたフレームは置き場所がなく捨てられるため。
#                   px2 は別スレッドでカメラを読み続けるので、2 にしても古いフレームは溜まらない
#    CAM_FIXED_FPS  true = 起動前に v4l2-ctl で exposure_dynamic_framerate=0 にする（既定）。
#                   暗い所で自動露出がフレームの間隔を延ばして fps が落ちるのを防ぐ。
#                   再起動やカメラの抜き差しで戻るので、毎回起動時に設定する。v4l2-ctl が無ければ飛ばす
#    SERVO_LAG_MS   サーボが指令に追いつくまでの遅れ（ms）。CSV の servo_at_capture_* に効く。
#                   PREDICT=true のときは制御にも効く（撮影時の指令角を引く）。
#                   カメラの遅れ + シリアル + PWM 半周期 + サーボの応答 + 10 ms が目安
#                   PREDICT=true で未指定なら 167（カメラの遅れ 140 + シリアル 2 + PWM 半周期 10 + 応答 5 + 10）
#    YAW_TARGET     横の目標。principal（既定）= 校正の主点（光軸）、image = 画像の中心（旧の動き）。
#                   主点は画像の中心より約 57 px 右（新しい校正、1920 幅）。追従の速さや揺れは変わらない
#    PREDICT        true = 予測つき PD（既定）。人の絶対角から速度を推定し、先読みした分を誤差に足す。
#                   false = PD だけ（2026-12 までの既定）。KD と DEAD_ZONE の既定も切り替わる
#                   （予測つき PD: KD 0.10・DEAD_ZONE 1.2、PD だけ: KD 0.3・DEAD_ZONE 1.0）
#    PREDICT_LEAD_S 先読みの時間（秒、既定 0.12）。シミュレーションの調整値は 0.18 だったが、
#                   2026-12-11 の実機で 0.18 は止まった人の前で横が揺れたため 0.12 にした
#    PREDICT_PITCH  true = 縦の軸にも先読みを足す。既定 false（横だけ）。実機で縦に足すと、
#                   止まった人の前で縦の指令が揺れた（枠の上下の揺れを速度と見なすため）
#    REWAKE_DELAY_MS  WATCH に戻ってから、PIR が HIGH のままでも再起動しない時間（ms）
#    SAVE_DIR       検出画像の保存先（既定は このスクリプトの場所/frames）
#    MODEL_PATH / CALIB_PATH  モデルと校正ファイル（空なら install/px2/share/px2/weights/）
#    POLICY         RL の方策の ONNX（PX4.5。python -m pxrl export で書き出したもの）。空なら使わない（既定）。
#                   指定して PREDICT を指定しなければ PREDICT=false にする（KD 0.3、DEAD_ZONE 1.0 も
#                   PD だけの既定になる）。方策は予測なしの PD の上で学習したので、px2 は起動のときに
#                   ONNX のメタデータと KP・KD・DEAD_ZONE などを比べ、違えば起動を止める
#    POLICY_SCALE   補正の倍率 0〜1（既定 0.3）。実機では 0.3 → 0.5 → 1.0 と上げる。1.0 が学習どおり
#      例: POLICY=$PWD/policies/tracking_policy.onnx POLICY_SCALE=0.3 TIMING_CSV=... ./launch_px.sh
# ============================================================
set -e

PROVIDER="${PROVIDER:-trt}"          # trt | cpu
TRT_FP16="${TRT_FP16:-true}"          # TensorRT の精度: true=FP16 / false=FP32
TRT_ENGINE="${TRT_ENGINE:-}"          # 使う .engine（空なら engines/ を探し、無ければ px2 が作る）
SAVE_FRAMES="${SAVE_FRAMES:-false}"   # true にすると検出フレームごとに PNG を 1 枚保存（ループが遅くなる）
TIMING_CSV="${TIMING_CSV:-}"          # 計測 CSV の出力先（空なら書かない）

# RL の方策（PX4.5）。使うときは、予測なしの PD（学習と同じ土台）を既定にする
POLICY="${POLICY:-}"
POLICY_SCALE="${POLICY_SCALE:-0.3}"
if [[ -n "${POLICY}" && -z "${PREDICT:-}" ]]; then
  PREDICT=false
  echo "INFO: POLICY が指定されたので PREDICT=false（学習と同じ PD: KD 0.3、DEAD_ZONE 1.0）"
fi

# 既定は予測つき PD（PX4.4 の実機の確認のあとに切り替えた）。PREDICT=false で今までの PD に戻る。
# KD と DEAD_ZONE の既定は制御ごとに違う（シミュレーションで遅れ 140 ms に合わせて調整した値を丸めたもの）
PREDICT="${PREDICT:-true}"            # true = 予測つき PD、false = PD だけ
KP="${KP:-0.15}"
if [[ "${PREDICT}" == "true" ]]; then
  KD="${KD:-0.10}"
  DEAD_ZONE="${DEAD_ZONE:-1.2}"
else
  KD="${KD:-0.3}"
  DEAD_ZONE="${DEAD_ZONE:-1.0}"
fi
MAX_STEP="${MAX_STEP:-3.0}"
LOST_TIMEOUT="${LOST_TIMEOUT:-1.0}"
ACTIVE_W="${ACTIVE_W:-1920}"
ACTIVE_H="${ACTIVE_H:-1080}"
ACTIVE_FPS="${ACTIVE_FPS:-30.0}"
CAP_BUFFER="${CAP_BUFFER:-2}"
CAM_FIXED_FPS="${CAM_FIXED_FPS:-true}"
CAMERA_DEV="${CAMERA_DEV:-/dev/video/pir_camera}"
YAW_TARGET="${YAW_TARGET:-principal}" # 横の目標: principal = 校正の主点（光軸）、image = 画像の中心（旧）
PREDICT_LEAD_S="${PREDICT_LEAD_S:-0.12}"
PREDICT_PITCH="${PREDICT_PITCH:-false}" # true = 縦の軸にも先読みを足す（既定は横だけ）
if [[ "${PREDICT}" == "true" ]]; then
  # 撮影 → サーボが動くまで。カメラ 140 + シリアル 2 + PWM 半周期 10 + 応答 5 + 10 = 167 ms
  # （内訳は docs/predictive_pd.md。実機の STEP 約 200 ms はこれにサーボが回り切る時間を足したもの）
  SERVO_LAG_MS="${SERVO_LAG_MS:-167.0}"
else
  SERVO_LAG_MS="${SERVO_LAG_MS:-0.0}"
fi
REWAKE_DELAY_MS="${REWAKE_DELAY_MS:-1000}"
MODEL_PATH="${MODEL_PATH:-}"
CALIB_PATH="${CALIB_PATH:-}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SAVE_DIR="${SAVE_DIR:-${SCRIPT_DIR}/frames}"

# make_engines.sh で作ったエンジンがあれば自動で使う
if [[ "${PROVIDER}" == "trt" && -z "${TRT_ENGINE}" ]]; then
  PREC=$([[ "${TRT_FP16}" == "true" ]] && echo fp16 || echo fp32)
  if [[ -s "${SCRIPT_DIR}/engines/yolo11_${PREC}.engine" ]]; then
    TRT_ENGINE="${SCRIPT_DIR}/engines/yolo11_${PREC}.engine"
  else
    echo "INFO: engines/yolo11_${PREC}.engine がありません。px2 がエンジンを作ります（数分。./make_engines.sh 推奨）"
  fi
fi
[[ -n "${TRT_ENGINE}" ]] && echo "INFO: TensorRT engine = ${TRT_ENGINE}"
echo "INFO: control KP=${KP} KD=${KD} MAX_STEP=${MAX_STEP} DEAD_ZONE=${DEAD_ZONE} LOST_TIMEOUT=${LOST_TIMEOUT}"
echo "INFO: predict=${PREDICT} predict_lead_s=${PREDICT_LEAD_S} predict_pitch=${PREDICT_PITCH} servo_lag_ms=${SERVO_LAG_MS} yaw_target=${YAW_TARGET}"
echo "INFO: camera ${ACTIVE_W}x${ACTIVE_H} @ ${ACTIVE_FPS} buffer=${CAP_BUFFER} save_frames=${SAVE_FRAMES}"
if [[ -n "${POLICY}" ]]; then
  echo "INFO: RL policy = ${POLICY} scale=${POLICY_SCALE}"
else
  echo "INFO: RL policy = (none)"
fi

# 暗い所で自動露出が fps を下げないようにする（カメラを開く前に設定する）
if [[ "${PX_LAUNCH_DRY_RUN:-0}" != "1" && "${CAM_FIXED_FPS}" == "true" ]]; then
  if command -v v4l2-ctl >/dev/null 2>&1; then
    if v4l2-ctl -d "${CAMERA_DEV}" -c exposure_dynamic_framerate=0 2>/dev/null; then
      echo "INFO: ${CAMERA_DEV} exposure_dynamic_framerate=0"
    else
      echo "WARN: exposure_dynamic_framerate を設定できませんでした（カメラを使用中か、項目が無い）"
    fi
  else
    echo "WARN: v4l2-ctl がありません。ホストで v4l2-ctl -d /dev/video0 -c exposure_dynamic_framerate=0 を打ってください"
  fi
fi

# ros2 launch は空の値（name:=）を受け付けないので、値があるときだけ渡す
EXTRA_ARGS=()
[[ -n "${TIMING_CSV}" ]] && EXTRA_ARGS+=("timing_csv:=${TIMING_CSV}")
[[ -n "${TRT_ENGINE}" ]] && EXTRA_ARGS+=("trt_engine:=${TRT_ENGINE}")
[[ -n "${MODEL_PATH}" ]] && EXTRA_ARGS+=("model_path:=${MODEL_PATH}")
[[ -n "${CALIB_PATH}" ]] && EXTRA_ARGS+=("calib_path:=${CALIB_PATH}")
[[ -n "${POLICY}" ]] && EXTRA_ARGS+=("policy_path:=${POLICY}")

# PX_LAUNCH_DRY_RUN=1: ros2 launch を実行せず、渡す引数を 1 行に 1 つ表示する
#   （CI の ci_checks/check_launch_sh_defaults.py が、launch ファイルの既定と同じかを確かめる）
LAUNCH_CMD=(ros2 launch px3_launch px3_system_launch.py)
[[ "${PX_LAUNCH_DRY_RUN:-0}" == "1" ]] && LAUNCH_CMD=(printf '%s\n')

"${LAUNCH_CMD[@]}" \
  camera_path:=${CAMERA_DEV} \
  serial_port:=/dev/ttyACM0 \
  baudrate:=115200 \
  pir_pin:=2 \
  x_center_deg:=90.0 \
  y_center_deg:=90.0 \
  xmax:=150.0 xmin:=30.0 \
  ymax:=130.0 ymin:=50.0 \
  save_frames:=${SAVE_FRAMES} \
  active_width:=${ACTIVE_W} \
  active_height:=${ACTIVE_H} \
  active_fps:=${ACTIVE_FPS} \
  capture_buffer_size:=${CAP_BUFFER} \
  save_dir:=${SAVE_DIR} \
  servo_lag_ms:=${SERVO_LAG_MS} \
  predict_enable:=${PREDICT} \
  yaw_target:=${YAW_TARGET} \
  predict_lead_s:=${PREDICT_LEAD_S} \
  predict_pitch:=${PREDICT_PITCH} \
  rewake_delay_ms:=${REWAKE_DELAY_MS} \
  lost_timeout_s:=${LOST_TIMEOUT} \
  conf_threshold:=0.25 \
  max_step_deg:=${MAX_STEP} \
  kp_yaw:=${KP} \
  kd_yaw:=${KD} \
  kp_pitch:=${KP} \
  kd_pitch:=${KD} \
  dead_zone_yaw_deg:=${DEAD_ZONE} \
  dead_zone_pitch_deg:=${DEAD_ZONE} \
  policy_scale:=${POLICY_SCALE} \
  ort_provider:=${PROVIDER} \
  trt_fp16:=${TRT_FP16} \
  trt_cache_dir:=${SCRIPT_DIR}/trt_cache/$([[ "${TRT_FP16}" == "true" ]] && echo fp16 || echo fp32) \
  "${EXTRA_ARGS[@]}"

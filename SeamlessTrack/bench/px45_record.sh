#!/usr/bin/env bash
# ============================================================
#  px45_record.sh — PX4.5 の段階 5 の記録を 1 本撮る（コンテナの中、/ros2_ws/work で）
#
#    ./bench/px45_record.sh <設定> <場面> <回>
#      設定: live = PD（PREDICT=false）
#            fin  = 予測つき PD（PX4.4 の既定。何も付けない）
#            rl0 / rl03 / rl05 / rl = 方策の倍率 0 / 0.3 / 0.5 / 1.0（POLICY を付ける）
#      場面: s1（2 m で立つ）、s2（2 m の線を普通に歩く）、s3（ゆっくり歩く）、re（見失って戻る）など
#      回  : a、b、c
#    例: ./bench/px45_record.sh rl03 s1 a
#
#  書く先: ${OUT}/<設定>_<場面>_<回>.csv（OUT の既定は bench/results/<今日の日付>）。
#  同じ名前のファイルがあれば止まる（上書きしない）。撮り終えたら Ctrl+C。
#  集計と判定: python3 bench/px45_compare.py "${OUT}"
#  環境変数: POLICY（方策の ONNX。既定 /ros2_ws/work/policies/policy_v2_s1.onnx）、OUT
#  ほかの launch_px.sh の変数（PROVIDER など）はそのまま渡る。手順は docs/px45_stage5_todo.md。
# ============================================================
set -euo pipefail
cd "$(dirname "$0")/.."

if [[ $# -ne 3 ]]; then
  sed -n '5,13p' "$0"
  exit 2
fi
SETTING="$1" SCENE="$2" RUN="$3"
POLICY="${POLICY:-/ros2_ws/work/policies/policy_v2_s1.onnx}"
OUT="${OUT:-bench/results/$(date +%Y-%m-%d)}"
CSV="${OUT}/${SETTING}_${SCENE}_${RUN}.csv"

case "${SETTING}" in
  live) ENV=(PREDICT=false) ;;
  fin) ENV=() ;;
  rl0) ENV=(POLICY="${POLICY}" POLICY_SCALE=0) ;;
  rl03) ENV=(POLICY="${POLICY}" POLICY_SCALE=0.3) ;;
  rl05) ENV=(POLICY="${POLICY}" POLICY_SCALE=0.5) ;;
  rl) ENV=(POLICY="${POLICY}" POLICY_SCALE=1.0) ;;
  *)
    echo "ERROR: 設定 '${SETTING}' は live / fin / rl0 / rl03 / rl05 / rl のどれか" >&2
    exit 2
    ;;
esac
if [[ ! "${SCENE}${RUN}" =~ ^[a-z0-9]+$ ]]; then
  echo "ERROR: 場面と回は英小文字と数字だけ（例: s1 a）" >&2
  exit 2
fi
if [[ "${SETTING}" == rl* && ! -f "${POLICY}" ]]; then
  echo "ERROR: 方策が無い: ${POLICY}" >&2
  exit 2
fi
mkdir -p "${OUT}"
if [[ -e "${CSV}" ]]; then
  echo "ERROR: もうある: ${CSV}（消すか、回を変える）" >&2
  exit 2
fi

echo "== ${CSV}"
echo "== env: ${ENV[*]:-(なし)} TIMING_CSV=${CSV}"
[[ "${CSV}" == /* ]] || CSV="$(pwd)/${CSV}"   # px2 は launch の場所と違う所で動くので絶対パスにする
env "${ENV[@]}" TIMING_CSV="${CSV}" ./launch_px.sh

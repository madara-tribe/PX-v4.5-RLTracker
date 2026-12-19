#!/usr/bin/env bash
# ============================================================
#  px45_session.sh — PX4.5 の段階 5 の記録をまとめて撮る（コンテナの中、/ros2_ws/work で）
#
#    ./bench/px45_session.sh "<設定…>" "<場面…>" "<回…>"
#    例（5-3 の 27 本）: ./bench/px45_session.sh "live fin rl" "s1 s2 s3" "a b c"
#
#  回 → 場面 → 設定 の順に 1 本ずつ bench/px45_record.sh を呼ぶ（同じ場面・回の 3 つの制御を続けて撮る）。
#  1 本ごとに Enter で開始、撮り終えたら Ctrl+C（launch だけが止まり、次の 1 本に進む）。
#  開始の前に s を打つとその 1 本を飛ばし、q で終わる。もうある記録は飛ばすので、やり直しても続きから撮れる。
#  OUT、POLICY などの環境変数は px45_record.sh と同じ。
# ============================================================
set -uo pipefail
cd "$(dirname "$0")/.."

if [[ $# -ne 3 ]]; then
  sed -n '4,12p' "$0"
  exit 2
fi
read -r -a SETTINGS <<<"$1"
read -r -a SCENES <<<"$2"
read -r -a RUNS <<<"$3"
export OUT="${OUT:-bench/results/$(date +%Y-%m-%d)}"

# Ctrl+C で止まるのは launch だけにする（この for の繰り返しは続ける）
trap ':' INT

total=$((${#SETTINGS[@]} * ${#SCENES[@]} * ${#RUNS[@]}))
n=0
for run in "${RUNS[@]}"; do
  for scene in "${SCENES[@]}"; do
    for setting in "${SETTINGS[@]}"; do
      n=$((n + 1))
      csv="${OUT}/${setting}_${scene}_${run}.csv"
      if [[ -e "${csv}" ]]; then
        echo "[${n}/${total}] もうある: ${csv}（飛ばす）"
        continue
      fi
      echo
      echo "[${n}/${total}] ${setting} ${scene} ${run} — 準備ができたら Enter（s = 飛ばす、q = 終わる）"
      read -r ans || exit 0
      case "${ans}" in
        q) exit 0 ;;
        s) continue ;;
      esac
      ./bench/px45_record.sh "${setting}" "${scene}" "${run}"
      if [[ -s "${csv}" ]]; then
        echo "[${n}/${total}] 書いた: ${csv}（$(($(wc -l <"${csv}") - 1)) 行）"
      else
        echo "[${n}/${total}] 記録が無い: ${csv}（撮り直すときは、もう一度このコマンドを実行する）"
      fi
    done
  done
done
echo
echo "集計: python3 bench/px45_compare.py ${OUT}"

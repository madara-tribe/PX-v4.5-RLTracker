#!/usr/bin/env bash
# カメラの内部パラメータを作り直す(Jetson 本体で実行)。旧 camera_calib_kit/run.sh
#   1. チェッカーボードを撮る(画面の四隅・中央・斜め・近く/遠くで 15〜20 枚)
#   2. calib_result.yaml を作り、SeamlessTrack/src/px2/weights/calib_result_ir.yaml に置き換える
# --cols/--rows は内側のコーナーの数(10×7 マスなら 9×6)。--auto を外すと s キーで手動保存。
# IR でコントラストが出にくいときは --gray-only を試す。2026-11-30 の結果: fx=fy 約 1157(横の画角 約 79°)
set -euo pipefail
cd "$(dirname "$0")"
DEV="${DEV:-/dev/video/pir_camera}"
python3 capture_calib_images.py --device "$DEV" --cols 9 --rows 6 --square-size-mm 25 \
  --out captures_ir --auto --auto-interval 2.0
# --model stable: fx=fy、接線歪み 0、k3=0(今の weights/calib_result_ir.yaml はこれで作った。2026-11-30)
python3 run_camera_calibration.py --images captures_ir --glob '*.png,*.jpg' \
  --cols 9 --rows 6 --square-size-mm 25 --model stable --out calib_result.yaml
echo "確かめてから: cp calib_result.yaml ../SeamlessTrack/src/px2/weights/calib_result_ir.yaml"

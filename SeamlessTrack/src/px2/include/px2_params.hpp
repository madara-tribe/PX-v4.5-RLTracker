#pragma once
// ============================================================
//  px2_params.hpp — px2 のパラメータ（launch → px2）
//
//  既定値は「launch_px.sh を何も付けずに起動したとき」の値にそろえてある（PX4.4 の既定 =
//  予測つき PD、可動範囲 横 30〜150°・縦 50〜130°）。launch ファイル（px3_system_launch.py）の
//  既定も同じ値で、CI（ci_checks/）が 3 か所の一致を確かめる。
//  PREDICT=false（PD だけ）にするときは launch_px.sh が KD・死帯・SERVO_LAG_MS を上書きする。
//  値の意味は README の「変数」の表と docs/CONVENTIONS.md。
// ============================================================

#include <string>

#include "control/tracking_controller.hpp"
#include "rclcpp/rclcpp.hpp"
#include "yolo_inference.h"

namespace px2 {

struct Px2Params {
  // カメラ
  std::string device_path;
  int active_width = 1920;
  int active_height = 1080;
  double active_fps = 30.0;
  int capture_buffer_size = 2; // カメラ側に溜めるフレーム数（1 だとこのカメラは fps が半分になる）
  // カメラは常に別スレッド（vision::LatestFrameGrabber）で読み続け、最新の 1 枚だけを使う

  // ファイル（空なら share/px2/weights/ と /tmp/px2_frames）
  std::string model_path;
  std::string calib_path;
  std::string save_dir;
  bool save_frames = false;
  std::string timing_csv; // 空なら書かない

  // 検出
  double conf_threshold = 0.25;
  OrtBackendOptions backend;

  // 撮影時の指令角を履歴から引くときの遅れ（ms）
  double servo_lag_ms = 167.0;
  // 横の目標: true = 校正の主点（光軸）、false = 画像の中心
  bool yaw_target_principal = true;

  // px3 に渡すだけの値（px3ParameterOverrides）
  std::string serial_port;
  int baudrate = 115200;
  int pir_pin = 2;

  // 制御（予測、死帯、PD、可動範囲、見失い）
  control::TrackingParams tracking;

  // RL の方策（残差型。PX4.5）。policy_path が空なら使わない（PD / 予測つき PD だけ）
  //   policy_path  : python -m pxrl export で書き出した ONNX
  //   policy_scale : 補正の倍率（0〜1）。実機では 0.3 → 0.5 → 1.0 と上げる（RL-Todo 5-2）。1.0
  //   が学習どおり 使うときは、起動のときに ONNX
  //   のメタデータと上の制御の値を比べ、違えば起動を止める
  //   （policy/policy_contract.hpp。PREDICT=false、KD 0.3、DEAD_ZONE 1.0 など）
  std::string policy_path;
  double policy_scale = 0.3;
};

// declare_parameter と値の検証。おかしな値なら std::invalid_argument を投げる。
// 読んだ値の一覧を起動ログに出す。
Px2Params loadParams(rclcpp::Node& node);

} // namespace px2

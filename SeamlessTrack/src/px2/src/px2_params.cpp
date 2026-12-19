// ============================================================
//  px2_params.cpp — px2 のパラメータの宣言・検証・起動ログ
//  既定値の決まりは px2_params.hpp の先頭。
// ============================================================
#include "px2_params.hpp"

#include <ament_index_cpp/get_package_share_directory.hpp>

#include <filesystem>
#include <stdexcept>

namespace px2 {
namespace {
// model_path / calib_path が空のときに使う、share/px2/ からの相対パス
constexpr const char* kModelRelPath = "weights/yolo11.onnx";
constexpr const char* kCalibRelPath = "weights/calib_result_ir.yaml";
constexpr const char* kDefaultSaveDir = "/tmp/px2_frames";
} // namespace

Px2Params loadParams(rclcpp::Node& node) {
  Px2Params p;
  const auto log = node.get_logger();

  // -------------------- カメラ --------------------
  p.device_path = node.declare_parameter<std::string>("device_path", "/dev/video/pir_camera");
  p.active_width = node.declare_parameter<int>("active_width", 1920);
  p.active_height = node.declare_parameter<int>("active_height", 1080);
  p.active_fps = node.declare_parameter<double>("active_fps", 30.0);
  p.capture_buffer_size = node.declare_parameter<int>("capture_buffer_size", 2);

  // -------------------- ファイル --------------------
  p.model_path = node.declare_parameter<std::string>("model_path", "");
  p.calib_path = node.declare_parameter<std::string>("calib_path", "");
  p.save_dir = node.declare_parameter<std::string>("save_dir", "");
  if (p.model_path.empty() || p.calib_path.empty()) {
    const std::filesystem::path share = ament_index_cpp::get_package_share_directory("px2");
    if (p.model_path.empty())
      p.model_path = (share / kModelRelPath).string();
    if (p.calib_path.empty())
      p.calib_path = (share / kCalibRelPath).string();
  }
  if (p.save_dir.empty())
    p.save_dir = kDefaultSaveDir;
  RCLCPP_INFO(log, "px2: model=%s", p.model_path.c_str());
  RCLCPP_INFO(log, "px2: calib=%s", p.calib_path.c_str());

  p.tracking.lost_timeout_s = node.declare_parameter<double>("lost_timeout_s", 1.0);
  if (p.tracking.lost_timeout_s <= 0.0)
    throw std::invalid_argument("lost_timeout_s must be > 0");
  p.save_frames = node.declare_parameter<bool>("save_frames", false);
  p.conf_threshold = node.declare_parameter<double>("conf_threshold", 0.25);

  // -------------------- 推論デバイス --------------------
  //   "trt"（TensorRT 直接）| "tensorrt" | "cuda" | "cpu"。使えなければ自動で CPU などに切り替える
  p.backend.provider = node.declare_parameter<std::string>("ort_provider", "trt");
  p.backend.trt_fp16 = node.declare_parameter<bool>("trt_fp16", true);
  p.backend.trt_cache_dir =
      node.declare_parameter<std::string>("trt_cache_dir", "/tmp/px_trt_cache");
  p.backend.trt_engine = node.declare_parameter<std::string>("trt_engine", "");

  // 計測 CSV（空なら書かない）。例: /ros2_ws/work/bench/results/xxx/live_cpu.csv
  p.timing_csv = node.declare_parameter<std::string>("timing_csv", "");

  // -------------------- 可動範囲と中心（launch_px.sh の値。docs/CONVENTIONS.md）
  // --------------------
  control::AxisLimits& lx = p.tracking.limits[control::kYaw];
  control::AxisLimits& ly = p.tracking.limits[control::kPitch];
  lx.max_deg = node.declare_parameter<double>("xmax", 150.0);
  lx.min_deg = node.declare_parameter<double>("xmin", 30.0);
  ly.max_deg = node.declare_parameter<double>("ymax", 130.0);
  ly.min_deg = node.declare_parameter<double>("ymin", 50.0);
  lx.center_deg = node.declare_parameter<double>("x_center_deg", 90.0);
  ly.center_deg = node.declare_parameter<double>("y_center_deg", 90.0);

  // 撮影 → サーボが動くまで。カメラ 140 + シリアル 2 + PWM 半周期 10 + 応答 5 + 10 = 167 ms
  p.servo_lag_ms = node.declare_parameter<double>("servo_lag_ms", 167.0);
  if (p.servo_lag_ms < 0.0)
    throw std::invalid_argument("servo_lag_ms must be >= 0");

  // -------------------- px3 に渡すだけの値 --------------------
  p.serial_port = node.declare_parameter<std::string>("serial_port", "/dev/ttyACM0");
  p.baudrate = node.declare_parameter<int>("baudrate", 115200);
  p.pir_pin = node.declare_parameter<int>("pir_pin", 2);

  // -------------------- PD --------------------
  //   max_step_deg : 1 フレームで動かす最大量（度）
  //   kp_*         : 毎フレーム足し込むので、効き方は fps に比例する。30 fps では 0.15
  //                  （15 fps のときの 0.3 と同じ効き。0.3 のままだと左右に揺れる）
  //   kd_*         : 「1 フレームあたりの誤差の変化」に掛ける（dt では割らない）。
  //                  既定は予測つき PD の 0.10。PD だけ（PREDICT=false）は 0.3
  //   dead_zone_*  : 死帯（度）。既定は予測つき PD の 1.2。PD だけは 1.0。整数の指令のうちは 1.0
  //   未満にしない
  p.tracking.max_step_deg = node.declare_parameter<double>("max_step_deg", 3.0);
  p.tracking.kp[control::kYaw] = node.declare_parameter<double>("kp_yaw", 0.15);
  p.tracking.kd[control::kYaw] = node.declare_parameter<double>("kd_yaw", 0.10);
  p.tracking.kp[control::kPitch] = node.declare_parameter<double>("kp_pitch", 0.15);
  p.tracking.kd[control::kPitch] = node.declare_parameter<double>("kd_pitch", 0.10);
  p.tracking.dead_zone_deg[control::kYaw] =
      node.declare_parameter<double>("dead_zone_yaw_deg", 1.2);
  p.tracking.dead_zone_deg[control::kPitch] =
      node.declare_parameter<double>("dead_zone_pitch_deg", 1.2);
  if (p.tracking.dead_zone_deg[0] < 0.0 || p.tracking.dead_zone_deg[1] < 0.0)
    throw std::invalid_argument("dead_zone_*_deg must be >= 0");

  // -------------------- 横の目標 --------------------
  //   yaw_target : "principal"（既定。校正の主点 cx = 光軸）または "image"（画像の中心。旧の動き）
  {
    const std::string yaw_target = node.declare_parameter<std::string>("yaw_target", "principal");
    if (yaw_target != "principal" && yaw_target != "image") {
      throw std::invalid_argument("yaw_target must be 'principal' or 'image': " + yaw_target);
    }
    p.yaw_target_principal = (yaw_target == "principal");
  }

  // -------------------- 予測つき PD（docs/predictive_pd.md） --------------------
  //   predict_enable : true で有効（PX4.4 の既定）。false で PD だけ
  //   predict_lead_s : 先読みの時間（秒）
  //   predict_pitch  : 縦の軸にも先読みを足すか（既定 false = 横だけ。縦は呼吸などの枠の
  //                    上下の揺れを速度と見なして揺れた）
  //   有効にするときは servo_lag_ms も合わせること（撮影時の指令角を正しく引くため）
  p.tracking.predict_enable = node.declare_parameter<bool>("predict_enable", true);
  control::PredictiveParams& pp = p.tracking.predict;
  pp.lead_s = node.declare_parameter<double>("predict_lead_s", 0.12);
  pp.yaw = true;
  pp.pitch = node.declare_parameter<bool>("predict_pitch", false);
  pp.accel_sigma = node.declare_parameter<double>("predict_accel_sigma", 150.0);
  pp.meas_sigma = node.declare_parameter<double>("predict_meas_sigma", 0.6);
  pp.max_offset_deg = node.declare_parameter<double>("predict_max_offset_deg", 10.0);
  pp.reset_after_s = node.declare_parameter<double>("predict_reset_after_s", 0.3);
  // -------------------- RL の方策（PX4.5。docs/px45_setup.md） --------------------
  //   policy_path  : 方策の ONNX（空なら使わない）
  //   policy_scale : 補正の倍率 0〜1（既定 0.3。実機では 0.3 → 0.5 → 1.0 と上げる）
  p.policy_path = node.declare_parameter<std::string>("policy_path", "");
  p.policy_scale = node.declare_parameter<double>("policy_scale", 0.3);
  if (p.policy_scale < 0.0 || p.policy_scale > 1.0)
    throw std::invalid_argument("policy_scale must be in [0, 1]");
  if (!p.policy_path.empty() && !std::filesystem::exists(p.policy_path))
    throw std::invalid_argument("policy_path not found: " + p.policy_path);

  if (p.tracking.predict_enable && p.servo_lag_ms <= 0.0) {
    RCLCPP_WARN(
        log, "px2: predict_enable=true but servo_lag_ms=0. The captured servo angle is looked up "
             "without the camera/servo delay, so the predicted offset will be biased. "
             "Set SERVO_LAG_MS (launch_px.sh uses 167 ms; see docs/predictive_pd.md).");
  }
  return p;
}

} // namespace px2

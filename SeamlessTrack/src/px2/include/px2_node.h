#pragma once
// ============================================================
//  px2_node.h — px2 ノード（YOLO の検出 + 予測つき PD の制御。ONNX Runtime / TensorRT
//  の両方で動く）
//
//  WATCH       : PIR の起動要求（/px_wakeup）を待つ。フレームは展開しない
//  DETECT_TRACK: 1 周期 = フレームを受け取る → YOLO で検出 → [RL の方策で補正] →
//                制御（予測・死帯・PD・見失い）→ /inference に指令角を送る → ログと CSV
//
//  部品（どれも ROS に依存しない）:
//    vision/detection.hpp          YOLO の検出と区間ごとの時刻
//    vision/axis_error.hpp         枠の中心 → 横と縦の誤差（度）
//    control/tracking_controller.hpp 1 フレーム分の制御
//    control/residual_obs.hpp      RL の方策の観測（PX4.5）
//    policy/residual_policy.hpp    RL の方策の ONNX を動かす（PX4.5。policy_path が空なら使わない）
//    policy/policy_contract.hpp    方策のメタデータと px2 の設定の照合（起動のとき）
//    control/command_history.hpp   指令角の履歴（撮影時の指令角を引く）
//    control/frame_clock.hpp       1 周期の時刻と CSV の時間の列の基準
//    io/timing_csv.hpp             計測 CSV の列と書き出し
//    io/frame_saver.hpp            検出したフレームの保存
//  パラメータは px2_params.hpp。
// ============================================================

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>

#include "custom_msgs/msg/abs_result.hpp"
#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/bool.hpp"

#include "control/command_history.hpp"
#include "control/frame_clock.hpp"
#include "control/residual_obs.hpp"
#include "control/tracking_controller.hpp"
#include "io/timing_csv.hpp"
#include "policy/residual_policy.hpp"
#include "px2_params.hpp"
#include "vision/camera_calibration.hpp"
#include "vision/detection.hpp"
#include "vision/latest_frame_grabber.hpp"
#include "yolo_inference.h"

namespace px2 {

class Px2Node : public rclcpp::Node {
public:
  Px2Node();
  ~Px2Node() override {
    // 処理スレッドを先に止める（読み取りスレッドの結果を待っているため）。そのあと読み取りを止める
    if (pipeline_thread_.joinable())
      pipeline_thread_.join();
    grabber_.stop();
  }

  // 同じプロセスに同居する px3 に渡すパラメータ。
  // px3 は use_global_arguments(false) で作るので、launch の値は px3 に直接は届かない。
  // launch → px2 → （この関数）→ px3 の順で渡す。
  std::vector<rclcpp::Parameter> px3ParameterOverrides() const;

private:
  enum class Mode { WATCH, DETECT_TRACK };

  // ===== 設定 =====
  Px2Params prm_;

  // ===== 制御 =====
  control::TrackingController tracker_;
  control::CommandHistory cmd_history_; // 送った指令角の履歴（撮影時の指令角を引く）

  // ===== RL の方策（PX4.5。policy_path が空なら両方 nullptr）=====
  std::unique_ptr<policy::ResidualPolicy> policy_;
  std::unique_ptr<control::ResidualObsBuilder> obs_builder_;

  // ===== ROS の入出力 =====
  rclcpp::TimerBase::SharedPtr timer_;
  rclcpp::Publisher<custom_msgs::msg::AbsResult>::SharedPtr pub_abs_;
  rclcpp::Subscription<std_msgs::msg::Bool>::SharedPtr px3_ready_sub_;
  rclcpp::Publisher<std_msgs::msg::Bool>::SharedPtr wakeup_pub_;
  rclcpp::Subscription<std_msgs::msg::Bool>::SharedPtr wakeup_sub_;
  std::atomic<bool> wakeup_requested_{false};
  std::atomic<bool> px3_ready_{false};

  // ===== カメラ・校正・モデル =====
  cv::VideoCapture cap_;
  vision::LatestFrameGrabber grabber_;
  uint64_t grab_seq_ = 0; // 最後に受け取ったフレームの通し番号
  vision::CameraCalib calib_;
  double yaw_target_x_ = 0.0; // 横の目標の x（px）。yaw_target に従う
  std::unique_ptr<YoloDetect> yolo_;
  bool provider_fell_back_ = false; // GPU を要求したのに CPU で動いている

  // ===== 流れ =====
  bool started_ = false;
  std::thread pipeline_thread_;
  Mode mode_{Mode::WATCH};
  bool first_detect_frame_ = true; // DETECT に入った最初のフレーム（CSV の first_frame）
  int session_id_ = 0;             // DETECT に入るたびに 1 増える（CSV の session_id）

  // ===== 計測 CSV =====
  io::TimingCsvWriter csv_;
  std::chrono::steady_clock::time_point csv_t0_;

  // ===== 処理 =====
  void callbackInference();
  void runPipelineLoop();
  void enterWatchMode();
  void enterDetectTrackMode();
  void publishWakeup(bool on);
  void publishCommand(const std::array<double, 2>& cmd_deg);
  // 次のフレームを受け取る。戻り値 false = カメラが読めなくなった（ループを抜ける）。
  // got=false は「まだ新しいフレームが無い」（WATCH 中、またはタイムアウト）。
  bool nextFrame(cv::Mat& frame, std::chrono::steady_clock::time_point& t_capture, bool& got);
  // 検出の結果と撮影時刻から、制御への 1 フレーム分の入力を作る
  control::TrackingInput makeTrackingInput(const vision::Detection& det,
                                           std::chrono::steady_clock::time_point t_capture);
  // 方策を 1 周期動かし、補正を in.residual_deg に入れる（制御の前に呼ぶ）。
  // 行動（倍率の前）を action に、推論の時間（ms）を戻り値で返す
  double applyPolicy(const vision::Detection& det, const control::FrameClock& clk,
                     control::TrackingInput& in, std::array<double, 2>& action);
  void loadPolicy();
  io::FrameRecord makeRecord(int frame_id, bool first_frame, const control::FrameClock& clk,
                             const vision::Detection& det, const control::TrackingInput& in,
                             const control::TrackingOutput& out, double since_det_s,
                             double policy_ms, const std::array<double, 2>& action,
                             std::chrono::steady_clock::time_point tp4) const;
};

} // namespace px2

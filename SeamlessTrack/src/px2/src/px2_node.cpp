// ============================================================
//  px2_node.cpp — px2 ノードの実装
//
//  1 周期の流れ（runPipelineLoop）。番号は docs の「遅れの対応表」の ①〜⑦:
//    ③④ nextFrame()          フレームを受け取る
//    ①②  WATCH               起動要求が来たら enterDetectTrackMode()
//    ⑤  vision::detect()      YOLO で検出（一番大きい枠）
//    ⑤  makeTrackingInput()   枠 → 誤差（度）、撮影時の指令角
//    ⑤' applyPolicy()         RL の方策の補正（PX4.5。policy_path を指定したときだけ）
//    ⑥  tracker_.step()       予測、死帯、PD、見失い（control/tracking_controller.hpp）
//    ⑦  publishCommand()      /inference に指令角を送る（px3 がサーボへ）
//        ログ、CSV（io/timing_csv.hpp）
// ============================================================
#include "px2_node.h"

#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string>

#include "io/frame_saver.hpp"
#include "vision/axis_error.hpp"
#include "vision/capture_settings.hpp"

using namespace std::chrono_literals;

namespace px2 {

namespace {
using Clock = std::chrono::steady_clock;
using Ms = std::chrono::duration<double, std::milli>;
} // namespace

Px2Node::Px2Node() : Node("px2"), prm_(loadParams(*this)), tracker_(prm_.tracking) {
  // 指令角の履歴の最初の 1 件（px3 が起動時に送る中心角。px3 と同じく四捨五入した値）
  cmd_history_.push(Clock::now(), std::round(tracker_.cmdDeg(control::kYaw)),
                    std::round(tracker_.cmdDeg(control::kPitch)));

  if (prm_.save_frames) {
    std::filesystem::create_directories(prm_.save_dir);
    RCLCPP_INFO(get_logger(), "px2: detected frames are saved to %s", prm_.save_dir.c_str());
  }
  if (!prm_.timing_csv.empty()) {
    csv_.open(prm_.timing_csv); // 開けなければ例外
    csv_t0_ = Clock::now();
    RCLCPP_INFO(get_logger(), "px2: timing CSV -> %s", prm_.timing_csv.c_str());
  }

  // -------------------- publishers / subscribers --------------------
  {
    rclcpp::QoS qos(rclcpp::KeepLast(1));
    qos.reliable().durability_volatile();
    pub_abs_ = create_publisher<custom_msgs::msg::AbsResult>("inference", qos);
  }
  {
    // /px_wakeup: transient_local — watch_node が先に起動済みでも受信できる
    auto qos = rclcpp::QoS(rclcpp::KeepLast(1)).reliable().transient_local();
    wakeup_pub_ = create_publisher<std_msgs::msg::Bool>("px_wakeup", qos);
    wakeup_sub_ = create_subscription<std_msgs::msg::Bool>(
        "px_wakeup", qos, [this](const std_msgs::msg::Bool::SharedPtr msg) {
          if (msg->data)
            wakeup_requested_.store(true);
        });
    publishWakeup(false);
  }
  {
    auto ready_qos = rclcpp::QoS(rclcpp::KeepLast(1)).reliable().transient_local();
    px3_ready_sub_ = create_subscription<std_msgs::msg::Bool>(
        "px3_ready", ready_qos, [this](const std_msgs::msg::Bool::SharedPtr msg) {
          if (msg->data) {
            px3_ready_ = true;
            RCLCPP_INFO(get_logger(), "px2: received px3_ready=True");
          }
        });
  }

  // -------------------- camera --------------------
  RCLCPP_INFO(get_logger(), "Opening camera at: %s", prm_.device_path.c_str());
  cap_.open(prm_.device_path, cv::CAP_V4L2);
  if (!cap_.isOpened()) {
    RCLCPP_ERROR(get_logger(), "Failed to open camera: %s", prm_.device_path.c_str());
    throw std::runtime_error("camera open failed");
  }
  vision::capture::applyCameraSettingsToCap(cap_, get_logger(), prm_.active_width,
                                            prm_.active_height, prm_.active_fps,
                                            prm_.capture_buffer_size);
  mode_ = Mode::WATCH;

  // -------------------- calibration + model --------------------
  if (vision::loadCalibrationFile(prm_.calib_path, prm_.active_width, prm_.active_height, calib_)) {
    yaw_target_x_ = vision::yawTargetX(calib_, prm_.active_width, prm_.yaw_target_principal);
    RCLCPP_INFO(get_logger(), "Loaded calibration: (calib %dx%d -> active %dx%d)", calib_.calib_w,
                calib_.calib_h, prm_.active_width, prm_.active_height);
    RCLCPP_INFO(get_logger(), "yaw_target=%s (target x = %.1f px, image center = %.1f px)",
                prm_.yaw_target_principal ? "principal" : "image", yaw_target_x_,
                prm_.active_width / 2.0);
    if (calib_.aspect_mismatch) {
      RCLCPP_WARN(get_logger(),
                  "Calibration aspect ratio (%dx%d) differs from capture (%dx%d): "
                  "pixel-to-angle conversion will be off. Recalibrate at the capture resolution.",
                  calib_.calib_w, calib_.calib_h, prm_.active_width, prm_.active_height);
    }
  } else {
    RCLCPP_ERROR(get_logger(), "Calibration not loaded: %s", prm_.calib_path.c_str());
    throw std::runtime_error("Calibration not loaded");
  }

  if (!std::filesystem::exists(prm_.model_path))
    throw std::runtime_error("model not found: " + prm_.model_path);
  yolo_ = std::make_unique<YoloDetect>(prm_.model_path, static_cast<float>(prm_.conf_threshold),
                                       prm_.backend);
  RCLCPP_INFO(get_logger(), "px2: inference provider = %s (requested %s)",
              yolo_->activeProvider().c_str(), prm_.backend.provider.c_str());
  // GPU を要求したのに CPU で動いている場合は、はっきり知らせる（CPU は 1 フレーム約 88 ms）
  provider_fell_back_ = (prm_.backend.provider != "cpu" && yolo_->activeProvider() == "cpu");
  if (provider_fell_back_) {
    RCLCPP_ERROR(get_logger(),
                 "px2: requested provider '%s' is NOT in use. Running on CPU (much slower). "
                 "Check the [yolo]/[trt] messages above (engine file, nvidia runtime, build).",
                 prm_.backend.provider.c_str());
  }
  const control::TrackingParams& tp = prm_.tracking;
  RCLCPP_INFO(get_logger(),
              "px2: control kp=(%.2f, %.2f) kd=(%.2f, %.2f) per-frame, max_step=%.1f deg, "
              "dead_zone=(%.1f, %.1f) deg, lost_timeout=%.2f s",
              tp.kp[control::kYaw], tp.kp[control::kPitch], tp.kd[control::kYaw],
              tp.kd[control::kPitch], tp.max_step_deg, tp.dead_zone_deg[control::kYaw],
              tp.dead_zone_deg[control::kPitch], tp.lost_timeout_s);
  RCLCPP_INFO(get_logger(), "px2: range x=[%.0f, %.0f] y=[%.0f, %.0f] deg, center=(%.0f, %.0f)",
              tp.limits[control::kYaw].min_deg, tp.limits[control::kYaw].max_deg,
              tp.limits[control::kPitch].min_deg, tp.limits[control::kPitch].max_deg,
              tp.limits[control::kYaw].center_deg, tp.limits[control::kPitch].center_deg);
  RCLCPP_INFO(get_logger(), "px2: predictive PD %s (lead=%.3f s, servo_lag=%.1f ms, pitch=%s)",
              tp.predict_enable ? "ENABLED" : "disabled", tp.predict.lead_s, prm_.servo_lag_ms,
              tp.predict.pitch ? "on" : "off");
  loadPolicy(); // 方策を使うなら読み、設定と合わなければここで止める

  // 処理スレッドは、エグゼキュータが回り始めてから 50 ms のタイマーで 1 回だけ起こす。
  // コンストラクタの中で起こさない理由: main() はこのあと px3 を作る。そこで例外が出ると、
  // このノードのデストラクタが処理スレッドを join で待ち続ける（スレッドは rclcpp::ok() の間
  // 回り、rclcpp::shutdown() はそのあとに呼ばれる）。
  timer_ = create_wall_timer(50ms, std::bind(&Px2Node::callbackInference, this));
}

std::vector<rclcpp::Parameter> Px2Node::px3ParameterOverrides() const {
  return {
      rclcpp::Parameter("serial_port", prm_.serial_port),
      rclcpp::Parameter("baudrate", prm_.baudrate),
      rclcpp::Parameter("x_center_deg", prm_.tracking.limits[control::kYaw].center_deg),
      rclcpp::Parameter("y_center_deg", prm_.tracking.limits[control::kPitch].center_deg),
      rclcpp::Parameter("pir_pin", prm_.pir_pin),
  };
}

void Px2Node::publishWakeup(bool on) {
  std_msgs::msg::Bool m;
  m.data = on;
  wakeup_pub_->publish(m);
}

// RL の方策を読む（policy_path が空なら何もしない）。ONNX のメタデータ（学習したときの土台の PD、
// 観測の並び、可動範囲、画像の大きさ）が px2 の設定と 1
// つでも違えば、理由をすべて出して起動を止める。
void Px2Node::loadPolicy() {
  if (prm_.policy_path.empty()) {
    RCLCPP_INFO(get_logger(), "px2: RL policy disabled (policy_path is empty)");
    return;
  }
  policy_ = std::make_unique<policy::ResidualPolicy>(prm_.policy_path);
  policy::DeployConfig dc;
  dc.tracking = prm_.tracking;
  dc.image_w = prm_.active_width;
  dc.image_h = prm_.active_height;
  dc.yaw_target_principal = prm_.yaw_target_principal;
  const std::vector<std::string> errs = policy::checkContract(policy_->metadata(), dc);
  if (!errs.empty()) {
    for (const auto& e : errs)
      RCLCPP_ERROR(get_logger(), "px2: policy mismatch: %s", e.c_str());
    RCLCPP_ERROR(get_logger(),
                 "px2: the policy was trained on PD with PREDICT=false KD=0.3 DEAD_ZONE=1.0 "
                 "(docs/px45_setup.md). Fix the settings above or use another policy.");
    throw std::runtime_error("policy does not match the px2 settings: " + prm_.policy_path);
  }
  const policy::PolicyInfo& info = policy_->info();
  obs_builder_ = std::make_unique<control::ResidualObsBuilder>(policy::obsConfig(info, dc));
  // 1 回空打ちして、最初のフレームで読み込みの時間がかからないようにする
  policy_->act(std::vector<float>(info.obs_dim, 0.0f));
  policy_->reset();
  RCLCPP_INFO(get_logger(),
              "px2: RL policy ENABLED %s (arch=%s, obs=%zu, residual_max=%.2f deg, scale=%.2f, "
              "first inference %.2f ms)",
              prm_.policy_path.c_str(), info.arch.c_str(), info.obs_dim, info.residual_max_deg,
              prm_.policy_scale, policy_->lastInferMs());
}

// WATCH に戻る。wakeup_requested_ を消して、次の PIR の検知を待つ。
void Px2Node::enterWatchMode() {
  mode_ = Mode::WATCH;
  grabber_.setDecode(false);      // WATCH 中は取り出すだけ（展開しない）
  wakeup_requested_.store(false); // 次の PIR の検知まで誤って起動しないように
  publishWakeup(false);
  RCLCPP_INFO(get_logger(), "px2: enter WATCH mode");
}

// DETECT_TRACK に入る。制御は「今の指令角」から再開する（中央に戻さない）。
void Px2Node::enterDetectTrackMode() {
  mode_ = Mode::DETECT_TRACK;
  ++session_id_;
  first_detect_frame_ = true;
  tracker_.enter(control::FrameClock::toSeconds(Clock::now())); // 見失いの判定はここから数える
  if (policy_) {
    // 方策は追跡ごとに最初から（観測の履歴と LSTM の状態を消す。シミュレーターと同じ）
    obs_builder_->reset();
    policy_->reset();
  }
  // 読み取りスレッドが cap_ を使っているので、ここでカメラの設定をし直さない。
  // WATCH 中も取り出し続けているので、古いフレームは溜まっていない。展開を始めるだけでよい。
  grabber_.setDecode(true);
  publishWakeup(true); // watch_node へ検知中を通知（wakeup_sent_ リセット防止）
  RCLCPP_INFO(get_logger(), "px2: enter DETECT+TRACK mode");
}

void Px2Node::publishCommand(const std::array<double, 2>& cmd_deg) {
  custom_msgs::msg::AbsResult m;
  m.x_angle = static_cast<float>(cmd_deg[control::kYaw]);
  m.y_angle = static_cast<float>(cmd_deg[control::kPitch]);
  RCLCPP_DEBUG(get_logger(), "px2: publishCommand X=%.2f Y=%.2f", m.x_angle, m.y_angle);
  pub_abs_->publish(m);
  // 送った指令を履歴に残す。px3 は四捨五入した整数をサーボに送るので、同じ値を入れる
  cmd_history_.push(Clock::now(), std::round(static_cast<double>(m.x_angle)),
                    std::round(static_cast<double>(m.y_angle)));
}

void Px2Node::callbackInference() {
  if (started_)
    return;
  started_ = true;
  timer_->cancel(); // 1 回起動すれば十分。以後 50 ms ごとに空振りさせない
  pipeline_thread_ = std::thread(&Px2Node::runPipelineLoop, this);
}

// 次のフレームを受け取る。読み取りスレッド（LatestFrameGrabber）が読み続けている最新の 1 枚を待つ。
// WATCH 中は展開しないので何も来ない。50 ms ごとに戻って、起動要求を確かめる。
bool Px2Node::nextFrame(cv::Mat& frame, Clock::time_point& t_capture, bool& got) {
  const auto timeout = (mode_ == Mode::WATCH) ? 50ms : 200ms;
  const auto r = grabber_.waitNext(frame, t_capture, grab_seq_, timeout);
  got = (r == vision::LatestFrameGrabber::Result::kFrame);
  return r != vision::LatestFrameGrabber::Result::kEnded;
}

control::TrackingInput Px2Node::makeTrackingInput(const vision::Detection& det,
                                                  Clock::time_point t_capture) {
  control::TrackingInput in;
  in.t_s = control::FrameClock::toSeconds(det.tp3); // 検出が終わった時刻
  in.detected = det.detected;
  // 撮影時の指令角: 指令の履歴を servo_lag_ms だけ前で引く（見つからなければ今の指令角）
  in.cap_deg = {tracker_.cmdDeg(control::kYaw), tracker_.cmdDeg(control::kPitch)};
  cmd_history_.at(t_capture - std::chrono::duration_cast<Clock::duration>(
                                  std::chrono::duration<double, std::milli>(prm_.servo_lag_ms)),
                  in.cap_deg[control::kYaw], in.cap_deg[control::kPitch]);
  if (det.detected) {
    const vision::AxisErrors e =
        vision::axisErrorsDeg(det.box, calib_, yaw_target_x_, prm_.active_height);
    in.err_deg = {e.yaw_deg, e.pitch_deg};
  }
  return in;
}

// 方策の観測は制御（tracker_.step）の前の状態で作る（control/residual_obs.hpp の先頭）。
// 補正は検出がないフレームでも計算する（LSTM
// の状態を毎フレーム進めるため。制御は検出なしでは使わない）。
double Px2Node::applyPolicy(const vision::Detection& det, const control::FrameClock& clk,
                            control::TrackingInput& in, std::array<double, 2>& action) {
  if (!policy_)
    return 0.0;
  control::ResidualObsInput oi;
  oi.detected = in.detected;
  oi.err_deg = in.err_deg;
  oi.cmd_deg = {tracker_.cmdDeg(control::kYaw), tracker_.cmdDeg(control::kPitch)};
  oi.pd_delta_deg = tracker_.previewPdDelta(in);
  if (det.detected)
    oi.box_wh_norm = {det.box.width / prm_.active_width, det.box.height / prm_.active_height};
  oi.since_det_s = in.t_s - tracker_.lastDetectionTimeS();
  oi.frame_age_s = std::chrono::duration<double>(det.tp0 - clk.t_capture).count();
  oi.loop_dt_s = clk.loop_s;
  action = policy_->act(obs_builder_->build(oi));
  const double k = policy_->info().residual_max_deg * prm_.policy_scale;
  in.residual_deg = {action[0] * k, action[1] * k};
  return policy_->lastInferMs();
}

io::FrameRecord Px2Node::makeRecord(int frame_id, bool first_frame, const control::FrameClock& clk,
                                    const vision::Detection& det, const control::TrackingInput& in,
                                    const control::TrackingOutput& out, double since_det_s,
                                    double policy_ms, const std::array<double, 2>& action,
                                    Clock::time_point tp4) const {
  io::FrameRecord r;
  r.time_s = std::chrono::duration<double>(tp4 - csv_t0_).count();
  r.frame_id = frame_id;
  r.provider = yolo_->activeProvider();
  r.fp16 = prm_.backend.trt_fp16;
  r.first_frame = first_frame;
  r.capture_ms = clk.captureMs();
  r.pre_ms = det.preMs();
  r.infer_ms = det.inferMs();
  r.post_ms = det.postMs();
  r.control_ms = Ms(tp4 - det.tp3).count();
  r.loop_ms = clk.loop_s * 1000.0;
  r.n_det = det.n_det;
  r.best_conf = det.best_conf;
  r.box_area = det.box.area();
  r.detected = det.detected;
  r.yaw_err_deg = in.err_deg[control::kYaw];
  r.pitch_err_deg = in.err_deg[control::kPitch];
  r.cmd_x_deg = out.cmd_deg[control::kYaw];
  r.cmd_y_deg = out.cmd_deg[control::kPitch];
  r.published = out.publish;
  r.session_id = session_id_;
  r.to_watch = out.lost;
  r.frame_age_ms = Ms(det.tp0 - clk.t_capture).count();
  r.servo_at_capture_x_deg = in.cap_deg[control::kYaw];
  r.servo_at_capture_y_deg = in.cap_deg[control::kPitch];
  if (det.detected) {
    r.target_abs_x_deg = in.cap_deg[control::kYaw] + in.err_deg[control::kYaw];
    r.target_abs_y_deg = in.cap_deg[control::kPitch] + in.err_deg[control::kPitch];
  }
  r.pred_off_x_deg = out.pred_off_deg[control::kYaw];
  r.pred_off_y_deg = out.pred_off_deg[control::kPitch];
  r.t_det_s = std::chrono::duration<double>(det.tp3 - csv_t0_).count();
  r.since_det_s = since_det_s;
  if (det.detected) {
    r.box_w_px = det.box.width;
    r.box_h_px = det.box.height;
  }
  r.residual_x_deg = in.residual_deg[control::kYaw];
  r.residual_y_deg = in.residual_deg[control::kPitch];
  r.policy_ms = policy_ms;
  r.action_x = action[0];
  r.action_y = action[1];
  return r;
}

// WATCH / DETECT_TRACK のステートマシン本体（処理スレッド）。
void Px2Node::runPipelineLoop() {
  RCLCPP_INFO(get_logger(), "[px2] pipeline start");

  int frame_id = 0;
  cv::Mat frame;
  control::FrameClock clk;
  grabber_.setDecode(false); // WATCH から始まる
  grabber_.start(&cap_);

  while (rclcpp::ok()) {
    // ③④ フレームを受け取る
    bool got = false;
    if (!nextFrame(frame, clk.t_capture, got))
      break;
    clk.markGot();

    // ①② WATCH: 起動要求を待つ。px3 の準備ができるまでは、起動要求を消さずに残しておく
    if (mode_ == Mode::WATCH) {
      if (px3_ready_.load() && wakeup_requested_.exchange(false)) {
        enterDetectTrackMode();
        continue;
      }
      if (got)
        ++frame_id;
      continue;
    }
    if (!got)
      continue; // まだ新しいフレームが無い

    // ===== DETECT_TRACK =====
    clk.beginLoop();
    const bool first_frame = first_detect_frame_;
    first_detect_frame_ = false; // DETECT に入った最初の 1 フレームだけ 1

    // ⑤ 検出 → 誤差と撮影時の指令角
    const vision::Detection det = vision::detect(*yolo_, frame);
    RCLCPP_DEBUG(get_logger(), "px2[debug]: n_det=%zu box=(x=%.1f,y=%.1f,w=%.1f,h=%.1f) -> %s",
                 det.n_det, det.box.x, det.box.y, det.box.width, det.box.height,
                 det.detected ? "detected" : "no detection");
    control::TrackingInput in = makeTrackingInput(det, clk.t_capture);
    const double since_det_s = in.t_s - tracker_.lastDetectionTimeS(); // 制御の前に（CSV と観測）

    // ⑤' RL の方策の補正（policy_path を指定したときだけ。無ければ補正 0 = 今までと同じ）
    std::array<double, 2> action{};
    const double policy_ms = applyPolicy(det, clk, in, action);

    // ⑥ 制御（予測、死帯、PD、見失い）
    const control::TrackingOutput out = tracker_.step(in);

    // ⑦ 送る
    if (out.publish)
      publishCommand(out.cmd_deg);
    if (det.detected && prm_.save_frames) {
      // 検出したフレームだけ保存する（1 フレーム 1 枚）
      const std::string path =
          io::saveDetectionImage(frame, det.box, prm_.save_dir, frame_id, "detect_");
      RCLCPP_DEBUG(get_logger(), "px2: saved image -> %s", path.c_str());
    }
    if (out.lost)
      enterWatchMode(); // 最後に検出してから lost_timeout_s 秒たった

    // ログ（1 秒に 1 回。毎フレームのログは DEBUG）
    RCLCPP_INFO_THROTTLE(get_logger(), *get_clock(), 1000,
                         "px2[timing] provider=%s pre=%.1fms infer=%.1fms post=%.1fms loop=%.1fms"
                         " age=%.1fms | det=%d err=(%.2f, %.2f)deg cmd=(%.1f, %.1f)deg"
                         " res=(%.2f, %.2f)deg policy=%.2fms",
                         yolo_->activeProvider().c_str(), det.preMs(), det.inferMs(), det.postMs(),
                         clk.loop_s * 1000.0, Ms(det.tp0 - clk.t_capture).count(),
                         det.detected ? 1 : 0, in.err_deg[control::kYaw],
                         in.err_deg[control::kPitch], out.cmd_deg[control::kYaw],
                         out.cmd_deg[control::kPitch], in.residual_deg[control::kYaw],
                         in.residual_deg[control::kPitch], policy_ms);
    if (provider_fell_back_) {
      RCLCPP_WARN_THROTTLE(get_logger(), *get_clock(), 10000,
                           "px2: running on CPU although '%s' was requested (much slower)",
                           prm_.backend.provider.c_str());
    }

    // 計測 CSV
    const auto tp4 = Clock::now();
    if (csv_.isOpen())
      csv_.write(makeRecord(frame_id, first_frame, clk, det, in, out, since_det_s, policy_ms,
                            action, tp4));
    clk.endIteration();
    ++frame_id;
  }
  csv_.flush();
}

} // namespace px2

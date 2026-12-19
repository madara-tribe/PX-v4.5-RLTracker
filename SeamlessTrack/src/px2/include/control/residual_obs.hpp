#pragma once
// ============================================================
//  residual_obs.hpp — RL の方策（残差型）に渡す観測を作る（ROS にも ONNX Runtime にも依存しない）
//
//  px-mujoco の pxrl/env.py の obs_spec() と ObsBuilder と同じ並び・同じ計算。
//  並び（history = H。LSTM は H = 1 で 14 個、MLP は H = 8 で 49 個）:
//    yaw_err_deg[t-0..H-1]/10、pitch_err_deg[t-0..H-1]/10、detected[t-0..H-1]、
//    cmd_x_step_int[t-1..H]/max_step、cmd_y_step_int[t-1..H]/max_step、
//    (cmd_x-center)/half_range、(cmd_y-center)/half_range、pd_delta_x/max_step、pd_delta_y/max_step、
//    box_w/image_w、box_h/image_h、time_since_detection_s/lost_timeout_s（2 で頭打ち）、
//    frame_age_s/0.1、loop_dt_s/0.1（loop_dt は 1 秒で頭打ち）
//  最後に全体を ±5 に収め、float にする。
//
//  値はすべて「制御（TrackingController::step）の前」の px2 の状態で作る（シミュレーターと同じ）:
//    cmd_deg      今の指令角（前のフレームまでの結果。小数）
//    pd_delta_deg PD がこのフレームで出そうとしている増分（±max_step に収めた値。死帯の中・
//                 検出なしは 0）= TrackingController::previewPdDelta()
//    since_det_s  このフレームの検出が終わった時刻 − 前に検出できたフレームの検出が終わった時刻
//                 （DETECT に入ってまだ検出が無ければ、DETECT に入った時刻から）
//  DETECT に入るたびに reset() する（方策の LSTM の状態も 0 に戻す。px2_node.cpp）。
//  Python との一致は tests/policy_replay.cpp で確かめる。
// ============================================================

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <stdexcept>
#include <string>
#include <vector>

namespace control {

inline constexpr double kObsClip = 5.0;
inline constexpr double kObsErrScale = 10.0;

// 観測の名前の並び（ONNX のメタデータ obs_spec と比べる）。pxrl/env.py の obs_spec() と同じ文字列
inline std::vector<std::string> residualObsSpec(int history) {
  std::vector<std::string> v;
  for (int i = 0; i < history; ++i)
    v.push_back("yaw_err_deg[t-" + std::to_string(i) + "]/10");
  for (int i = 0; i < history; ++i)
    v.push_back("pitch_err_deg[t-" + std::to_string(i) + "]/10");
  for (int i = 0; i < history; ++i)
    v.push_back("detected[t-" + std::to_string(i) + "]");
  for (int i = 1; i <= history; ++i)
    v.push_back("cmd_x_step_int[t-" + std::to_string(i) + "]/max_step");
  for (int i = 1; i <= history; ++i)
    v.push_back("cmd_y_step_int[t-" + std::to_string(i) + "]/max_step");
  for (const char* s :
       {"(cmd_x-center)/half_range", "(cmd_y-center)/half_range", "pd_delta_x/max_step",
        "pd_delta_y/max_step", "box_w/image_w", "box_h/image_h",
        "time_since_detection_s/lost_timeout_s", "frame_age_s/0.1", "loop_dt_s/0.1"})
    v.emplace_back(s);
  return v;
}

struct ResidualObsConfig {
  int history = 1;
  std::array<double, 2> center_deg{90.0, 90.0};
  std::array<double, 2> half_range_deg{60.0, 40.0}; // (max − min) / 2
  double lost_timeout_s = 1.0;
  double max_step_deg = 3.0;
};

// 1 フレーム分の入力（制御の前の値）
struct ResidualObsInput {
  bool detected = false;
  std::array<double, 2> err_deg{};      // 画像上の誤差（度）。検出なしは 0
  std::array<double, 2> cmd_deg{};      // 今の指令角（小数）
  std::array<double, 2> pd_delta_deg{}; // previewPdDelta()
  std::array<double, 2> box_wh_norm{}; // 枠の幅 / 画像の幅、高さ / 画像の高さ。検出なしは 0
  double since_det_s = 0.0;
  double frame_age_s = 0.0;
  double loop_dt_s = 0.0;
};

class ResidualObsBuilder {
public:
  explicit ResidualObsBuilder(const ResidualObsConfig& c = ResidualObsConfig()) : c_(c) {
    if (c_.history < 1)
      throw std::invalid_argument("ResidualObsBuilder: history must be >= 1");
    if (c_.half_range_deg[0] <= 0.0 || c_.half_range_deg[1] <= 0.0 || c_.lost_timeout_s <= 0.0 ||
        c_.max_step_deg <= 0.0)
      throw std::invalid_argument("ResidualObsBuilder: ranges, lost_timeout_s and max_step_deg "
                                  "must be > 0");
    reset();
  }

  const ResidualObsConfig& config() const {
    return c_;
  }
  std::size_t size() const {
    return static_cast<std::size_t>(5 * c_.history + 9);
  }

  void reset() {
    const std::size_t h = static_cast<std::size_t>(c_.history);
    err_.assign(h, {0.0, 0.0});
    det_.assign(h, 0.0);
    dcmd_.assign(h, {0.0, 0.0});
    has_last_ = false;
  }

  std::vector<float> build(const ResidualObsInput& in) {
    const std::array<double, 2> cmd_int{static_cast<double>(std::lround(in.cmd_deg[0])),
                                        static_cast<double>(std::lround(in.cmd_deg[1]))};
    if (has_last_)
      pushFront(dcmd_, {cmd_int[0] - last_cmd_int_[0], cmd_int[1] - last_cmd_int_[1]});
    last_cmd_int_ = cmd_int;
    has_last_ = true;
    pushFront(err_, in.err_deg);
    pushFront(det_, in.detected ? 1.0 : 0.0);

    const double ms = c_.max_step_deg;
    std::vector<double> v;
    v.reserve(size());
    for (const auto& e : err_)
      v.push_back(e[0] / kObsErrScale);
    for (const auto& e : err_)
      v.push_back(e[1] / kObsErrScale);
    for (double d : det_)
      v.push_back(d);
    for (const auto& d : dcmd_)
      v.push_back(d[0] / ms);
    for (const auto& d : dcmd_)
      v.push_back(d[1] / ms);
    for (int i = 0; i < 2; ++i)
      v.push_back((in.cmd_deg[i] - c_.center_deg[i]) / c_.half_range_deg[i]);
    v.push_back(in.pd_delta_deg[0] / ms);
    v.push_back(in.pd_delta_deg[1] / ms);
    v.push_back(in.box_wh_norm[0]);
    v.push_back(in.box_wh_norm[1]);
    v.push_back(std::min(in.since_det_s / c_.lost_timeout_s, 2.0));
    v.push_back(in.frame_age_s / 0.1);
    v.push_back(std::min(in.loop_dt_s, 1.0) / 0.1);

    std::vector<float> out(v.size());
    for (std::size_t i = 0; i < v.size(); ++i)
      out[i] = static_cast<float>(std::clamp(v[i], -kObsClip, kObsClip));
    return out;
  }

private:
  template <class T> static void pushFront(std::deque<T>& q, const T& x) {
    q.push_front(x);
    q.pop_back();
  }

  ResidualObsConfig c_;
  std::deque<std::array<double, 2>> err_;
  std::deque<double> det_;
  std::deque<std::array<double, 2>> dcmd_;
  std::array<double, 2> last_cmd_int_{};
  bool has_last_ = false;
};

} // namespace control

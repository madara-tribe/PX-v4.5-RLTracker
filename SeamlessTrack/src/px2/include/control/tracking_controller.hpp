#pragma once
// ============================================================
//  tracking_controller.hpp — 1 フレーム分の制御（ROS にも OpenCV にも依存しない）
//
//  px2 の処理スレッドが、検出のあと毎フレーム step() を 1 回呼ぶ。中身は次の順:
//    検出あり: 予測（有効なら誤差に先読みを足す）→ 軸ごとに死帯の判定 →
//              死帯の外は commit（PD で指令角を進める）、中は observe（誤差だけ覚える）→
//              どちらかの軸が動いたら送る
//    検出なし: 予測の見失い処理 → 最後の検出から lost_timeout_s 過ぎたら WATCH に戻る
//
//  シミュレーター（px-mujoco の pxsim/sim.py の制御の 1
//  ステップ）と同じ入出力・同じ順番にしてある。 RL の補正（residual_deg）も同じ規則で足す。
//  方策を使わないとき（PX4.4 と、PX4.5 の既定）は常に 0 で、そのときは以前の px2 と同じ動き。
//  実機の記録との一致は tests/tracking_replay.cpp、方策を使ったときの Python との一致は
//  tests/policy_replay.cpp で確かめる。
//  RL の観測（control/residual_obs.hpp）は step() の前の状態で作る: cmdDeg()、previewPdDelta()、
//  lastDetectionTimeS()。
// ============================================================

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

#include "control/axis_pd_controller.hpp"
#include "control/predictive_pd.hpp"

namespace control {

inline constexpr int kYaw = 0;   // 横（パン、サーボ X、D10）
inline constexpr int kPitch = 1; // 縦（チルト、サーボ Y、D9）

struct AxisLimits {
  double center_deg = 90.0;
  double min_deg = 0.0;
  double max_deg = 180.0;
};

struct TrackingParams {
  std::array<double, 2> kp{0.15, 0.15};
  std::array<double, 2> kd{0.3, 0.3};
  std::array<double, 2> dead_zone_deg{1.0, 1.0};
  std::array<AxisLimits, 2> limits{};
  double max_step_deg = 3.0;
  double lost_timeout_s = 1.0;
  bool predict_enable = false;
  PredictiveParams predict{};
  // 案 A: false = 誤差が死帯より小さい軸には RL の補正も足さない（px-mujoco の
  // control.residual_in_dead_zone と同じ）。補正が 0 なら動きに関係しない。
  bool residual_in_dead_zone = false;
};

// 1 フレーム分の入力。px2 が実機で知っている値だけ。
struct TrackingInput {
  double t_s = 0.0; // 検出が終わった時刻（秒）。予測と見失いの判定に使う
  bool detected = false;
  std::array<double, 2> err_deg{};      // 画像上の誤差（度）。予測を足す前
  std::array<double, 2> cap_deg{};      // 撮影時の指令角（CommandHistory から）
  std::array<double, 2> residual_deg{}; // RL の補正（度）。方策を使わないときは 0
};

struct TrackingOutput {
  std::array<double, 2> cmd_deg{}; // 今の指令角（絶対角、小数）
  std::array<double, 2> pred_off_deg{}; // 予測が誤差に足した補正（無効・検出なしは 0）
  std::array<double, 2> pd_delta_deg{}; // PD が出そうとした増分（死帯の中・検出なしは 0）
  bool publish = false;                 // /inference を送るか
  bool lost = false;                    // lost_timeout_s を超えた → WATCH に戻る
};

class TrackingController {
public:
  explicit TrackingController(const TrackingParams& p = TrackingParams())
      : p_(p), predictor_(p.predict) {
    if (p_.lost_timeout_s <= 0.0)
      throw std::invalid_argument("lost_timeout_s must be > 0");
    for (int i = 0; i < 2; ++i) {
      if (p_.dead_zone_deg[i] < 0.0)
        throw std::invalid_argument("dead_zone_*_deg must be >= 0");
      AxisPdController& a = axis_[i];
      a.Kp = p_.kp[i];
      a.Kd = p_.kd[i];
      a.max_step_deg = p_.max_step_deg;
      a.center_deg = p_.limits[i].center_deg;
      a.min_deg = p_.limits[i].min_deg;
      a.max_deg = p_.limits[i].max_deg;
      a.validate(i == kYaw ? "yaw_axis" : "pitch_axis");
      a.reset(0.0); // 起動時は中心（px3 も起動時に中心角を送る）
    }
  }

  const TrackingParams& params() const {
    return p_;
  }

  // 今の指令角（絶対角）。px2 が最後に送った値（または起動時の中心角）。
  double cmdDeg(int axis) const {
    return axis_[axis].servoDeg();
  }

  // RL の観測に使う: このフレームで PD が出そうとしている増分（±max_step
  // に収めた値）。状態は変えない。 検出なし・死帯の中は 0。pxsim/sim.py の _perceive() の
  // pd_delta_deg と同じ。 予測の補正は足さない（方策は予測なしの PD
  // の上で学習したので、方策を使うときは予測を切る）。
  std::array<double, 2> previewPdDelta(const TrackingInput& in) const {
    std::array<double, 2> d{};
    if (!in.detected)
      return d;
    for (int i = 0; i < 2; ++i) {
      if (std::abs(in.err_deg[i]) >= p_.dead_zone_deg[i]) {
        const AxisPdController& a = axis_[i];
        d[i] =
            std::clamp(a.pdDelta(in.err_deg[i], prev_detected_), -a.max_step_deg, a.max_step_deg);
      }
    }
    return d;
  }

  // 最後に検出できたフレームの検出が終わった時刻（秒）。DETECT に入ってまだ検出が無ければ enter()
  // の時刻
  double lastDetectionTimeS() const {
    return last_det_t_s_;
  }

  // DETECT に入るとき。WATCH の間もサーボは最後の向きのまま止まっているので、
  // 中央に戻さず今の指令角から再開する。見失いの判定は t_s から数える。
  void enter(double t_s) {
    for (auto& a : axis_)
      a.resetAtServoDeg(a.servoDeg());
    prev_detected_ = false;
    last_det_t_s_ = t_s;
    predictor_.reset(); // 前の追跡の速度の推定を持ち越さない
  }

  TrackingOutput step(const TrackingInput& in) {
    TrackingOutput out;
    if (in.detected) {
      last_det_t_s_ = in.t_s;
      // 直前のフレームで検出できていなければ、前フレームとの差が使えないので D 項を使わない
      const bool use_d = prev_detected_;

      // 予測つき PD: 人の絶対角（撮影時の指令角 + 誤差）から速度を推定し、先読みした分を
      // 誤差に足してから PD に渡す。死帯の判定、D 項、増分のどれも、足したあとの誤差を使う。
      std::array<double, 2> e = in.err_deg;
      if (p_.predict_enable) {
        const PredictiveOffset off = predictor_.update(in.t_s, in.cap_deg[kYaw], in.cap_deg[kPitch],
                                                       in.err_deg[kYaw], in.err_deg[kPitch]);
        out.pred_off_deg = {off.yaw_deg, off.pitch_deg};
        e[kYaw] += off.yaw_deg;
        e[kPitch] += off.pitch_deg;
      }

      bool out_of_dead = false;
      bool nudged = false;
      for (int i = 0; i < 2; ++i) {
        AxisPdController& a = axis_[i];
        const bool in_dead = std::abs(e[i]) < p_.dead_zone_deg[i];
        double r = in.residual_deg[i];
        if (in_dead && !p_.residual_in_dead_zone)
          r = 0.0;
        if (in_dead) {
          // 死帯の中: 動かさないが、誤差は覚えておく（死帯を出た瞬間に D 項が跳ねないように）
          a.observe(e[i]);
          if (r != 0.0) {
            const double before = a.servoDeg();
            nudged = nudged || (a.nudge(r) != before);
          }
        } else {
          out.pd_delta_deg[i] = a.pdDelta(e[i], use_d);
          a.commit(e[i], use_d, r);
          out_of_dead = true;
        }
      }
      out.publish = out_of_dead || nudged;
    } else {
      if (p_.predict_enable)
        predictor_.onMiss(in.t_s);
      // 最後に検出してから lost_timeout_s 秒たったら WATCH に戻る
      out.lost = (in.t_s - last_det_t_s_) >= p_.lost_timeout_s;
    }
    prev_detected_ = in.detected;
    out.cmd_deg = {cmdDeg(kYaw), cmdDeg(kPitch)};
    return out;
  }

private:
  TrackingParams p_;
  std::array<AxisPdController, 2> axis_{};
  PredictivePd predictor_;
  bool prev_detected_ = false;
  double last_det_t_s_ = 0.0;
};

} // namespace control

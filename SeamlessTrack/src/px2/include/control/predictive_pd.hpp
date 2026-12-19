#pragma once
// ============================================================
//  predictive_pd.hpp — 予測つき PD（人の動きを先読みして、誤差に足す補正を出す）
//
//  px-mujoco の pxrl/baselines.py の PredictivePD と同じ計算を C++ に移したもの。
//  tests/predictive_pd_parity.cpp が、Python の出力と同じ値になることを確かめる。
//
//  考え方:
//    人の「絶対角」 = フレームを撮った時刻の指令角 + 画像上の誤差。
//    この絶対角を等速度のカルマンフィルタ（軸ごと、状態 = [角度, 角速度]）に入れ、
//    推定した角速度 × lead_s（先読みの時間）を、誤差に足してから PD に渡す。
//    PD の式（Kp、Kd、死帯、max_step）は変えない。
//
//  使い方（px2 の 1 周期ごと）:
//    検出したフレーム : offset = predictor.update(t_s, cap, err)    → err + offset を PD に渡す
//    検出しないフレーム: predictor.onMiss(t_s)                       → 0.3 秒以上たてば初期化
//    DETECT に入るたび : predictor.reset()
//
//  注意:
//    ・cap（撮影時の指令角）は CommandHistory を servo_lag_ms だけ前にずらして引いた値。
//      servo_lag_ms が 0 のままだと、先読みの前提（絶対角）が遅れの分だけずれる。
//    ・t_s は単調増加する秒。px2 では「そのフレームの検出が終わった時刻」を使う
//      （シミュレーションの ctx["t"] と同じ）。
//    ・ROS にも OpenCV にも依存しない（単体でコンパイルしてテストできる）。
// ============================================================
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace control {

// 等速度のカルマンフィルタ（1 軸）。状態 x = [角度, 角速度]、共分散 P（2×2）。
class CvKalman {
public:
  CvKalman(double accel_sigma, double meas_sigma)
      : accel_sigma_(accel_sigma), meas_sigma_(meas_sigma), q_(accel_sigma * accel_sigma),
        r_(meas_sigma * meas_sigma) {}

  void step(double z, double dt) {
    if (!has_state_) {
      x_ = {z, 0.0};
      P_ = {r_, 0.0, 0.0, 100.0 * 100.0};
      n_ = 1;
      has_state_ = true;
      return;
    }
    // 予測: x = F x、P = F P Fᵀ + Q   （F = [[1, dt], [0, 1]]）
    const double x0 = x_[0] + dt * x_[1];
    const double x1 = x_[1];
    const double p00 = P_[0] + dt * (P_[2] + P_[1]) + dt * dt * P_[3];
    const double p01 = P_[1] + dt * P_[3];
    const double p10 = P_[2] + dt * P_[3];
    const double p11 = P_[3];
    const double dt2 = dt * dt;
    const double dt3 = dt2 * dt;
    const double dt4 = dt3 * dt;
    P_[0] = p00 + q_ * dt4 / 4.0;
    P_[1] = p01 + q_ * dt3 / 2.0;
    P_[2] = p10 + q_ * dt3 / 2.0;
    P_[3] = p11 + q_ * dt2;
    x_ = {x0, x1};
    // 更新: 測定は角度だけ（H = [1, 0]）
    const double s = P_[0] + r_;
    const double k0 = P_[0] / s;
    const double k1 = P_[2] / s;
    const double innov = z - x_[0];
    x_[0] += k0 * innov;
    x_[1] += k1 * innov;
    const double row0 = P_[0];
    const double row1 = P_[1];
    P_[0] -= k0 * row0;
    P_[1] -= k0 * row1;
    P_[2] -= k1 * row0;
    P_[3] -= k1 * row1;
    ++n_;
  }

  double velocity() const {
    return x_[1];
  }
  int count() const {
    return n_;
  }
  double accelSigma() const {
    return accel_sigma_;
  }
  double measSigma() const {
    return meas_sigma_;
  }

private:
  double accel_sigma_, meas_sigma_;
  double q_, r_;
  bool has_state_ = false;
  std::array<double, 2> x_{0.0, 0.0};
  std::array<double, 4> P_{0.0, 0.0, 0.0, 0.0}; // 行優先 [P00, P01, P10, P11]
  int n_ = 0;
};

struct PredictiveParams {
  double lead_s = 0.10; // 先読みの時間（秒）
  double accel_sigma = 150.0; // 人の加速度のばらつき（°/s²）。大きいほど測定を信じる
  double meas_sigma = 0.6;      // 誤差の測定のばらつき（°）
  double max_offset_deg = 10.0; // 補正の上限（°）
  double reset_after_s = 0.3;   // この時間、検出が無ければフィルタを初期化
  bool yaw = true;              // 軸ごとに有効 / 無効
  bool pitch = true;
};

struct PredictiveOffset {
  double yaw_deg = 0.0;
  double pitch_deg = 0.0;
};

class PredictivePd {
public:
  explicit PredictivePd(const PredictiveParams& p = PredictiveParams())
      : p_(p), kf_{CvKalman(p.accel_sigma, p.meas_sigma), CvKalman(p.accel_sigma, p.meas_sigma)} {
    if (p.lead_s < 0.0)
      throw std::invalid_argument("predict_lead_s must be >= 0");
    if (p.accel_sigma <= 0.0 || p.meas_sigma <= 0.0)
      throw std::invalid_argument("predict_accel_sigma / predict_meas_sigma must be > 0");
    if (p.max_offset_deg < 0.0)
      throw std::invalid_argument("predict_max_offset_deg must be >= 0");
    if (p.reset_after_s < 0.0)
      throw std::invalid_argument("predict_reset_after_s must be >= 0");
  }

  // DETECT に入るたびに呼ぶ。フィルタも時刻も初期化する。
  void reset() {
    kf_ = {CvKalman(p_.accel_sigma, p_.meas_sigma), CvKalman(p_.accel_sigma, p_.meas_sigma)};
    has_last_ = false;
  }

  // 検出できたフレーム。cap = 撮影時の指令角（絶対角）、err = 画像上の誤差（度）。
  // 戻り値を err に足してから PD に渡す。
  PredictiveOffset update(double t_s, double cap_yaw_deg, double cap_pitch_deg, double err_yaw_deg,
                          double err_pitch_deg) {
    const double dt = has_last_ ? std::max(t_s - t_last_, 1e-3) : 1.0 / 30.0;
    t_last_ = t_s;
    has_last_ = true;
    const double cap[2] = {cap_yaw_deg, cap_pitch_deg};
    const double err[2] = {err_yaw_deg, err_pitch_deg};
    const bool on[2] = {p_.yaw, p_.pitch};
    double off[2];
    for (int i = 0; i < 2; ++i) {
      kf_[i].step(cap[i] + err[i], dt); // 人の絶対角
      const double v = (kf_[i].count() >= 3 && on[i]) ? kf_[i].velocity() : 0.0;
      off[i] = std::clamp(v * p_.lead_s, -p_.max_offset_deg, p_.max_offset_deg);
    }
    return {off[0], off[1]};
  }

  // 検出できなかったフレーム。最後の検出から reset_after_s を超えたら初期化する。
  void onMiss(double t_s) {
    if (has_last_ && t_s - t_last_ > p_.reset_after_s)
      reset();
  }

  const PredictiveParams& params() const {
    return p_;
  }

private:
  PredictiveParams p_;
  std::array<CvKalman, 2> kf_;
  double t_last_ = 0.0;
  bool has_last_ = false;
};

} // namespace control

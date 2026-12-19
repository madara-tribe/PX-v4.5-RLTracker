#pragma once
// ============================================================
//  axis_error.hpp — 人の枠の中心 → 横と縦の誤差（度）
//
//  誤差 = 目標の点 − 枠の中心 を、校正で歪みを取ってから角度にしたもの。
//    横: + = 人が目標の点より左に写っている（指令角を増やす向き）
//    縦: + = 人が目標の点より上に写っている（指令角を増やす向き）
//  目標の点: 横は校正の主点（yaw_target=principal、既定）か画像の中心（image）、
//            縦は画像の高さの半分。決まりは docs/CONVENTIONS.md の 2 節。
//  ROS には依存しない（OpenCV の undistortPoints だけを使う）。
// ============================================================

#include <cmath>
#include <opencv2/calib3d.hpp>
#include <opencv2/core.hpp>
#include <vector>

#include "control/axis_pd_controller.hpp" // radToDeg
#include "vision/bbox_geometry.hpp"
#include "vision/camera_calibration.hpp"

namespace vision {

// 縦の目標: 画像の高さに対する割合
inline constexpr double kTargetYRatio = 0.5;

// 横の誤差（ラジアン）。pt_tgt = 目標の点、pt_meas = 枠の中心。
// 正 = 目標の点が枠の中心より右 = 人が目標の点より左に写っている。
inline double yawErrFromPixels(const cv::Point2f& pt_meas, const cv::Point2f& pt_tgt,
                               const cv::Mat& K, const cv::Mat& D) {
  std::vector<cv::Point2f> src{pt_meas, pt_tgt}, und;
  cv::undistortPoints(src, und, K, D, cv::noArray(), cv::noArray());
  const float dx = und[1].x - und[0].x;
  return std::atan2(dx, 1.0);
}

// 縦の誤差（ラジアン）。正 = 目標の点が枠の中心より下 = 人が目標の点より上に写っている。
inline double pitchErrFromPixels(const cv::Point2f& pt_meas, const cv::Point2f& pt_tgt,
                                 const cv::Mat& K, const cv::Mat& D) {
  std::vector<cv::Point2f> src{pt_meas, pt_tgt}, und;
  cv::undistortPoints(src, und, K, D, cv::noArray(), cv::noArray());
  const float dy = und[1].y - und[0].y;
  return std::atan2(dy, 1.0);
}

// 横の目標の x 座標（px、取り込みの大きさ）。校正の K は loadCalibrationFile で換算済み。
inline double yawTargetX(const CameraCalib& calib, int active_width, bool principal) {
  return principal ? calib.K.at<double>(0, 2) : active_width / 2.0;
}

struct AxisErrors {
  double yaw_deg = 0.0;
  double pitch_deg = 0.0;
};

// 枠の中心と目標の点から、横と縦の誤差（度）を出す。
inline AxisErrors axisErrorsDeg(const cv::Rect2d& box, const CameraCalib& calib,
                                double yaw_target_x, int active_height) {
  const cv::Point2f p_meas = bbox::bboxCenter(box);
  const cv::Point2f p_yaw(static_cast<float>(yaw_target_x), p_meas.y);
  const cv::Point2f p_pitch(p_meas.x, static_cast<float>(active_height * kTargetYRatio));
  AxisErrors e;
  e.yaw_deg = control::radToDeg(yawErrFromPixels(p_meas, p_yaw, calib.K, calib.D));
  e.pitch_deg = control::radToDeg(pitchErrFromPixels(p_meas, p_pitch, calib.K, calib.D));
  return e;
}

} // namespace vision

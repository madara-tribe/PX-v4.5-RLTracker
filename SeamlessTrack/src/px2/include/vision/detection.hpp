#pragma once
// ============================================================
//  detection.hpp — 1 フレームの YOLO 検出（前処理 → 推論 → 後処理 → 一番大きい枠）
//
//  区間ごとの時刻（tp0〜tp3）も返す。CSV の pre_ms / infer_ms / post_ms と、
//  制御の時刻（tp3 = 検出が終わった時刻）に使う。ROS には依存しない。
// ============================================================

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <opencv2/core.hpp>
#include <vector>

#include "vision/bbox_geometry.hpp"
#include "yolo_inference.h"

namespace vision {

inline constexpr int kYoloInputW = 640;
inline constexpr int kYoloInputH = 640;
// これ以上の面積（px²）の枠があれば「検出あり」
inline constexpr double kMinBoxArea = 1.0;

struct Detection {
  using TimePoint = std::chrono::steady_clock::time_point;
  cv::Rect2d box;         // 一番大きい枠（検出なしは面積 0）
  bool detected = false;  // box の面積が kMinBoxArea 以上
  std::size_t n_det = 0;  // 後処理を通った枠の数（CSV の n_det）
  float best_conf = 0.0f; // その中の最大の信頼度（CSV の best_conf）
  TimePoint tp0, tp1, tp2, tp3; // 前処理の開始、推論の開始、後処理の開始、検出の終わり

  double preMs() const {
    return std::chrono::duration<double, std::milli>(tp1 - tp0).count();
  }
  double inferMs() const {
    return std::chrono::duration<double, std::milli>(tp2 - tp1).count();
  }
  double postMs() const {
    return std::chrono::duration<double, std::milli>(tp3 - tp2).count();
  }
};

// frame は書き換えない（保存する画像の色が入れ替わらない）。
inline Detection detect(YoloDetect& yolo, const cv::Mat& frame) {
  using Clock = std::chrono::steady_clock;
  Detection d;
  const cv::Size imsz = frame.size();
  d.tp0 = Clock::now();
  cv::Mat input = yolo.preprocess(frame, kYoloInputW, kYoloInputH);
  d.tp1 = Clock::now();
  std::vector<Ort::Value> outputs = yolo.RunInference(input);
  d.tp2 = Clock::now();
  const std::vector<Result> results = yolo.postprocess(imsz, outputs);
  d.tp3 = Clock::now();

  d.box = bbox::findBiggestBBox(results);
  d.detected = d.box.area() >= kMinBoxArea;
  d.n_det = results.size();
  for (const auto& r : results)
    d.best_conf = std::max(d.best_conf, r.accuracy);
  return d;
}

} // namespace vision

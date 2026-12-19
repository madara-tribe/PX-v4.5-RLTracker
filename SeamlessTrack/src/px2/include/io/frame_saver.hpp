#pragma once
// ============================================================
//  frame_saver.hpp — 検出したフレームに枠と中心の印を描いて PNG で保存する
//  （SAVE_FRAMES=true のときだけ使う。1 枚に 20 ms 以上かかり、ループが遅くなる）
//  ROS には依存しない。
// ============================================================

#include <filesystem>
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <string>

namespace io {

// 保存したファイルのパスを返す。
inline std::string saveDetectionImage(const cv::Mat& frame, const cv::Rect2d& roi,
                                      const std::string& save_dir, int frame_id,
                                      const std::string& name_prefix) {
  const int center_x = static_cast<int>(roi.x + roi.width / 2);
  const int center_y = static_cast<int>(roi.y + roi.height / 2);

  cv::Mat vis = frame.clone();
  cv::drawMarker(vis, cv::Point(center_x, center_y), cv::Scalar(0, 0, 255), cv::MARKER_CROSS, 30, 2,
                 cv::LINE_AA);
  cv::line(vis, cv::Point(center_x, 0), cv::Point(center_x, frame.rows), cv::Scalar(0, 255, 0), 1,
           cv::LINE_AA);
  cv::line(vis, cv::Point(0, center_y), cv::Point(frame.cols, center_y), cv::Scalar(0, 255, 0), 1,
           cv::LINE_AA);
  cv::rectangle(vis, roi, cv::Scalar(255, 0, 0), 2, cv::LINE_AA);

  const std::filesystem::path out =
      std::filesystem::path(save_dir) / (name_prefix + std::to_string(frame_id) + ".png");
  cv::imwrite(out.string(), vis);
  return out.string();
}

} // namespace io

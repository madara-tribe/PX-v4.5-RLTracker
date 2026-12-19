#pragma once
// ============================================================
//  timing_csv.hpp — 計測 CSV（TIMING_CSV）の 1 フレーム 1 行の書き出し
//
//  列は下の kColumns の 1 か所だけで決める（名前・説明・書き方）。見出しも各行もこの表から作る。
//  列を足すときは FrameRecord に値を足し、kColumns の末尾に 1 行足す。
//  名前と並びは変えない（px-mujoco の pxsim/realdata.py、bench/summarize.py、
//  docs/data/real/ の記録が同じ形を前提にしている）。
//  PX4.5 で末尾に 9 列足した（t_det_s 〜 action_y）。前の 29
//  列はそのまま。どれも列の名前で読むので、 古い道具はそのまま使える。方策の記録を Python
//  と比べる（tests/policy_replay.cpp）のに要る値。 数の書き方は std::ostream の既定（有効数字 6
//  桁）。 ROS には依存しない。
// ============================================================

#include <array>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>

namespace io {

// 1 行分の値
struct FrameRecord {
  double time_s = 0.0;
  int frame_id = 0;
  std::string provider;
  bool fp16 = false;
  bool first_frame = false;
  double capture_ms = 0.0;
  double pre_ms = 0.0;
  double infer_ms = 0.0;
  double post_ms = 0.0;
  double control_ms = 0.0;
  double loop_ms = 0.0;
  std::size_t n_det = 0;
  float best_conf = 0.0f;
  double box_area = 0.0;
  bool detected = false;
  double yaw_err_deg = 0.0;
  double pitch_err_deg = 0.0;
  double cmd_x_deg = 0.0;
  double cmd_y_deg = 0.0;
  bool published = false;
  int session_id = 0;
  bool to_watch = false;
  double frame_age_ms = 0.0;
  double servo_at_capture_x_deg = 0.0;
  double servo_at_capture_y_deg = 0.0;
  std::optional<double> target_abs_x_deg; // 検出なしは空
  std::optional<double> target_abs_y_deg;
  double pred_off_x_deg = 0.0;
  double pred_off_y_deg = 0.0;
  // PX4.5（方策を使わないときも書く。補正と policy_ms は 0）
  double t_det_s = 0.0; // 検出が終わった時刻（CSV を開いてからの秒。time_s と同じ基準）
  double since_det_s = 0.0; // 前に検出できたフレーム（または DETECT に入った時刻）からの秒
  double box_w_px = 0.0; // 一番大きい枠の幅・高さ（px）。検出なしは 0
  double box_h_px = 0.0;
  double residual_x_deg =
      0.0; // 方策の補正（度）= 行動 × residual_max_deg × policy_scale。案 A の前
  double residual_y_deg = 0.0;
  double policy_ms = 0.0; // 方策の推論にかかった時間（ms）
  double action_x = 0.0; // 方策の行動（−1〜+1、倍率を掛ける前）。方策なしは 0
  double action_y = 0.0;
};

// 時刻の列は秒の小数 6 桁で書く（有効数字 6 桁では、起動から 1000 秒で 0.01 秒しか残らないため）
inline void writeFixed6(std::ostream& o, double v) {
  char b[40];
  std::snprintf(b, sizeof b, "%.6f", v);
  o << b;
}

struct Column {
  const char* name;
  const char* description;
  void (*write)(std::ostream&, const FrameRecord&);
};

// 列の表（この順で書く）
inline const std::array<Column, 38> kColumns = {{
    {"time_s", "CSV を開いてからの秒（制御が終わった時刻）",
     [](std::ostream& o, const FrameRecord& r) { o << r.time_s; }},
    {"frame_id", "フレームの通し番号（WATCH 中に受け取ったものも数える）",
     [](std::ostream& o, const FrameRecord& r) { o << r.frame_id; }},
    {"provider", "実際に使っている推論デバイス（trt / cpu など）",
     [](std::ostream& o, const FrameRecord& r) { o << r.provider; }},
    {"fp16", "TensorRT を FP16 で動かしているか (1/0)",
     [](std::ostream& o, const FrameRecord& r) { o << (r.fp16 ? 1 : 0); }},
    {"first_frame", "DETECT に入った最初の 1 フレームだけ 1",
     [](std::ostream& o, const FrameRecord& r) { o << (r.first_frame ? 1 : 0); }},
    {"capture_ms", "前の DETECT の周期が終わってから、次のフレームを受け取るまで（ms）",
     [](std::ostream& o, const FrameRecord& r) { o << r.capture_ms; }},
    {"pre_ms", "YOLO の前処理（ms）", [](std::ostream& o, const FrameRecord& r) { o << r.pre_ms; }},
    {"infer_ms", "YOLO の推論（ms）",
     [](std::ostream& o, const FrameRecord& r) { o << r.infer_ms; }},
    {"post_ms", "YOLO の後処理（ms）",
     [](std::ostream& o, const FrameRecord& r) { o << r.post_ms; }},
    {"control_ms", "検出のあと、制御・送信・ログにかかった時間（ms）",
     [](std::ostream& o, const FrameRecord& r) { o << r.control_ms; }},
    {"loop_ms", "DETECT の周期の間隔（ms）",
     [](std::ostream& o, const FrameRecord& r) { o << r.loop_ms; }},
    {"n_det", "後処理を通った枠の数", [](std::ostream& o, const FrameRecord& r) { o << r.n_det; }},
    {"best_conf", "その中の最大の信頼度",
     [](std::ostream& o, const FrameRecord& r) { o << r.best_conf; }},
    {"box_area", "一番大きい枠の面積（px²）",
     [](std::ostream& o, const FrameRecord& r) { o << r.box_area; }},
    {"detected", "このフレームで人を検出したか (1/0)",
     [](std::ostream& o, const FrameRecord& r) { o << (r.detected ? 1 : 0); }},
    {"yaw_err_deg",
     "横の誤差（度）。横の目標（yaw_target、既定は主点）からのずれ。+ = 人が左。検出なしは 0",
     [](std::ostream& o, const FrameRecord& r) { o << r.yaw_err_deg; }},
    {"pitch_err_deg", "縦の誤差（度）。画像の高さの半分からのずれ。+ = 人が上。検出なしは 0",
     [](std::ostream& o, const FrameRecord& r) { o << r.pitch_err_deg; }},
    {"cmd_x_deg", "px2 が持っている横の指令角（px3 が四捨五入して整数でサーボに送る）",
     [](std::ostream& o, const FrameRecord& r) { o << r.cmd_x_deg; }},
    {"cmd_y_deg", "同上（縦）", [](std::ostream& o, const FrameRecord& r) { o << r.cmd_y_deg; }},
    {"published", "このフレームで /inference を送ったか (1/0)",
     [](std::ostream& o, const FrameRecord& r) { o << (r.published ? 1 : 0); }},
    {"session_id", "DETECT に入るたびに 1 増える番号",
     [](std::ostream& o, const FrameRecord& r) { o << r.session_id; }},
    {"to_watch", "このフレームで見失いと判定し、WATCH に戻ったか (1/0)",
     [](std::ostream& o, const FrameRecord& r) { o << (r.to_watch ? 1 : 0); }},
    {"frame_age_ms", "フレームを撮ってから処理を始めるまで（ms）",
     [](std::ostream& o, const FrameRecord& r) { o << r.frame_age_ms; }},
    {"servo_at_capture_x_deg", "撮影時の横の指令角（整数。履歴を SERVO_LAG_MS だけ前で引いた値）",
     [](std::ostream& o, const FrameRecord& r) { o << r.servo_at_capture_x_deg; }},
    {"servo_at_capture_y_deg", "同上（縦）",
     [](std::ostream& o, const FrameRecord& r) { o << r.servo_at_capture_y_deg; }},
    {"target_abs_x_deg", "人の横の絶対角 = 撮影時の指令角 + 誤差。検出なしは空",
     [](std::ostream& o, const FrameRecord& r) {
       if (r.target_abs_x_deg)
         o << *r.target_abs_x_deg;
     }},
    {"target_abs_y_deg", "同上（縦）",
     [](std::ostream& o, const FrameRecord& r) {
       if (r.target_abs_y_deg)
         o << *r.target_abs_y_deg;
     }},
    {"pred_off_x_deg", "予測つき PD が横の誤差に足した補正（度）。無効・検出なしは 0",
     [](std::ostream& o, const FrameRecord& r) { o << r.pred_off_x_deg; }},
    {"pred_off_y_deg", "同上（縦）",
     [](std::ostream& o, const FrameRecord& r) { o << r.pred_off_y_deg; }},
    // ---- PX4.5 ----
    {"t_det_s", "検出が終わった時刻（CSV を開いてからの秒）。制御と見失いの判定はこの時刻を使う",
     [](std::ostream& o, const FrameRecord& r) { writeFixed6(o, r.t_det_s); }},
    {"since_det_s", "前に検出できたフレーム（なければ DETECT に入った時刻）からの秒。方策の観測",
     [](std::ostream& o, const FrameRecord& r) { writeFixed6(o, r.since_det_s); }},
    {"box_w_px", "一番大きい枠の幅（px）。検出なしは 0。方策の観測",
     [](std::ostream& o, const FrameRecord& r) { o << r.box_w_px; }},
    {"box_h_px", "同上（高さ）", [](std::ostream& o, const FrameRecord& r) { o << r.box_h_px; }},
    {"residual_x_deg",
     "方策の補正（度）= 行動 × residual_max_deg × policy_scale。死帯の中の軸は制御で 0 "
     "にされる（案 A）。方策なしは 0",
     [](std::ostream& o, const FrameRecord& r) { o << r.residual_x_deg; }},
    {"residual_y_deg", "同上（縦）",
     [](std::ostream& o, const FrameRecord& r) { o << r.residual_y_deg; }},
    {"policy_ms", "方策の推論の時間（ms）。方策なしは 0",
     [](std::ostream& o, const FrameRecord& r) { o << r.policy_ms; }},
    {"action_x",
     "方策の行動（−1〜+1、倍率を掛ける前）。POLICY_SCALE=0 でも記録される。方策なしは 0",
     [](std::ostream& o, const FrameRecord& r) { o << r.action_x; }},
    {"action_y", "同上（縦）", [](std::ostream& o, const FrameRecord& r) { o << r.action_y; }},
}};

class TimingCsvWriter {
public:
  // path を開き（前の中身は消す）、見出しを書く。開けなければ std::runtime_error。
  void open(const std::string& path) {
    const auto parent = std::filesystem::path(path).parent_path();
    if (!parent.empty())
      std::filesystem::create_directories(parent);
    out_.open(path, std::ios::out | std::ios::trunc);
    if (!out_)
      throw std::runtime_error("cannot open timing_csv: " + path);
    for (std::size_t i = 0; i < kColumns.size(); ++i)
      out_ << (i ? "," : "") << kColumns[i].name;
    out_ << '\n';
  }

  bool isOpen() const {
    return out_.is_open();
  }

  void write(const FrameRecord& r) {
    for (std::size_t i = 0; i < kColumns.size(); ++i) {
      if (i)
        out_ << ',';
      kColumns[i].write(out_, r);
    }
    out_ << '\n';
    if (++rows_ % 30 == 0)
      out_.flush();
  }

  void flush() {
    if (out_.is_open())
      out_.flush();
  }

private:
  std::ofstream out_;
  int rows_ = 0;
};

} // namespace io

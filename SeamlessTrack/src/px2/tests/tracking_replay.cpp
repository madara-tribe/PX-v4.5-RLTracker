// 実機の計測 CSV（docs/data/real/）を TrackingController に流し直し、記録と同じ指令角・published・
// to_watch・pred_off が出ることを確かめる。px2 の制御を書き換えても動きが変わっていないことの確認。
//
//   使い方: tracking_replay [--mode pd|pred] [--lead S] [--yaw-only] [--tol DEG] [--max-mismatch N]
//                           <TIMING_CSV>...
//     --mode pd   : PD だけ（PREDICT=false。Kd 0.3、死帯 1.0）
//     --mode pred : 予測つき PD（Kd 0.10、死帯 1.2、先読み --lead 秒。--yaw-only で横だけ）
//     --tol       : 指令角の許容（度）。既定 pd 1e-3、pred 0.01
//     --max-mismatch : published / to_watch の食い違いを何フレームまで許すか（既定 0）
//   可動範囲は launch_px.sh の値（横 30〜150°、縦 50〜130°、中心 90°）。
//
//   CSV の数は有効数字 6 桁なので、PD でも差は 1e-4° 程度残る。予測つき PD は、予測が使う時刻
//   （検出が終わった時刻 tp3）が CSV に無いので time_s − control_ms で近似する。そのため差が
//   少し大きく、死帯の境目でまれに判定が変わる（--tol と --max-mismatch で許す）。
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "control/tracking_controller.hpp"

namespace {

struct Options {
  bool predict = false;
  double lead = 0.12;
  bool yaw_only = false;
  double tol = -1.0;
  int max_mismatch = 0;
  std::vector<std::string> files;
};

std::vector<std::string> split(const std::string& line) {
  std::vector<std::string> v;
  std::stringstream ss(line);
  std::string cell;
  while (std::getline(ss, cell, ','))
    v.push_back(cell);
  if (!line.empty() && line.back() == ',')
    v.emplace_back();
  return v;
}

control::TrackingParams makeParams(const Options& o) {
  control::TrackingParams p;
  p.kp = {0.15, 0.15};
  p.kd = o.predict ? std::array<double, 2>{0.10, 0.10} : std::array<double, 2>{0.3, 0.3};
  p.dead_zone_deg = o.predict ? std::array<double, 2>{1.2, 1.2} : std::array<double, 2>{1.0, 1.0};
  p.limits[control::kYaw] = {90.0, 30.0, 150.0};
  p.limits[control::kPitch] = {90.0, 50.0, 130.0};
  p.max_step_deg = 3.0;
  p.lost_timeout_s = 1.0;
  p.predict_enable = o.predict;
  p.predict.lead_s = o.lead;
  p.predict.yaw = true;
  p.predict.pitch = !o.yaw_only;
  return p;
}

// 1 ファイルを流す。戻り値 0 = 合格
int replay(const std::string& path, const Options& o) {
  std::ifstream f(path);
  if (!f) {
    std::fprintf(stderr, "cannot open %s\n", path.c_str());
    return 1;
  }
  std::string line;
  std::getline(f, line);
  const std::vector<std::string> head = split(line);
  std::map<std::string, size_t> col;
  for (size_t i = 0; i < head.size(); ++i)
    col[head[i]] = i;
  for (const char* need :
       {"time_s", "control_ms", "pre_ms", "infer_ms", "post_ms", "detected", "yaw_err_deg",
        "pitch_err_deg", "cmd_x_deg", "cmd_y_deg", "published", "session_id", "to_watch",
        "servo_at_capture_x_deg", "servo_at_capture_y_deg", "pred_off_x_deg", "pred_off_y_deg"}) {
    if (!col.count(need)) {
      std::fprintf(stderr, "%s: column %s is missing\n", path.c_str(), need);
      return 1;
    }
  }
  const bool has_t_det = col.count("t_det_s") > 0; // CSV に検出の時刻があれば近似しない
  // PX4.5 の CSV には since_det_s がある。最初のフレームでは「DETECT に入ってからの秒」なので、
  // DETECT に入った時刻が近似なしで分かる（検出が 1 回も無いまま見失う追跡でも、WATCH に戻る
  // フレームが合う）
  const bool has_since = col.count("since_det_s") > 0;

  control::TrackingController tc(makeParams(o));
  const double tol = o.tol >= 0.0 ? o.tol : (o.predict ? 0.01 : 1e-3);
  std::string session;
  int rows = 0, mismatch = 0;
  double max_cmd = 0.0, max_off = 0.0;
  while (std::getline(f, line)) {
    if (line.empty())
      continue;
    const std::vector<std::string> c = split(line);
    auto num = [&](const char* k) { return std::stod(c.at(col[k])); };
    const double t = has_t_det ? num("t_det_s") : num("time_s") - num("control_ms") / 1000.0;
    if (c.at(col["session_id"]) != session) {
      // DETECT に入った。px2 は最初のフレームを受け取る少し前に enter() を呼ぶ
      session = c.at(col["session_id"]);
      tc.enter(has_since ? t - num("since_det_s")
                         : t - (num("pre_ms") + num("infer_ms") + num("post_ms")) / 1000.0);
    }
    control::TrackingInput in;
    in.t_s = t;
    in.detected = c.at(col["detected"]) == "1";
    in.err_deg = {num("yaw_err_deg"), num("pitch_err_deg")};
    in.cap_deg = {num("servo_at_capture_x_deg"), num("servo_at_capture_y_deg")};
    const control::TrackingOutput out = tc.step(in);

    max_cmd = std::max({max_cmd, std::abs(out.cmd_deg[0] - num("cmd_x_deg")),
                        std::abs(out.cmd_deg[1] - num("cmd_y_deg"))});
    if (in.detected)
      max_off = std::max({max_off, std::abs(out.pred_off_deg[0] - num("pred_off_x_deg")),
                          std::abs(out.pred_off_deg[1] - num("pred_off_y_deg"))});
    if (out.publish != (c.at(col["published"]) == "1"))
      ++mismatch;
    if (out.lost != (c.at(col["to_watch"]) == "1"))
      ++mismatch;
    ++rows;
  }
  const bool ok = rows > 0 && max_cmd <= tol && mismatch <= o.max_mismatch;
  std::printf("%s %s: rows %d, max |cmd diff| %.2e deg (tol %.0e), max |pred_off diff| %.2e, "
              "published/to_watch mismatch %d\n",
              ok ? "OK  " : "FAIL", path.c_str(), rows, max_cmd, tol, max_off, mismatch);
  return ok ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
  Options o;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--mode" && i + 1 < argc) {
      o.predict = std::string(argv[++i]) == "pred";
    } else if (a == "--lead" && i + 1 < argc) {
      o.lead = std::stod(argv[++i]);
    } else if (a == "--yaw-only") {
      o.yaw_only = true;
    } else if (a == "--tol" && i + 1 < argc) {
      o.tol = std::stod(argv[++i]);
    } else if (a == "--max-mismatch" && i + 1 < argc) {
      o.max_mismatch = std::stoi(argv[++i]);
    } else {
      o.files.push_back(a);
    }
  }
  if (o.files.empty()) {
    std::fprintf(stderr, "usage: tracking_replay [--mode pd|pred] ... <TIMING_CSV>...\n");
    return 2;
  }
  int failed = 0;
  for (const auto& p : o.files)
    failed += replay(p, o);
  return failed == 0 ? 0 : 1;
}

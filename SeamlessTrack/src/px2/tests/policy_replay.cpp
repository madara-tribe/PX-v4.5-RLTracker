// 方策を使ったときに、C++（px2）が Python（px-mujoco）と同じ値を出すことを確かめる（PX4.5 の
// 4-5）。
//
// 記録（px2 の計測 CSV と同じ列）を 1 行ずつ流し、px2 と同じ部品で
//   観測（control/residual_obs.hpp）→ 方策 → 補正（行動 × residual_max_deg × 倍率）→
//   制御（control/tracking_controller.hpp）
// を計算し、記録の値と比べる。比べるもの:
//   obs_cmd_*  観測に使った今の指令角（制御の前）           …
//   正解データ（gen_policy_golden.py）だけ obs_*      観測                                        …
//   正解データだけ action_*   方策の行動（ORT で動かしたとき）           … 正解データだけ
//   residual_* 補正（度）
//   cmd_*      制御のあとの指令角（小数）と、px3 がサーボに送る整数（四捨五入）
//   published / to_watch
//
//   使い方:
//     policy_replay --policy P.onnx [options] <CSV>...   ONNX Runtime
//     で方策を動かす（-DPX_POLICY_ORT） policy_replay --meta P.meta.tsv [options] <CSV>...
//     方策は動かさず、CSV の action_* を使う
//                                                          （ONNX Runtime
//                                                          なし。観測と制御の確かめ）
//   options:
//     --scale S       補正の倍率（px2 の policy_scale）。既定: ファイル名に _scale03 があれば
//     0.3、無ければ 1.0
//     --tol-obs E     観測の許容（既定 2e-6）
//     --tol-act E     行動の許容（既定 1e-5）
//     --tol-cmd DEG   指令角の許容（既定: CSV の action_* を使うとき 1e-9、ORT のとき 1e-3）
//     --max-int-mismatch N  整数の指令角が食い違ってよいフレーム数（既定 0）
//   土台の
//   PD・可動範囲・画像の大きさは、方策のメタデータ（control.*、rig.*、camera.size_px）から作り、
//   policy/policy_contract.hpp の checkContract() が通ることも確かめる。
//   実機の記録（数が 6 桁）を流すときは --tol-cmd 1e-3 --tol-act 1e-4 くらいに緩める。
//   方策の ONNX が読めなければ（壊れている、ONNX でない）FAIL を出して 1 を返す。
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "control/residual_obs.hpp"
#include "control/tracking_controller.hpp"
#include "policy/policy_contract.hpp"
#ifdef PX_POLICY_ORT
#include "policy/residual_policy.hpp"
#endif

namespace {

struct Options {
  std::string policy, meta;
  double scale = -1.0;
  double tol_obs = 2e-6, tol_act = 1e-5, tol_cmd = -1.0;
  int max_int_mismatch = 0;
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

policy::Metadata readMetaTsv(const std::string& path) {
  std::ifstream f(path);
  if (!f)
    throw std::runtime_error("cannot open " + path);
  policy::Metadata m;
  std::string line;
  while (std::getline(f, line)) {
    const auto tab = line.find('\t');
    if (tab != std::string::npos)
      m[line.substr(0, tab)] = line.substr(tab + 1);
  }
  return m;
}

// メタデータから、学習と同じ px2 の設定を作る（px2 を学習どおりに起動したときの値）
policy::DeployConfig deployFromMeta(const policy::Metadata& m) {
  auto num = [&](const char* k) { return std::stod(m.at(k)); };
  auto nums = [&](const char* k) {
    std::vector<double> v;
    std::stringstream ss(m.at(k));
    std::string c;
    while (std::getline(ss, c, ','))
      v.push_back(std::stod(c));
    return v;
  };
  policy::DeployConfig d;
  control::TrackingParams& p = d.tracking;
  p.kp = {num("control.kp"), num("control.kp")};
  p.kd = {num("control.kd"), num("control.kd")};
  p.dead_zone_deg = {num("control.dead_zone_deg"), num("control.dead_zone_deg")};
  p.max_step_deg = num("control.max_step_deg");
  p.lost_timeout_s = num("control.lost_timeout_s");
  p.residual_in_dead_zone = m.at("control.residual_in_dead_zone") == "true";
  p.predict_enable = false;
  const std::vector<double> x = nums("rig.x_deg"), y = nums("rig.y_deg"),
                            sz = nums("camera.size_px");
  p.limits[control::kYaw] = {x.at(2), x.at(0), x.at(1)};
  p.limits[control::kPitch] = {y.at(2), y.at(0), y.at(1)};
  d.image_w = static_cast<int>(sz.at(0));
  d.image_h = static_cast<int>(sz.at(1));
  d.yaw_target_principal = m.at("control.yaw_target") == "principal";
  return d;
}

struct Stats {
  int rows = 0, sessions = 0, int_mismatch = 0, flag_mismatch = 0;
  double obs = 0.0, act = 0.0, res = 0.0, cmd = 0.0, obs_cmd = 0.0;
  bool has_obs = false, has_act_ref = false;
};

} // namespace

int run(int argc, char** argv) {
  Options o;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() { return std::string(argv[++i]); };
    if (a == "--policy" && i + 1 < argc)
      o.policy = next();
    else if (a == "--meta" && i + 1 < argc)
      o.meta = next();
    else if (a == "--scale" && i + 1 < argc)
      o.scale = std::stod(next());
    else if (a == "--tol-obs" && i + 1 < argc)
      o.tol_obs = std::stod(next());
    else if (a == "--tol-act" && i + 1 < argc)
      o.tol_act = std::stod(next());
    else if (a == "--tol-cmd" && i + 1 < argc)
      o.tol_cmd = std::stod(next());
    else if (a == "--max-int-mismatch" && i + 1 < argc)
      o.max_int_mismatch = std::stoi(next());
    else
      o.files.push_back(a);
  }
  if (o.files.empty() || (o.policy.empty() == o.meta.empty())) {
    std::fprintf(stderr,
                 "usage: policy_replay (--policy P.onnx | --meta P.meta.tsv) [options] <CSV>...\n");
    return 2;
  }

  policy::Metadata meta;
#ifdef PX_POLICY_ORT
  std::unique_ptr<policy::ResidualPolicy> pol;
  if (!o.policy.empty()) {
    pol = std::make_unique<policy::ResidualPolicy>(o.policy);
    meta = pol->metadata();
  }
#else
  if (!o.policy.empty()) {
    std::fprintf(stderr,
                 "built without ONNX Runtime: use --meta (or build with -DPX_POLICY_ORT)\n");
    return 2;
  }
#endif
  if (!o.meta.empty())
    meta = readMetaTsv(o.meta);
  const bool use_ort = !o.policy.empty();

  const policy::DeployConfig dep = deployFromMeta(meta);
  const std::vector<std::string> cerr = policy::checkContract(meta, dep);
  if (!cerr.empty()) {
    for (const auto& e : cerr)
      std::printf("FAIL contract: %s\n", e.c_str());
    return 1;
  }
  const policy::PolicyInfo info = policy::readInfo(meta);
  const double tol_cmd = o.tol_cmd >= 0.0 ? o.tol_cmd : (use_ort ? 1e-3 : 1e-9);
  std::printf("policy: arch %s, obs %zu, residual_max %.3g deg, PD kp %.3g kd %.3g dead %.3g, %s\n",
              info.arch.c_str(), info.obs_dim, info.residual_max_deg, dep.tracking.kp[0],
              dep.tracking.kd[0], dep.tracking.dead_zone_deg[0],
              use_ort ? "ONNX Runtime" : "action from CSV");

  int failed = 0;
  for (const std::string& path : o.files) {
    std::ifstream f(path);
    if (!f) {
      std::fprintf(stderr, "cannot open %s\n", path.c_str());
      ++failed;
      continue;
    }
    const double scale =
        o.scale >= 0.0 ? o.scale : (path.find("_scale03") != std::string::npos ? 0.3 : 1.0);
    std::string line;
    std::getline(f, line);
    const std::vector<std::string> head = split(line);
    std::map<std::string, std::size_t> col;
    for (std::size_t i = 0; i < head.size(); ++i)
      col[head[i]] = i;
    bool ok_cols = true;
    for (const char* need :
         {"t_det_s", "since_det_s", "detected", "yaw_err_deg", "pitch_err_deg", "box_w_px",
          "box_h_px", "frame_age_ms", "loop_ms", "residual_x_deg", "residual_y_deg", "cmd_x_deg",
          "cmd_y_deg", "published", "to_watch", "session_id"}) {
      if (!col.count(need)) {
        std::fprintf(stderr, "%s: column %s is missing\n", path.c_str(), need);
        ok_cols = false;
      }
    }
    if (!use_ort && (!col.count("action_x") || !col.count("action_y"))) {
      std::fprintf(stderr, "%s: --meta needs action_x / action_y columns\n", path.c_str());
      ok_cols = false;
    }
    if (!ok_cols) {
      ++failed;
      continue;
    }

    Stats st;
    st.has_obs = col.count("obs_0") > 0;
    st.has_act_ref = col.count("action_x") > 0;
    const bool has_obs_cmd = col.count("obs_cmd_x_deg") > 0;
    control::TrackingController tc(dep.tracking);
    control::ResidualObsBuilder builder(policy::obsConfig(info, dep));
    std::string session;
    while (std::getline(f, line)) {
      if (line.empty())
        continue;
      const std::vector<std::string> c = split(line);
      auto num = [&](const std::string& k) { return std::stod(c.at(col.at(k))); };
      const double t = num("t_det_s");
      if (c.at(col["session_id"]) != session) {
        // DETECT に入った。DETECT に入った時刻 = 最初のフレームの検出の時刻 − since_det_s
        session = c.at(col["session_id"]);
        tc.enter(t - num("since_det_s"));
        builder.reset();
#ifdef PX_POLICY_ORT
        if (pol)
          pol->reset();
#endif
        ++st.sessions;
      }
      control::TrackingInput in;
      in.t_s = t;
      in.detected = c.at(col["detected"]) == "1";
      in.err_deg = {num("yaw_err_deg"), num("pitch_err_deg")};

      // ---- 観測（制御の前の状態で）----
      control::ResidualObsInput oi;
      oi.detected = in.detected;
      oi.err_deg = in.err_deg;
      oi.cmd_deg = {tc.cmdDeg(control::kYaw), tc.cmdDeg(control::kPitch)};
      oi.pd_delta_deg = tc.previewPdDelta(in);
      if (in.detected)
        oi.box_wh_norm = {num("box_w_px") / dep.image_w, num("box_h_px") / dep.image_h};
      oi.since_det_s = t - tc.lastDetectionTimeS();
      oi.frame_age_s = num("frame_age_ms") / 1000.0;
      oi.loop_dt_s = num("loop_ms") / 1000.0;
      if (has_obs_cmd)
        st.obs_cmd = std::max({st.obs_cmd, std::abs(oi.cmd_deg[0] - num("obs_cmd_x_deg")),
                               std::abs(oi.cmd_deg[1] - num("obs_cmd_y_deg"))});
      const std::vector<float> obs = builder.build(oi);
      if (st.has_obs)
        for (std::size_t i = 0; i < obs.size(); ++i)
          st.obs = std::max(
              st.obs, std::abs(static_cast<double>(obs[i]) - num("obs_" + std::to_string(i))));

      // ---- 方策 → 補正 ----
      std::array<double, 2> act{};
#ifdef PX_POLICY_ORT
      if (pol)
        act = pol->act(obs);
#endif
      if (!use_ort)
        act = {num("action_x"), num("action_y")};
      if (use_ort && st.has_act_ref)
        st.act = std::max(
            {st.act, std::abs(act[0] - num("action_x")), std::abs(act[1] - num("action_y"))});
      in.residual_deg = {act[0] * info.residual_max_deg * scale,
                         act[1] * info.residual_max_deg * scale};
      st.res = std::max({st.res, std::abs(in.residual_deg[0] - num("residual_x_deg")),
                         std::abs(in.residual_deg[1] - num("residual_y_deg"))});

      // ---- 制御 ----
      const control::TrackingOutput out = tc.step(in);
      const double rx = num("cmd_x_deg"), ry = num("cmd_y_deg");
      st.cmd = std::max({st.cmd, std::abs(out.cmd_deg[0] - rx), std::abs(out.cmd_deg[1] - ry)});
      if (std::lround(out.cmd_deg[0]) != std::lround(rx) ||
          std::lround(out.cmd_deg[1]) != std::lround(ry))
        ++st.int_mismatch;
      if (out.publish != (c.at(col["published"]) == "1"))
        ++st.flag_mismatch;
      if (out.lost != (c.at(col["to_watch"]) == "1"))
        ++st.flag_mismatch;
      ++st.rows;
    }

    const double tol_res = o.tol_act * info.residual_max_deg * std::max(scale, 1e-9) + 1e-12;
    const bool ok = st.rows > 0 && (!st.has_obs || st.obs <= o.tol_obs) &&
                    (!use_ort || !st.has_act_ref || st.act <= o.tol_act) &&
                    st.res <= (use_ort ? tol_res : 1e-12) && st.cmd <= tol_cmd &&
                    st.obs_cmd <= std::max(tol_cmd, 1e-12) &&
                    st.int_mismatch <= o.max_int_mismatch && st.flag_mismatch == 0;
    char obs_s[32] = "-", act_s[32] = "-";
    if (st.has_obs)
      std::snprintf(obs_s, sizeof obs_s, "%.1e", st.obs);
    if (use_ort && st.has_act_ref)
      std::snprintf(act_s, sizeof act_s, "%.1e", st.act);
    std::printf(
        "%s %s: rows %d, sessions %d, scale %.2g | obs %s | action %s | residual %.1e deg | "
        "cmd %.1e deg, int mismatch %d | published/to_watch mismatch %d\n",
        ok ? "OK  " : "FAIL", path.c_str(), st.rows, st.sessions, scale, obs_s, act_s, st.res,
        st.cmd, st.int_mismatch, st.flag_mismatch);
    if (!ok)
      ++failed;
  }
  return failed == 0 ? 0 : 1;
}

int main(int argc, char** argv) {
  try {
    return run(argc, argv);
  } catch (const std::exception& e) {
    // 方策の ONNX が読めない・壊れているなど。px2 も同じ例外で起動を止める（main.cpp の Fatal）
    std::printf("FAIL %s\n", e.what());
    return 1;
  }
}

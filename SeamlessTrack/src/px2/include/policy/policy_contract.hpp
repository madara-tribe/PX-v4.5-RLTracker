#pragma once
// ============================================================
//  policy_contract.hpp — 方策の ONNX のメタデータを読み、px2 の設定と合うかを確かめる
//  （ROS にも ONNX Runtime にも依存しない）
//
//  ONNX は px-mujoco の python -m pxrl export で書き出す（pxrl/export.py の contract_props）。
//  約束の版は kPolicyContract。px2 は起動のときに checkContract() を呼び、1 つでも合わなければ
//  起動を止める（学習と違う PD・観測・可動範囲の上で方策を動かさないため）。
//    - 方策の形: arch（lstm / mlp）、state_dim、obs_spec（control/residual_obs.hpp と同じ並び）、
//                action_mode = residual、residual_max_deg、deployable = true
//    - 土台の PD: kp、kd、死帯、max_step、lost_timeout が学習と同じ。予測は無効（PREDICT=false）。
//                 案 A（死帯の中の軸は補正 0）も学習と同じ
//    - 横の目標（principal / image）、可動範囲と中心、画像の大きさ
// ============================================================

#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "control/residual_obs.hpp"
#include "control/tracking_controller.hpp"

namespace policy {

inline constexpr const char* kPolicyContract = "px-residual-policy/1";

using Metadata = std::map<std::string, std::string>;

// 方策を動かすのに要る値（メタデータから読む）
struct PolicyInfo {
  std::string arch;  // "lstm" / "mlp"
  int state_dim = 0; // LSTM の隠れ状態の大きさ（mlp は 0）
  int history = 1;   // 観測の履歴の長さ（obs_spec から数える）
  std::size_t obs_dim = 0;
  double residual_max_deg = 0.0;
};

// px2 の設定のうち、方策と合わせる値
struct DeployConfig {
  control::TrackingParams tracking;
  int image_w = 1920;
  int image_h = 1080;
  bool yaw_target_principal = true;
};

// ["a", "b"] の形の JSON（文字列の配列）を読む。\" と \\ だけ扱う
inline std::vector<std::string> parseJsonStringArray(const std::string& s) {
  std::vector<std::string> out;
  std::size_t i = s.find('[');
  if (i == std::string::npos)
    throw std::invalid_argument("not a JSON array");
  ++i;
  auto skip = [&]() {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\t' || s[i] == '\r'))
      ++i;
  };
  skip();
  if (i < s.size() && s[i] == ']')
    return out;
  while (i < s.size()) {
    skip();
    if (s[i] != '"')
      throw std::invalid_argument("expected a string in the JSON array");
    ++i;
    std::string cur;
    while (i < s.size() && s[i] != '"') {
      if (s[i] == '\\' && i + 1 < s.size()) {
        ++i;
        cur.push_back(s[i] == 'n' ? '\n' : s[i]);
      } else {
        cur.push_back(s[i]);
      }
      ++i;
    }
    if (i >= s.size())
      throw std::invalid_argument("unterminated string in the JSON array");
    ++i; // 閉じる "
    out.push_back(cur);
    skip();
    if (i < s.size() && s[i] == ',') {
      ++i;
      continue;
    }
    if (i < s.size() && s[i] == ']')
      return out;
    throw std::invalid_argument("expected , or ] in the JSON array");
  }
  throw std::invalid_argument("unterminated JSON array");
}

namespace detail {

inline bool getNum(const Metadata& m, const std::string& k, double& v) {
  auto it = m.find(k);
  if (it == m.end())
    return false;
  try {
    std::size_t pos = 0;
    v = std::stod(it->second, &pos);
    return pos == it->second.size();
  } catch (const std::exception&) {
    return false;
  }
}

inline bool getNums(const Metadata& m, const std::string& k, std::vector<double>& v) {
  auto it = m.find(k);
  if (it == m.end())
    return false;
  v.clear();
  std::stringstream ss(it->second);
  std::string cell;
  try {
    while (std::getline(ss, cell, ','))
      v.push_back(std::stod(cell));
  } catch (const std::exception&) {
    return false;
  }
  return true;
}

inline std::string str(double v) {
  std::ostringstream o;
  o << v;
  return o.str();
}

inline bool same(double a, double b) {
  return std::abs(a - b) <= 1e-9 * std::max(1.0, std::abs(b));
}

} // namespace detail

// メタデータから PolicyInfo を読む。読めなければ std::invalid_argument
inline PolicyInfo readInfo(const Metadata& m) {
  PolicyInfo info;
  auto need = [&](const char* k) -> const std::string& {
    auto it = m.find(k);
    if (it == m.end())
      throw std::invalid_argument(std::string("policy metadata has no '") + k + "'");
    return it->second;
  };
  info.arch = need("arch");
  info.state_dim = std::stoi(need("state_dim"));
  const std::vector<std::string> spec = parseJsonStringArray(need("obs_spec"));
  info.obs_dim = spec.size();
  int h = 0;
  for (const auto& s : spec)
    if (s.rfind("yaw_err_deg[", 0) == 0)
      ++h;
  info.history = h;
  if (!detail::getNum(m, "residual_max_deg", info.residual_max_deg))
    throw std::invalid_argument("policy metadata: residual_max_deg is missing or not a number");
  return info;
}

// 合わない点をすべて返す（空なら合格）。どの値をどう直すかも書く
inline std::vector<std::string> checkContract(const Metadata& m, const DeployConfig& d) {
  using detail::same;
  using detail::str;
  std::vector<std::string> err;
  auto val = [&](const char* k) -> std::string {
    auto it = m.find(k);
    return it == m.end() ? std::string() : it->second;
  };

  if (val("contract") != kPolicyContract) {
    err.push_back("contract: '" + val("contract") + "' (px2 は " + kPolicyContract +
                  ")。今の px-mujoco で書き出し直すこと（python -m pxrl export）");
    return err; // 約束の版が違えば、ほかの項目は読めない
  }

  PolicyInfo info;
  try {
    info = readInfo(m);
  } catch (const std::exception& e) {
    err.push_back(e.what());
    return err;
  }
  if (info.arch == "lstm") {
    if (info.state_dim <= 0)
      err.push_back("state_dim: LSTM なのに " + std::to_string(info.state_dim));
  } else if (info.arch == "mlp") {
    if (info.state_dim != 0)
      err.push_back("state_dim: MLP なのに " + std::to_string(info.state_dim));
  } else {
    err.push_back("arch: '" + info.arch + "'（lstm か mlp）");
  }
  if (info.history < 1) {
    err.push_back("obs_spec: yaw_err_deg が無い");
  } else {
    const std::vector<std::string> want = control::residualObsSpec(info.history);
    const std::vector<std::string> got = parseJsonStringArray(val("obs_spec"));
    if (got != want) {
      std::size_t i = 0;
      while (i < got.size() && i < want.size() && got[i] == want[i])
        ++i;
      err.push_back("obs_spec: px2 の観測の並び（control/residual_obs.hpp）と違う（" +
                    std::to_string(i) + " 番目から。ONNX " + std::to_string(got.size()) +
                    " 個、px2 " + std::to_string(want.size()) + " 個）");
    }
  }
  if (val("action_mode") != "residual")
    err.push_back("action_mode: '" + val("action_mode") + "'（px2 は残差型 residual だけ扱う）");
  const control::TrackingParams& tp = d.tracking;
  if (!(info.residual_max_deg > 0.0 && info.residual_max_deg <= tp.max_step_deg))
    err.push_back("residual_max_deg: " + str(info.residual_max_deg) + "（0 より大きく max_step " +
                  str(tp.max_step_deg) + " 以下）");
  if (val("deployable") != "true")
    err.push_back("deployable: '" + val("deployable") +
                  "'（実機の計測で合わせていないシミュレーションで学習した方策。載せない）");

  // ---- 土台の PD ----
  if (val("control.predict") != "false")
    err.push_back("control.predict: '" + val("control.predict") +
                  "'（残差型の土台は予測なしの PD）");
  if (tp.predict_enable)
    err.push_back(
        "predict_enable: true。方策は予測なしの PD の上で学習した。PREDICT=false で起動すること");
  struct Pair {
    const char* key;
    const char* param;
    double a0, a1; // px2 の両軸の値（軸ごとでない値は同じ値を 2 つ）
  };
  const Pair pairs[] = {
      {"control.kp", "kp_yaw / kp_pitch（KP）", tp.kp[0], tp.kp[1]},
      {"control.kd", "kd_yaw / kd_pitch（KD）", tp.kd[0], tp.kd[1]},
      {"control.dead_zone_deg", "dead_zone_*_deg（DEAD_ZONE）", tp.dead_zone_deg[0],
       tp.dead_zone_deg[1]},
      {"control.max_step_deg", "max_step_deg（MAX_STEP）", tp.max_step_deg, tp.max_step_deg},
      {"control.lost_timeout_s", "lost_timeout_s（LOST_TIMEOUT）", tp.lost_timeout_s,
       tp.lost_timeout_s},
  };
  for (const Pair& p : pairs) {
    double want = 0.0;
    if (!detail::getNum(m, p.key, want)) {
      err.push_back(std::string(p.key) + ": メタデータに無いか、数でない");
    } else if (!same(p.a0, want) || !same(p.a1, want)) {
      err.push_back(std::string(p.key) + ": 学習 " + str(want) + "、px2 " + str(p.a0) +
                    (same(p.a0, p.a1) ? "" : " / " + str(p.a1)) + " → " + p.param + " を " +
                    str(want) + " にする");
    }
  }
  const std::string rdz = tp.residual_in_dead_zone ? "true" : "false";
  if (val("control.residual_in_dead_zone") != rdz)
    err.push_back("control.residual_in_dead_zone: 学習 '" + val("control.residual_in_dead_zone") +
                  "'、px2 '" + rdz + "'");
  const std::string yt = d.yaw_target_principal ? "principal" : "image";
  if (val("control.yaw_target") != yt)
    err.push_back("control.yaw_target: 学習 '" + val("control.yaw_target") + "'、px2 '" + yt +
                  "' → YAW_TARGET を合わせる");

  // ---- 可動範囲と画像の大きさ ----
  const char* rk[2] = {"rig.x_deg", "rig.y_deg"};
  const char* rp[2] = {"xmin / xmax / x_center_deg", "ymin / ymax / y_center_deg"};
  for (int i = 0; i < 2; ++i) {
    std::vector<double> r;
    const control::AxisLimits& l = tp.limits[i];
    if (!detail::getNums(m, rk[i], r) || r.size() != 3) {
      err.push_back(std::string(rk[i]) + ": メタデータに無いか、「最小,最大,中心」でない");
    } else if (!same(l.min_deg, r[0]) || !same(l.max_deg, r[1]) || !same(l.center_deg, r[2])) {
      err.push_back(std::string(rk[i]) + ": 学習 " + str(r[0]) + "〜" + str(r[1]) + "（中心 " +
                    str(r[2]) + "）、px2 " + str(l.min_deg) + "〜" + str(l.max_deg) + "（中心 " +
                    str(l.center_deg) + "） → " + rp[i]);
    }
  }
  std::vector<double> sz;
  if (!detail::getNums(m, "camera.size_px", sz) || sz.size() != 2) {
    err.push_back("camera.size_px: メタデータに無いか、「幅,高さ」でない");
  } else if (!same(sz[0], d.image_w) || !same(sz[1], d.image_h)) {
    err.push_back("camera.size_px: 学習 " + str(sz[0]) + "x" + str(sz[1]) + "、px2 " +
                  std::to_string(d.image_w) + "x" + std::to_string(d.image_h) +
                  " → ACTIVE_W / ACTIVE_H");
  }
  return err;
}

// 観測の作り方の設定（メタデータと px2 の設定から）
inline control::ResidualObsConfig obsConfig(const PolicyInfo& info, const DeployConfig& d) {
  control::ResidualObsConfig c;
  c.history = info.history;
  for (int i = 0; i < 2; ++i) {
    const control::AxisLimits& l = d.tracking.limits[i];
    c.center_deg[i] = l.center_deg;
    c.half_range_deg[i] = (l.max_deg - l.min_deg) / 2.0;
  }
  c.lost_timeout_s = d.tracking.lost_timeout_s;
  c.max_step_deg = d.tracking.max_step_deg;
  return c;
}

} // namespace policy

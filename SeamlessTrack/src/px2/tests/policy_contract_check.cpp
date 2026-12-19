// 方策のメタデータと px2 の設定の照合（policy/policy_contract.hpp）を確かめる。ONNX Runtime
// は使わない。
//   使い方: policy_contract_check <方策の .meta.tsv>（gen_policy_golden.py が ONNX と一緒に書く）
//   - 学習どおりの設定（PD: Kp 0.15、Kd 0.3、死帯 1.0、予測なし）なら合格
//   - PX4.4 の既定（予測つき PD: Kd 0.10、死帯 1.2、予測あり）、横の目標・画像の大きさ・可動範囲の
//     違い、deployable=false、約束の版の違いは、どれも起動を止める（エラーになる）
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "policy/policy_contract.hpp"

namespace {

int failed = 0;

void expect(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str());
  if (!ok)
    ++failed;
}

bool mentions(const std::vector<std::string>& errs, const std::string& key) {
  for (const auto& e : errs)
    if (e.rfind(key, 0) == 0)
      return true;
  return false;
}

policy::DeployConfig trainedConfig() {
  policy::DeployConfig d;
  control::TrackingParams& p = d.tracking;
  p.kp = {0.15, 0.15};
  p.kd = {0.3, 0.3};
  p.dead_zone_deg = {1.0, 1.0};
  p.max_step_deg = 3.0;
  p.lost_timeout_s = 1.0;
  p.predict_enable = false;
  p.residual_in_dead_zone = false;
  p.limits[control::kYaw] = {90.0, 30.0, 150.0};
  p.limits[control::kPitch] = {90.0, 50.0, 130.0};
  d.image_w = 1920;
  d.image_h = 1080;
  d.yaw_target_principal = true;
  return d;
}

} // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: policy_contract_check <policy .meta.tsv>\n");
    return 2;
  }
  policy::Metadata meta;
  {
    std::ifstream f(argv[1]);
    if (!f) {
      std::fprintf(stderr, "cannot open %s\n", argv[1]);
      return 2;
    }
    std::string line;
    while (std::getline(f, line)) {
      const auto tab = line.find('\t');
      if (tab != std::string::npos)
        meta[line.substr(0, tab)] = line.substr(tab + 1);
    }
  }

  // JSON の配列
  expect(policy::parseJsonStringArray("[]").empty(), "json: empty array");
  expect(
      (policy::parseJsonStringArray(R"(["a", "b\"c"])") == std::vector<std::string>{"a", "b\"c"}),
      "json: strings and escapes");
  bool threw = false;
  try {
    policy::parseJsonStringArray(R"(["a", 3])");
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  expect(threw, "json: rejects a non-string element");

  // 観測の並び
  expect(control::residualObsSpec(1).size() == 14 && control::residualObsSpec(8).size() == 49,
         "obs_spec: LSTM 14, MLP 49");
  const policy::PolicyInfo info = policy::readInfo(meta);
  expect(info.arch == "lstm" && info.state_dim == 64 && info.history == 1 && info.obs_dim == 14 &&
             info.residual_max_deg == 1.5,
         "readInfo: lstm, 64, history 1, 14 obs, residual 1.5 deg");

  // 学習どおりの設定
  {
    const auto e = policy::checkContract(meta, trainedConfig());
    for (const auto& s : e)
      std::printf("     %s\n", s.c_str());
    expect(e.empty(), "trained PD settings (Kd 0.3, dead zone 1.0, PREDICT=false) pass");
  }
  // PX4.4 の既定（予測つき PD）
  {
    policy::DeployConfig d = trainedConfig();
    d.tracking.kd = {0.10, 0.10};
    d.tracking.dead_zone_deg = {1.2, 1.2};
    d.tracking.predict_enable = true;
    const auto e = policy::checkContract(meta, d);
    expect(mentions(e, "control.kd") && mentions(e, "control.dead_zone_deg") &&
               mentions(e, "predict_enable") && e.size() == 3,
           "PX4.4 defaults (Kd 0.10, dead zone 1.2, PREDICT=true) are refused (3 errors)");
  }
  // 1 軸だけ違う
  {
    policy::DeployConfig d = trainedConfig();
    d.tracking.kd[control::kPitch] = 0.2;
    expect(mentions(policy::checkContract(meta, d), "control.kd"), "kd differs on one axis");
  }
  // 横の目標、画像の大きさ、可動範囲、案 A、max_step
  {
    policy::DeployConfig d = trainedConfig();
    d.yaw_target_principal = false;
    d.image_w = 1280;
    d.image_h = 720;
    d.tracking.limits[control::kYaw].max_deg = 160.0;
    d.tracking.residual_in_dead_zone = true;
    const auto e = policy::checkContract(meta, d);
    expect(mentions(e, "control.yaw_target") && mentions(e, "camera.size_px") &&
               mentions(e, "rig.x_deg") && mentions(e, "control.residual_in_dead_zone") &&
               e.size() == 4,
           "yaw target, image size, range and residual_in_dead_zone are each refused");
  }
  {
    policy::DeployConfig d = trainedConfig();
    d.tracking.max_step_deg = 2.0;
    const auto e = policy::checkContract(meta, d);
    expect(mentions(e, "control.max_step_deg"), "max_step differs");
  }
  // メタデータの側
  {
    policy::Metadata m = meta;
    m["deployable"] = "false";
    expect(mentions(policy::checkContract(m, trainedConfig()), "deployable"),
           "deployable=false is refused");
  }
  {
    policy::Metadata m = meta;
    m.erase("contract");
    const auto e = policy::checkContract(m, trainedConfig());
    expect(e.size() == 1 && mentions(e, "contract"), "missing contract (old export) is refused");
  }
  {
    policy::Metadata m = meta;
    m["action_mode"] = "delta";
    expect(mentions(policy::checkContract(m, trainedConfig()), "action_mode"),
           "action_mode=delta is refused");
  }
  {
    policy::Metadata m = meta;
    m["obs_spec"] = R"(["yaw_err_deg[t-0]/10"])";
    expect(mentions(policy::checkContract(m, trainedConfig()), "obs_spec"),
           "a different obs_spec is refused");
  }

  std::printf(failed == 0 ? "ALL OK\n" : "%d FAILED\n", failed);
  return failed == 0 ? 0 : 1;
}

#pragma once
// ============================================================
//  residual_policy.hpp — RL の方策（残差型）の ONNX を ONNX Runtime（CPU）で動かす
//
//  ONNX は px-mujoco の python -m pxrl export で書き出したもの（pxrl/export.py）:
//    lstm : 入力 obs [1, N]、h_in [1, H]、c_in [1, H] → 出力 action [1, 2]、h_out、c_out
//    mlp  : 入力 obs [1, N] → 出力 action [1, 2]
//  観測の正規化は ONNX の中に入っている。action は −1〜+1（念のためここでも収める）。
//  LSTM の状態（h, c）はこのクラスが持ち、act() のたびに進める。DETECT に入るたびに reset() で 0
//  に戻す。 観測を作るのは control/residual_obs.hpp、メタデータと px2 の設定の照合は
//  policy/policy_contract.hpp。 推論は 1 スレッド（YOLO の推論と取り合わないように）。
// ============================================================

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "policy/policy_contract.hpp"

namespace policy {

class ResidualPolicy {
public:
  // ONNX を読み、メタデータと入出力の形を確かめる。読めなければ std::runtime_error
  explicit ResidualPolicy(const std::string& onnx_path);
  ~ResidualPolicy();
  ResidualPolicy(const ResidualPolicy&) = delete;
  ResidualPolicy& operator=(const ResidualPolicy&) = delete;

  const Metadata& metadata() const {
    return meta_;
  }
  const PolicyInfo& info() const {
    return info_;
  }

  // LSTM の状態を 0 に戻す（DETECT に入るたび）
  void reset();

  // 観測（info().obs_dim 個）から行動（−1〜+1、横・縦）を出す。LSTM の状態を 1 周期進める
  std::array<double, 2> act(const std::vector<float>& obs);

  // 直近の act() にかかった時間（ms）
  double lastInferMs() const {
    return last_ms_;
  }

private:
  struct Impl; // ONNX Runtime の型をヘッダーに出さない
  std::unique_ptr<Impl> impl_;
  Metadata meta_;
  PolicyInfo info_;
  std::vector<float> h_, c_;
  double last_ms_ = 0.0;
};

} // namespace policy

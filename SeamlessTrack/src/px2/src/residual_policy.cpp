// ============================================================
//  residual_policy.cpp — RL の方策の ONNX を ONNX Runtime（CPU）で動かす
//  使い方とファイルの形は include/policy/residual_policy.hpp。
// ============================================================
#include "policy/residual_policy.hpp"

#include <algorithm>
#include <chrono>
#include <onnxruntime/core/session/onnxruntime_cxx_api.h>
#include <stdexcept>

namespace policy {

struct ResidualPolicy::Impl {
  Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "px2_policy"};
  Ort::SessionOptions opts;
  std::unique_ptr<Ort::Session> session;
  Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
  std::vector<std::string> in_names, out_names;
};

namespace {

std::vector<std::string> names(Ort::Session& s, bool input) {
  Ort::AllocatorWithDefaultOptions alloc;
  const std::size_t n = input ? s.GetInputCount() : s.GetOutputCount();
  std::vector<std::string> v;
  for (std::size_t i = 0; i < n; ++i) {
    Ort::AllocatedStringPtr p =
        input ? s.GetInputNameAllocated(i, alloc) : s.GetOutputNameAllocated(i, alloc);
    v.emplace_back(p.get());
  }
  return v;
}

} // namespace

ResidualPolicy::ResidualPolicy(const std::string& onnx_path) : impl_(std::make_unique<Impl>()) {
  impl_->opts.SetIntraOpNumThreads(1);
  impl_->opts.SetInterOpNumThreads(1);
  impl_->opts.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
  try {
    impl_->session = std::make_unique<Ort::Session>(impl_->env, onnx_path.c_str(), impl_->opts);
  } catch (const Ort::Exception& e) {
    throw std::runtime_error("policy: cannot load ONNX '" + onnx_path + "': " + e.what());
  }
  Ort::Session& s = *impl_->session;

  // メタデータ
  {
    Ort::AllocatorWithDefaultOptions alloc;
    Ort::ModelMetadata md = s.GetModelMetadata();
    for (const Ort::AllocatedStringPtr& k : md.GetCustomMetadataMapKeysAllocated(alloc)) {
      Ort::AllocatedStringPtr v = md.LookupCustomMetadataMapAllocated(k.get(), alloc);
      meta_[k.get()] = v ? std::string(v.get()) : std::string();
    }
  }
  try {
    info_ = readInfo(meta_);
  } catch (const std::exception& e) {
    throw std::runtime_error("policy: " + onnx_path + ": " + e.what() +
                             "（python -m pxrl export で書き出した ONNX か確かめる）");
  }

  // 入出力の名前と形
  impl_->in_names = names(s, true);
  impl_->out_names = names(s, false);
  const bool lstm = info_.arch == "lstm";
  const std::vector<std::string> want_in =
      lstm ? std::vector<std::string>{"obs", "h_in", "c_in"} : std::vector<std::string>{"obs"};
  const std::vector<std::string> want_out =
      lstm ? std::vector<std::string>{"action", "h_out", "c_out"}
           : std::vector<std::string>{"action"};
  if (impl_->in_names != want_in || impl_->out_names != want_out)
    throw std::runtime_error("policy: " + onnx_path +
                             ": inputs/outputs differ from the pxrl export "
                             "(arch " +
                             info_.arch + ")");
  const std::vector<int64_t> obs_shape =
      s.GetInputTypeInfo(0).GetTensorTypeAndShapeInfo().GetShape();
  if (obs_shape.size() != 2 || obs_shape[1] != static_cast<int64_t>(info_.obs_dim))
    throw std::runtime_error("policy: obs input size differs from obs_spec in the metadata");
  if (lstm) {
    const std::vector<int64_t> hs = s.GetInputTypeInfo(1).GetTensorTypeAndShapeInfo().GetShape();
    if (hs.size() != 2 || hs[1] != info_.state_dim)
      throw std::runtime_error("policy: h_in size differs from state_dim in the metadata");
  }
  reset();
}

ResidualPolicy::~ResidualPolicy() = default;

void ResidualPolicy::reset() {
  h_.assign(static_cast<std::size_t>(info_.state_dim), 0.0f);
  c_.assign(static_cast<std::size_t>(info_.state_dim), 0.0f);
}

std::array<double, 2> ResidualPolicy::act(const std::vector<float>& obs) {
  if (obs.size() != info_.obs_dim)
    throw std::invalid_argument("policy: observation size " + std::to_string(obs.size()) +
                                " != " + std::to_string(info_.obs_dim));
  const auto t0 = std::chrono::steady_clock::now();
  Impl& m = *impl_;
  const int64_t obs_shape[2] = {1, static_cast<int64_t>(obs.size())};
  const int64_t st_shape[2] = {1, static_cast<int64_t>(info_.state_dim)};
  std::vector<Ort::Value> in;
  in.push_back(Ort::Value::CreateTensor<float>(m.mem, const_cast<float*>(obs.data()), obs.size(),
                                               obs_shape, 2));
  if (info_.arch == "lstm") {
    in.push_back(Ort::Value::CreateTensor<float>(m.mem, h_.data(), h_.size(), st_shape, 2));
    in.push_back(Ort::Value::CreateTensor<float>(m.mem, c_.data(), c_.size(), st_shape, 2));
  }
  std::vector<const char*> in_names, out_names;
  for (const auto& n : m.in_names)
    in_names.push_back(n.c_str());
  for (const auto& n : m.out_names)
    out_names.push_back(n.c_str());
  std::vector<Ort::Value> out = m.session->Run(Ort::RunOptions{nullptr}, in_names.data(), in.data(),
                                               in.size(), out_names.data(), out_names.size());
  const float* a = out[0].GetTensorData<float>();
  std::array<double, 2> act{std::clamp(static_cast<double>(a[0]), -1.0, 1.0),
                            std::clamp(static_cast<double>(a[1]), -1.0, 1.0)};
  if (info_.arch == "lstm") {
    const float* h = out[1].GetTensorData<float>();
    const float* c = out[2].GetTensorData<float>();
    std::copy(h, h + h_.size(), h_.begin());
    std::copy(c, c + c_.size(), c_.begin());
  }
  last_ms_ =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  return act;
}

} // namespace policy

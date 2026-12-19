// predictive_pd.hpp が px-mujoco の PredictivePD（Python）と同じ値を出すことを確かめる。
//   使い方: predictive_pd_parity tests/data/predictive_pd_golden_default.csv [...]
//   各 CSV は、tests/gen_predictive_pd_golden.py が Python の出力を記録したもの。
//   検出したフレームは update()、しなかったフレームは onMiss() を呼び、出力の差の最大を見る。
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "control/predictive_pd.hpp"

namespace {

std::vector<double> parseRow(const std::string& line) {
  std::vector<double> v;
  std::stringstream ss(line);
  std::string cell;
  while (std::getline(ss, cell, ','))
    v.push_back(std::stod(cell));
  return v;
}

int runCase(const std::string& path) {
  std::ifstream f(path);
  if (!f) {
    std::fprintf(stderr, "cannot open %s\n", path.c_str());
    return 1;
  }
  std::string line;
  std::getline(f, line); // "# lead_s,..." の見出し
  std::getline(f, line); // "# 0.1,150.0,..." の値
  const auto p = parseRow(line.substr(2));
  if (p.size() != 7) {
    std::fprintf(stderr, "%s: bad parameter row\n", path.c_str());
    return 1;
  }
  control::PredictiveParams pp;
  pp.lead_s = p[0];
  pp.accel_sigma = p[1];
  pp.meas_sigma = p[2];
  pp.max_offset_deg = p[3];
  pp.reset_after_s = p[4];
  pp.yaw = p[5] != 0.0;
  pp.pitch = p[6] != 0.0;
  control::PredictivePd pd(pp);

  std::getline(f, line); // 列名
  double max_diff = 0.0;
  int rows = 0, nonzero = 0;
  while (std::getline(f, line)) {
    if (line.empty())
      continue;
    const auto r = parseRow(line); // t, detected, cap_x, cap_y, err_x, err_y, off_x, off_y
    control::PredictiveOffset off;
    if (r[1] != 0.0)
      off = pd.update(r[0], r[2], r[3], r[4], r[5]);
    else
      pd.onMiss(r[0]);
    max_diff = std::fmax(max_diff,
                         std::fmax(std::fabs(off.yaw_deg - r[6]), std::fabs(off.pitch_deg - r[7])));
    nonzero += (r[6] != 0.0 || r[7] != 0.0);
    ++rows;
  }
  const bool ok = rows > 0 && nonzero > rows / 4 && max_diff < 1e-9;
  std::printf("%s: %d rows, %d nonzero offsets, max |C++ - Python| = %.3g  %s\n", path.c_str(),
              rows, nonzero, max_diff, ok ? "OK" : "FAIL");
  return ok ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s golden.csv [golden.csv ...]\n", argv[0]);
    return 2;
  }
  int bad = 0;
  for (int i = 1; i < argc; ++i)
    bad += runCase(argv[i]);
  return bad == 0 ? 0 : 1;
}

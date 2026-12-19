#pragma once
// ============================================================
//  frame_clock.hpp — 1 周期の時刻と、CSV の時間の列の基準
//
//  近い時刻を何回か取っているが、CSV の値を変えないためにそのまま残している。
//  どの時刻がどの列の基準かは、下のコメントのとおり。
//    capture_ms   = t_got − t_iter_end   前の DETECT
//    の周期が終わってから、次のフレームを受け取るまで loop_ms      = t_loop − t_prev_loop DETECT
//    の周期の間隔 frame_age_ms = tp0 − t_capture      撮ってから処理を始めるまで（Detection::tp0）
//    control_ms   = tp4 − tp3            検出のあと、制御・送信・ログにかかった時間
//    time_s       = tp4 − t0（CSV を開いた時刻）
//  注意: DETECT に入った最初の行（first_frame=1）の capture_ms と loop_ms は、WATCH にいた時間を
//        含む（t_iter_end と t_prev_loop は DETECT の中でしか進まないため）。bench/summarize.py は
//        この行を時間の集計から除いている。
//  ROS には依存しない。
// ============================================================

#include <chrono>

namespace control {

struct FrameClock {
  using Clock = std::chrono::steady_clock;
  using TimePoint = Clock::time_point;

  TimePoint t_capture; // フレームを撮った時刻（読み取りスレッドが cap.read() から戻った時刻）
  TimePoint t_got;       // 処理スレッドがフレームを受け取った時刻
  TimePoint t_iter_end;  // 直前の DETECT の周期が終わった時刻
  TimePoint t_loop;      // この DETECT の周期を始めた時刻
  TimePoint t_prev_loop; // 前の DETECT の周期を始めた時刻
  double loop_s = 0.0;   // t_loop − t_prev_loop（秒）

  FrameClock() {
    const TimePoint now = Clock::now();
    t_iter_end = now;
    t_prev_loop = now;
  }

  // フレームを受け取った直後に呼ぶ
  void markGot() {
    t_got = Clock::now();
  }
  // DETECT の周期を始めるときに呼ぶ
  void beginLoop() {
    t_loop = Clock::now();
    loop_s = std::chrono::duration<double>(t_loop - t_prev_loop).count();
    t_prev_loop = t_loop;
  }
  // DETECT の周期の最後に呼ぶ
  void endIteration() {
    t_iter_end = Clock::now();
  }

  double captureMs() const {
    return std::chrono::duration<double, std::milli>(t_got - t_iter_end).count();
  }

  // 時刻を秒にする（予測と見失いの判定で使う基準。steady_clock の起点からの秒）
  static double toSeconds(TimePoint t) {
    return std::chrono::duration<double>(t.time_since_epoch()).count();
  }
};

} // namespace control

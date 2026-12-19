// ============================================================
//  main.cpp — px2 の実行ファイル
//    px2 ノード（検出 + 制御。px2_node.h）
//    px3 ノード（サーボ + PIR。px2 と同じプロセス。パラメータは px2 経由で受け取る）
//    watch_node は別プロセス（px3 パッケージ）
// ============================================================
#include <iostream>
#include <memory>

#include "px2_node.h"
#include "px3/px3_servo_node.h"

int main(int argc, char* argv[]) {
  rclcpp::init(argc, argv);
  try {
    // px2 を先に作る。launch のパラメータは px2 にだけ届くので、
    // px3 用の値（serial_port / baudrate / x_center_deg / y_center_deg / pir_pin）は
    // px2 から受け取って px3 に渡す。
    // px3 は use_global_arguments(false) のまま（launch の __node:=px2 で名前が変わるのを防ぐ）。
    auto px2_node = std::make_shared<px2::Px2Node>();
    auto px3_node = std::make_shared<px3_embedded::Px3ServoNode>(
        rclcpp::NodeOptions().use_global_arguments(false).parameter_overrides(
            px2_node->px3ParameterOverrides()));

    rclcpp::executors::MultiThreadedExecutor exec(rclcpp::ExecutorOptions(), 4);
    exec.add_node(px3_node);
    exec.add_node(px2_node);
    exec.spin();

  } catch (const std::exception& e) {
    std::cerr << "Fatal: " << e.what() << std::endl;
  }
  rclcpp::shutdown();
  return 0;
}

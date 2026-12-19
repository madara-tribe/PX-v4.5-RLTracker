cmake_minimum_required(VERSION 3.8)
project(px2)

if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(std_msgs REQUIRED)
find_package(ament_index_cpp REQUIRED)
find_package(custom_msgs REQUIRED)
find_package(px3 REQUIRED)

find_package(OpenCV REQUIRED COMPONENTS
  core
  imgproc
  imgcodecs
  videoio
  highgui
  dnn
  video
  tracking
)

# The CI workflow installs the ONNX Runtime binary SDK under /usr/local.
# yolo_inference.h includes:
#   <onnxruntime/core/session/onnxruntime_cxx_api.h>
# Therefore the include root must contain the "onnxruntime/core/session" tree.
find_path(
  ONNX_RUNTIME_INCLUDE_DIR
  NAMES onnxruntime/core/session/onnxruntime_cxx_api.h
  HINTS
    /usr/local/include
    /usr/include
)

find_library(
  ONNX_RUNTIME_LIB
  NAMES onnxruntime
  HINTS
    /usr/local/lib
    /usr/local/lib64
    /usr/lib
    /usr/lib/x86_64-linux-gnu
)

if(NOT ONNX_RUNTIME_INCLUDE_DIR)
  message(FATAL_ERROR "ONNX Runtime header not found: onnxruntime/core/session/onnxruntime_cxx_api.h")
endif()

if(NOT ONNX_RUNTIME_LIB)
  message(FATAL_ERROR "ONNX Runtime library not found: libonnxruntime.so")
endif()

# ---- TensorRT（JetPack に同梱）。見つかったときだけ provider "trt" を有効にする ----
option(PX_ENABLE_TENSORRT "Build native TensorRT backend (provider trt)" ON)
set(PX_TRT_SOURCES "")
set(PX_TRT_LIBS "")
set(PX_TRT_INCLUDES "")
if(PX_ENABLE_TENSORRT)
  find_package(CUDAToolkit QUIET)
  find_path(TENSORRT_INCLUDE_DIR NvInfer.h
    HINTS /usr/include/aarch64-linux-gnu /usr/include/x86_64-linux-gnu
          /usr/local/TensorRT/include /usr/include)
  find_library(TENSORRT_NVINFER nvinfer
    HINTS /usr/lib/aarch64-linux-gnu /usr/lib/x86_64-linux-gnu /usr/local/TensorRT/lib)
  find_library(TENSORRT_ONNXPARSER nvonnxparser
    HINTS /usr/lib/aarch64-linux-gnu /usr/lib/x86_64-linux-gnu /usr/local/TensorRT/lib)
  if(CUDAToolkit_FOUND AND TENSORRT_INCLUDE_DIR AND TENSORRT_NVINFER AND TENSORRT_ONNXPARSER)
    message(STATUS "px2: TensorRT enabled (${TENSORRT_NVINFER})")
    set(PX_TRT_SOURCES src/trt_engine.cpp)
    set(PX_TRT_LIBS ${TENSORRT_NVINFER} ${TENSORRT_ONNXPARSER} CUDA::cudart)
    set(PX_TRT_INCLUDES ${TENSORRT_INCLUDE_DIR} ${CUDAToolkit_INCLUDE_DIRS})
    add_compile_definitions(PX_WITH_TENSORRT)
  else()
    message(WARNING "px2: TensorRT/CUDA not found -> provider 'trt' disabled")
  endif()
endif()

add_executable(${PROJECT_NAME}
  src/main.cpp
  src/px2_node.cpp
  src/px2_params.cpp
  src/yolo_inference.cpp
  src/residual_policy.cpp
  ${PX_TRT_SOURCES}
)

target_compile_features(${PROJECT_NAME} PUBLIC cxx_std_17)

target_include_directories(${PROJECT_NAME} PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${ONNX_RUNTIME_INCLUDE_DIR}
  ${OpenCV_INCLUDE_DIRS}
)
if(PX_TRT_INCLUDES)
  target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE ${PX_TRT_INCLUDES})
endif()

target_link_libraries(${PROJECT_NAME}
  ${ONNX_RUNTIME_LIB}
  ${OpenCV_LIBS}
  ${PX_TRT_LIBS}
  ament_index_cpp::ament_index_cpp
)

ament_target_dependencies(${PROJECT_NAME}
  rclcpp
  std_msgs
  ament_index_cpp
  custom_msgs
  px3
)

# ---- オフライン計測ツール（ROS 不要。px2 と同じ YoloDetect を使う）----
add_executable(bench_yolo
  src/tools/bench_yolo.cpp
  src/yolo_inference.cpp
  ${PX_TRT_SOURCES}
)
target_compile_features(bench_yolo PUBLIC cxx_std_17)
target_include_directories(bench_yolo PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${ONNX_RUNTIME_INCLUDE_DIR}
  ${OpenCV_INCLUDE_DIRS}
)
if(PX_TRT_INCLUDES)
  target_include_directories(bench_yolo SYSTEM PRIVATE ${PX_TRT_INCLUDES})
endif()
target_link_libraries(bench_yolo
  ${ONNX_RUNTIME_LIB}
  ${OpenCV_LIBS}
  ${PX_TRT_LIBS}
)

install(
  TARGETS ${PROJECT_NAME} bench_yolo
  DESTINATION lib/${PROJECT_NAME}
)

install(
  DIRECTORY data/
  DESTINATION share/${PROJECT_NAME}/data
)

install(
  DIRECTORY weights/
  DESTINATION share/${PROJECT_NAME}/weights
)

# ---- テスト（ROS / OpenCV 不要。colcon test で動く）----
#   predictive_pd_parity : 予測つき PD が Python（px-mujoco の PredictivePD）と同じ値を出す
#   tracking_replay      : 実機の記録（docs/data/real/）を制御に流し直し、記録と同じ指令角が出る
#   timing_csv_format    : 計測 CSV の見出しと 1 行の書き方が以前と同じ（PX4.5 で足した 7 列も）
#   policy_contract_check: 方策のメタデータと px2 の設定の照合（PX4.5 の 4-4）
#   policy_replay_*      : 方策を使ったときに、観測・行動・補正・指令角が Python と同じ（PX4.5 の 4-5）。
#                          policy_replay_real_scale0 は実機の記録（docs/data/real/2026-12-16）で、C++ どうし
#                          正解データは px-mujoco（シミュレーター。非公開）の tools/gen_policy_golden.py が作る
#                          （tests/data/policy_*）。policy_replay_real_scale03/05/10 は補正でサーボを動かした記録（2026-12-19）
if(BUILD_TESTING)
  enable_testing()
  add_executable(predictive_pd_parity tests/predictive_pd_parity.cpp)
  target_compile_features(predictive_pd_parity PUBLIC cxx_std_17)
  target_include_directories(predictive_pd_parity PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  file(GLOB PX_PRED_GOLDEN ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/predictive_pd_golden_*.csv)
  add_test(NAME predictive_pd_parity COMMAND predictive_pd_parity ${PX_PRED_GOLDEN})

  add_executable(tracking_replay tests/tracking_replay.cpp)
  target_compile_features(tracking_replay PUBLIC cxx_std_17)
  target_include_directories(tracking_replay PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  set(PX_REAL ${CMAKE_CURRENT_SOURCE_DIR}/../../../docs/data/real)
  file(GLOB PX_REAL_PD ${PX_REAL}/2026-12-01/live_*.csv ${PX_REAL}/2026-12-11/live_*.csv)
  file(GLOB PX_REAL_FIN ${PX_REAL}/2026-12-11/fin_*.csv)
  file(GLOB PX_REAL_PRED12 ${PX_REAL}/2026-12-11/pred12_*.csv)
  file(GLOB PX_REAL_PRED18 ${PX_REAL}/2026-12-11/pred_s*.csv)
  if(PX_REAL_PD)
    add_test(NAME tracking_replay_pd COMMAND tracking_replay --mode pd ${PX_REAL_PD})
    add_test(NAME tracking_replay_predict_default
             COMMAND tracking_replay --mode pred --lead 0.12 --yaw-only ${PX_REAL_FIN})
    add_test(NAME tracking_replay_predict_012
             COMMAND tracking_replay --mode pred --lead 0.12 --tol 0.5 ${PX_REAL_PRED12})
    add_test(NAME tracking_replay_predict_018
             COMMAND tracking_replay --mode pred --lead 0.18 --tol 0.5 --max-mismatch 1
                     ${PX_REAL_PRED18})
  else()
    message(STATUS "px2: docs/data/real が見つからないので tracking_replay を登録しない")
  endif()

  add_executable(timing_csv_format tests/timing_csv_format.cpp)
  target_compile_features(timing_csv_format PUBLIC cxx_std_17)
  target_include_directories(timing_csv_format PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_test(NAME timing_csv_format COMMAND timing_csv_format)

  # ---- RL の方策（PX4.5）----
  set(PX_POLICY_META ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/policy_v2_s1.meta.tsv)
  set(PX_POLICY_ONNX ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/policy_v2_s1.onnx)
  file(GLOB PX_POLICY_GOLDEN ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/policy_golden_*.csv)

  add_executable(policy_contract_check tests/policy_contract_check.cpp)
  target_compile_features(policy_contract_check PUBLIC cxx_std_17)
  target_include_directories(policy_contract_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_test(NAME policy_contract_check COMMAND policy_contract_check ${PX_POLICY_META})

  add_executable(policy_replay tests/policy_replay.cpp src/residual_policy.cpp)
  target_compile_features(policy_replay PUBLIC cxx_std_17)
  target_compile_definitions(policy_replay PRIVATE PX_POLICY_ORT)
  target_include_directories(policy_replay PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include ${ONNX_RUNTIME_INCLUDE_DIR})
  target_link_libraries(policy_replay ${ONNX_RUNTIME_LIB})
  if(PX_POLICY_GOLDEN)
    # 観測と制御（CSV の行動を使う。ONNX Runtime の推論は通さない）
    add_test(NAME policy_replay_obs_control
             COMMAND policy_replay --meta ${PX_POLICY_META} ${PX_POLICY_GOLDEN})
    # 方策の推論も C++（ONNX Runtime）で行う
    add_test(NAME policy_replay_onnx
             COMMAND policy_replay --policy ${PX_POLICY_ONNX} ${PX_POLICY_GOLDEN})
    # 壊れた方策（ONNX でないファイル）は読まずに止まる（px2 は起動を止める）
    add_test(NAME policy_rejects_broken_onnx
             COMMAND policy_replay --policy ${PX_POLICY_META} ${PX_POLICY_GOLDEN})
    set_tests_properties(policy_rejects_broken_onnx PROPERTIES WILL_FAIL TRUE)
  else()
    message(STATUS "px2: tests/data/policy_golden_*.csv が無いので policy_replay を登録しない")
  endif()
  # 実機の記録（PX4.5、2026-12-16。docs/data/real/README.md）。方策を補正 0 で動かした記録で、
  # 記録の入力から C++ で作り直した行動が実機の行動と同じか（追跡 6 回の rl0_re_b を含む）
  file(GLOB PX_REAL_RL0 ${PX_REAL}/2026-12-16/rl0_*.csv)
  file(GLOB PX_REAL_FIN45 ${PX_REAL}/2026-12-16/fin_*.csv)
  if(PX_REAL_RL0)
    add_test(NAME tracking_replay_px45_rl0 COMMAND tracking_replay --mode pd ${PX_REAL_RL0})
    add_test(NAME tracking_replay_px45_default
             COMMAND tracking_replay --mode pred --lead 0.12 --yaw-only ${PX_REAL_FIN45})
    add_test(NAME policy_replay_real_scale0
             COMMAND policy_replay --policy ${PX_POLICY_ONNX} --scale 0 --tol-act 1e-4
                     --tol-cmd 1e-3 ${PX_REAL_RL0})
  endif() # docs/data/real が無い（コンテナの中）ときは、上の tracking_replay と同じく登録しない
  # 実機の記録（PX4.5 の段階 5、2026-12-19）。PD・予測つき PD は全部、RL は流し直しが合う記録だけ。
  # RL の残りは、CSV の指令角が有効数字 6 桁のため .5 の境目で整数の指令が分かれる（docs/data/real/README.md）
  set(PX_R19 ${PX_REAL}/2026-12-19)
  file(GLOB PX_R19_PD ${PX_R19}/live_*.csv ${PX_R19}/rl0_*.csv)
  file(GLOB PX_R19_FIN ${PX_R19}/fin_*.csv)
  if(PX_R19_PD)
    add_test(NAME tracking_replay_px45_stage5_pd COMMAND tracking_replay --mode pd ${PX_R19_PD})
    add_test(NAME tracking_replay_px45_stage5_default
             COMMAND tracking_replay --mode pred --lead 0.12 --yaw-only ${PX_R19_FIN})
    add_test(NAME policy_replay_real_scale03
             COMMAND policy_replay --policy ${PX_POLICY_ONNX} --scale 0.3 --tol-act 1e-4
                     --tol-cmd 1e-3 ${PX_R19}/rl03_s1_a.csv ${PX_R19}/rl03_s2_a.csv)
    add_test(NAME policy_replay_real_scale05
             COMMAND policy_replay --policy ${PX_POLICY_ONNX} --scale 0.5 --tol-act 1e-4
                     --tol-cmd 1e-3 ${PX_R19}/rl05_s1_a.csv ${PX_R19}/rl05_s2_a.csv)
    add_test(NAME policy_replay_real_scale10
             COMMAND policy_replay --policy ${PX_POLICY_ONNX} --scale 1.0 --tol-act 1e-4
                     --tol-cmd 1e-3 ${PX_R19}/rl_s1_a.csv ${PX_R19}/rl_s1_c.csv
                     ${PX_R19}/rl_s2_a.csv)
  endif()
endif()

ament_package()

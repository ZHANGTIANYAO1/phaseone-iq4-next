# 可选的离线人眼复核

仅适用于 AArch64 NEON。根 CMakeLists.txt 在启用测试后加入 `include(cmake/live.cmake)`。不设置 `IQ4_YUNET_MODEL` 时跳过本模块，不下载文件。源码包不含图像、模型或生成权重。

用户自行提供 [OpenCV Zoo 的 YuNet 2023mar](https://github.com/opencv/opencv_zoo/blob/48b10fa505aeb51fbd127fc60a5c660040e823b7/models/face_detection_yunet/face_detection_yunet_2023mar.onnx) 的实际 ONNX 文件。原模型版权和许可见 [YuNet MIT 声明](YuNet-LICENSE)。SHA-256 为 `8f2383e4dd3cfbb4553ea8718107fc0423210dc964f9f4280604804ed2552fa4`。构建工具使用 Python、OpenCV 与 NumPy，已验证 Python 3.11、OpenCV 4.12.0、NumPy 2.2.6。脚本核对模型、53 层卷积和 53,104 个参数，并验证生成文件哈希。C 运行时不使用 Python 或 OpenCV。

在发布根目录执行，先把环境变量 YUNET 指向本地 ONNX 文件。

```sh
cmake -S . -B build-live -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DPython3_EXECUTABLE="$(command -v python3)" -DIQ4_YUNET_MODEL="$YUNET"
cmake --build build-live --target check_live
ctest --test-dir build-live -R '^check_live$' -V
```

生成的 weights.inc、静态库与可执行文件含权重，请将构建目录留在本地。对外接口使用 [iq4lv.h](live/iq4lv.h) 的 iq4lv 系列。输入为正向、未镜像的 1024×764 RGB24 帧。测试只验证空白帧拒绝和截短帧校验。单帧提示不能确认合焦，序列复核依赖外部验证的镜头位置、曝光时钟与帧关联。没有相机或镜头驱动。

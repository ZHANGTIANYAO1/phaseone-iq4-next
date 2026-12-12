# 验证记录 · Validation

本次在 macOS ARM64 主机执行。测试对象为离线源码快照，未接入后背、XF 或镜头。

The results below describe host tests and synthetic fixtures. They do not establish camera performance or recovery safety.

| 范围 / Scope | 结果 / Result | 证据限制 / Limits |
|---|---|---|
| Python | 231 项通过，覆盖 7 组测试 | 122 项 AF 基础测试及 109 项标定、曝光、流水线与时钟测试 |
| CTest | 完整可选配置 14 项通过 | ARM64 主机，含本地上游源码和外部 YuNet 模型 |
| 菜单 / Menu | 89 个场景，89 次独立进程回读 | 实际临时文件与模拟原生菜单。通知失败后隔离，禁止继续处理新旧拍摄任务 |
| RAW | 四相位直方图、阈值和非整块尾部 | 1669、64887、65532 为研究用码值。需要真实平场与暗场才能作曝光建议 |
| XF | 独立包围参考、超时、时钟和镜头安定边界 | 首次合焦确认与拍摄画面命中单独统计。尚无真实 HAP 代际、镜头行程或时延结论 |
| 上游 / Upstream | 288 个路由组合及 6 个容量场景，另测拍摄控制 | 摄影任务及融合静态库通过编译。图像和视频适配源文件未加入默认测试 |

## 完整可选配置 / Optional configuration

先阅读[外部输入](../third_party/README.md)。以下命令使用本地源码和实际 ONNX 文件，额外需要 C++17、Python OpenCV 和 NumPy。模型由调用者提供，仅在构建目录生成权重。

```sh
cmake -S . -B build/full -DCMAKE_BUILD_TYPE=Release \
  -DIQ4_NEXT_MENU_TESTS=ON -DIQ4_USE_ASM=ON \
  -DIQ4_W76_DIR="$W76" -DIQ4_YUNET_MODEL="$YUNET" \
  -DPython3_EXECUTABLE="$(command -v python3)"
cmake --build build/full --parallel
(cd build/full && ctest --output-on-failure)
python3 -B tools/test.py
```

## 接入前的检查 / Before native integration

1. 分开测量输入、后台保存、刷新、首张可见及下一张可拍的延迟。提交时间不代表完成时间。
2. 对每个镜头与 HAP 组合记录明暗、远近双向、合焦及曝光时刻。镜头位置和光学曝光须有独立依据。
3. 用固定光照的成对暗场、平场和灰阶验证各 ISO 及温度。曝光时钟未经证明时，照片去抖保持旁路。
4. 在匹配的原厂应用上单独验证菜单可见性、故障恢复、锁屏、重启和原片完整性。逐项验证 USB-C NCM、原生 USB、iPad 联机和深色启动画面。
5. 新固件的构建、恢复演练和实机验收均未完成。请勿将此仓库中的产物写入设备。

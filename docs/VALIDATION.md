# 验证记录 · Validation

## 2026-12-18 · 公开源码 / Public source

| 来源 / Evidence | 记录 / Observation | 如何复核 / How to check |
|---|---|---|
| macOS ARM64 | 237 Python tests across 8 suites, 33 CTest checks. Release build with `IQ4_NEXT_MENU_TESTS=ON` | [中文命令](../README.md#构建与测试) · [English commands](../README.en.md#build-and-test) |
| 模拟对焦 / Synthetic AF | 18 reference frames and 10 AF trials. Four hits, two misses, four unknown | [Run the demo](../README.en.md#quick-start) · [Plotter](../tools/plot_focus.py) |
| ARM Linux 4.19 / QEMU | 31 samples over 30.002 s. Sampling cost p50 3.506 ms, p95 4.433 ms | [Guest trace](../src/telemetry/qemu-example.txt) · [Reader](../src/telemetry/trace.py) |
| XF + IQ4 / RC85 B | 后背新增菜单可见，两张脱机照片尚不能确认同眼合焦。Menu visibility confirmed. Eye focus and AFr preview alignment remain unresolved. | 工程实机观察，仅提供摘要。Hardware observations only. Original captures remain private. |

RC92 的快捷栏为设计图。这个公开快照不含机内安装包或原厂应用。图标、合焦音和菜单开关都无法独立证明眼部合焦或防抖有效。

The [RC92 toolbar](assets/toolbar.svg) illustrates the design. Its third item differs from the one seen on RC85. To verify eye focus, match the selected eye after recomposition and measure local sharpness on the original capture.

### 高感与曝光 / Gain and exposure

[光子转移估计](../src/iq4-next-af/calibration/photon_transfer.py)接收同一 ISO、曝光、温度和读出模式下的重复暗场与平场对。每个 CFA 相位分别计算有效增益和暗场总噪声。仅凭 DN 噪声的变化不能判断是否存在双转换增益。

Each row contains the mean signal and half the variance of a matched frame difference. The estimator resamples whole frame pairs within each illumination level. See the [synthetic example](../src/iq4-next-af/calibration/test_photon_transfer.py). A lower digital noise value alone cannot confirm a sensor conversion-gain switch.

[运动时序](../src/exposure-timing/)区分传感器采样时刻、批次到达时间和真实透光时窗。测试使用合成时钟和运动数据。Exposure tests reject batch receipt timestamps as optical timing. These fixtures cannot establish the correction achieved in a real photograph.

### 存储与性能 / Storage and profiling

```sh
python src/telemetry/trace.py src/telemetry/qemu-example.txt
```

这个命令计算记录器自身的采样耗时。没有可靠样本时，频率、功耗、卡忙和快门延迟都不能据此推断。

The timing percentiles measure the cost of collecting each sample. The guest trace has no native camera state or measured energy.

[容量实验数据 / Capacity data](storage-qemu.csv) · [对比图 / Chart](assets/storage.svg)

| Variant | Time (ms) | Read requests | Sectors read | Free clusters |
|---|---:|---:|---:|---:|
| Stock | 6,037.580 | 476,720 | 476,720 | 60,912,663 |
| RC91 | 4,619.520 | 215,606 | 476,726 | 60,912,663 |
| RC92 | 3,328.032 | 1,870 | 476,727 | 60,912,663 |

每种方案各用一个新建的 2 TB 稀疏 FAT32 卷，簇大小 32 KiB，单核 QEMU Cortex-A53。三组容量输出逐字节一致。每组只有一次观察。真实卡的首拍时间、峰值内存和能耗需要另外测量。

Each variant ran once on a fresh simulated volume. RC91 requested bounded read-ahead. RC92 overlapped read-ahead with the capacity query. The public [range calculator](../src/storage/fat_range.c) checks geometry only. The measurements come from separate engineering builds. Rebuilding this repository alone cannot reproduce the full QEMU environment.

### 菜单资料 / Menu notes

[按键释放 / Release](MENU_TURN.md) · [输入 / Input](MENU_INPUT.md) · [菜单会话 / Session](MENU_SESSION.md) · [通知队列 / Queue](MENU_QUEUE.md)

## 历史记录 / Earlier snapshot

下表保留早期的可选配置结果，测试范围和上方不同。The optional build below used additional local dependencies and an earlier test suite.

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
5. 此仓库的编译产物仅供主机实验，不能用于后背升级或恢复。

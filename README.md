<p align="center">
  <img src="docs/assets/hero.svg" width="100%" alt="IQ4 Next · Phase One IQ4 150MP 独立影像研究">
</p>

<p align="center">
  <strong>中文</strong> · <a href="README.en.md">English</a>　|　
  <a href="#快速开始">快速开始</a> · <a href="docs/VALIDATION.md">实验与验证</a> · <a href="CHANGELOG.md">更新记录</a> · <a href="licenses/README.md">许可</a>
</p>

# IQ4 Next

**听到合焦音，眼睛就一定清晰吗？** IQ4 Next 把 XF 机身的合焦信号、镜头位置和照片里的清晰度分开记录，让你逐帧比较。只用电脑就能跑完一次往返对焦实验。

本项目围绕 **Phase One IQ4 150MP、XF 和 LS 镜头**，以 6.04 为研究基线，也关注 X‑Shutter。这里提供可复现的离线代码、模拟数据和实验说明。仓库不含可刷写固件。

## 快速开始

准备好 Git 和 Python 3.10+。在 macOS 或 Linux 终端执行以下命令，无需相机、照片或模型权重。

```sh
git clone https://github.com/ZHANGTIANYAO1/phaseone-iq4-next.git
cd phaseone-iq4-next
python3 -m venv .venv
. .venv/bin/activate
python -m pip install -r requirements.txt
python -B src/iq4-next-af/af.py demo --output build/demo01
python tools/plot_focus.py build/demo01/analysis/scores.csv build/demo01/focus.svg
```

打开 `build/demo01/focus.svg`。图中的每个点代表一帧，分数越高，测量区域的细节越清晰。再次运行时，请换用新目录，例如 `build/demo02`。

![模拟往返扫焦。由近至远在位置 5 达到峰值，由远至近在位置 6 达到峰值。](docs/assets/focus.svg)

**如何读图**　绿色实线从近处开始，橙色虚线从远处开始。两次扫焦的峰值分别在位置 **5** 和 **6**。演示特意设置了这个差异，用来说明为什么两个方向需要各自的参考点。

另有 10 次模拟对焦记录，4 次命中、2 次未命中、4 次无法判定。打开 `build/demo01/analysis/report.json` 可查看明细。真实镜头的命中率需要单独测量。

## 从取景到成片

<table>
<tr>
<td width="32%" align="center"><img src="docs/assets/toolbar.svg" width="240" alt="RC92 右侧快捷栏中英文设计示意，半按识眼、照片防抖、选眼后半按"></td>
<td>
<strong>XF 光学取景与 AFr 重构图</strong>
<p>后背预选眼睛，摄影师把目标眼放进中央对焦框。XF 负责单次对焦与原厂合焦音。保持半按重新构图后，拍下照片，再从成片复核同一只眼。</p>
<p>左图是 RC92 的中英菜单设计。第一项进入识眼待命，第三项先选眼再交给 XF。中间的照片防抖有独立开关。</p>
<strong>实机记录</strong>　RC85 已在后背显示扩展菜单。两次脱机拍摄仍不足以确认焦点落在目标眼，也未证实 AFr 预览框与眼位重合。
</td>
</tr>
</table>

## 你可以研究什么

| 问题 | 代码与数据 |
|---|---|
| 如何区分合焦、对准目标眼和快门延迟？ | [XF 扫焦与复核](src/iq4-next-af/iq4af/) · [首焦、命中率与重复性](src/iq4-next-af/xf_trials/) · [可选人眼检测](src/iq4-live/README.md) |
| 高 ISO 下，信号增益和噪声分别变了多少？ | [四相位光子转移曲线](src/iq4-next-af/calibration/photon_transfer.py) · [黑电平、温度与增益](src/iq4-next-af/calibration/) · [ETTR 曝光](src/iq4-next-af/ettr/) |
| 能否只统计曝光期间的手抖，排除重构图？ | [光学时窗与陀螺仪时钟](src/exposure-timing/) · [同步实验](src/iq4-next-af/optical_sync/) · [预览防抖](src/iq4-liveview-eis/) |
| 切换中英菜单、退出再进入时，设置能正确保存吗？ | [菜单会话](docs/MENU_SESSION.md) · [按键处理](docs/MENU_INPUT.md) · [刷新队列](docs/MENU_QUEUE.md) |
| 大容量卡的首次查询慢在哪里？ | [FAT32 表范围](src/storage/) · [性能记录解析](src/telemetry/) · [USB-C NCM 编解码](src/ffs-ncm/) |

## 一次 2 TB 容量查询实验

![ARM 单次模拟查询。原始方案 6037.6 毫秒，RC91 为 4619.5 毫秒，RC92 为 3328.0 毫秒。](docs/assets/storage.svg)

三次查询得到相同的可用空间。RC92 把分散的读取合并为较少的请求，总读取量几乎不变。每种方案只在 QEMU 里跑了一次，真实卡上的首拍时间和能耗仍待测量。[查看原始计数](docs/storage-qemu.csv) · [实验条件与证据范围](docs/VALIDATION.md)

## 构建与测试

激活上面的虚拟环境，另备 CMake 3.16+ 和 C11 编译器。在 64 位 POSIX 环境中执行。

```sh
python -B tools/test.py
cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Release -DIQ4_NEXT_MENU_TESTS=ON
cmake --build build/host --parallel
(cd build/host && ctest --output-on-failure)
```

本次在 macOS ARM64 上通过了 **237 项 Python 测试和 33 项 CTest**。AArch64 可选 `-DIQ4_USE_ASM=ON`。[更多离线实验](src/iq4-next-af/OFFLINE_DATA.md) · [可选外部依赖](third_party/README.md)

## 参与和许可

欢迎通过 [Issues](https://github.com/ZHANGTIANYAO1/phaseone-iq4-next/issues) 提交可复现的问题。请写明系统、代码版本、命令、预期和实际结果。优先附合成样本，避免上传人像、序列号、原片和厂商固件。

本项目独立于 Phase One。感谢 [William76S 的 IQ4 扩展](https://github.com/William76S/phaseone-iq4-firmware-extension)提供功能对照。各组件保留各自的许可，详见[许可说明](licenses/README.md)。

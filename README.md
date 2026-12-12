# IQ4 Next

[菜单通知队列](docs/MENU_QUEUE.md)的主机测试覆盖刷新合并、忙时重试和菜单关闭后的迟到通知。

[菜单会话回归](docs/MENU_SESSION.md)覆盖按下回调期间输入改变、错误菜单对象及网络确认后的按键处理。

[菜单按键与刷新回归](docs/MENU_INPUT.md)覆盖松开迟到、返回键、长按和刷新重试。仅供主机测试。

[按键释放后的刷新](docs/MENU_TURN.md)验证每次变更最多通知一次，并检查回调重入和空闲重试。

本期优先修复首次切换和返回键。已有多帧实验保留归档，本期不研发多帧融合。

**Phase One IQ4 150MP · XF + LS · X‑Shutter**

[English](README.en.md) · [变更记录](CHANGELOG.md) · [测试与证据](docs/VALIDATION.md) · [组件许可](licenses/README.md)

面向 6.04 分支的离线研发源码。可以在电脑上回放焦点序列、核对 RAW 四相位统计、测试菜单故障恢复，并用模拟数据检查防抖和曝光同步。**本仓库没有可刷写固件，尚未完成后背验收。**

## 从一次对焦开始

安装 Python 3.10 或以上版本和 NumPy，在项目根目录运行。演示不需要相机或照片，每次使用新的输出目录。

```sh
python3 -m pip install -r requirements.txt
python3 -B src/iq4-next-af/af.py demo --output build/iq4-next-af/demo01
```

演示生成 18 帧焦点包围和 10 次候选记录，其中 2 次超时。查看 `demo01/analysis/`，可区分机身合焦信号、镜头位置和画面清晰度。模拟数据不能说明真实镜头的命中率。

## 功能与边界

| 模块 | 源码与验证内容 |
|---|---|
| [XF 自动对焦](src/iq4-next-af/iq4af/) | 固定区域清晰度、往返扫焦、焦点偏移、回位复核、首焦和快门延迟分位数 |
| [自动选眼](src/iq4-next-af/eye_pick.c) · [取景复核](src/iq4-live/) | 无左右偏好。已有有效像素数时优先选较大者，缺失或同量时比较独立置信度，无法分辨则放弃。可选 RGB 路径复用同一次检测 |
| [中英菜单](src/iq4-next-af/menu_next/) | USB-C 网络偏好、预览防抖、快门音效、照片防抖和高感降噪。写盘与刷新分离，故障撤销处理许可，深色启动画面保持固定 |
| [RAW 与曝光](src/iq4-next-af/OFFLINE_DATA.md) | 分相直方图、黑位与温度模型、增益和噪声拟合、受高光与运动约束的模拟 ETTR |
| [图像处理](src/iq4-unified/noise/) · [多帧融合](src/iq4-next-af/burst/) | 细节降噪、FFT、2–4 帧配准融合、预览变换。实际曝光时钟和镜头运动仍需采集 |
| [USB-C NCM](src/ffs-ncm/) | 仅检查 NTB16 数据块编解码和偏好。实机枚举、原生 USB 与 iPad 联机待测 |
| [上游对照](cmake/upstream.cmake) | 可选接入 William76S 7.6.7 源码，在主机检查存储路由、容量、白平衡、变焦、透视、画幅和旋律 |

## 编译与测试

使用 64 位 POSIX 环境、C11 编译器、pthread、CMake 3.16+ 和 Python。已在 macOS ARM64 运行。按上述步骤安装 NumPy 后执行以下命令。

```sh
cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Release -DIQ4_NEXT_MENU_TESTS=ON
cmake --build build/host --parallel
(cd build/host && ctest --output-on-failure)
python3 -B tools/test.py
```

AArch64 可另加 `-DIQ4_USE_ASM=ON`。可选的[人眼复核](src/iq4-live/README.md)和[上游对照](third_party/README.md)使用本地输入，构建过程不自动下载。查看[离线数据说明](src/iq4-next-af/OFFLINE_DATA.md)获取标定、流水线和 XF 模拟命令。

## 项目状态

[William76S 的扩展项目](https://github.com/William76S/phaseone-iq4-firmware-extension)是功能对照。其 7.6.7 源码基于 6.03.21，本项目以 6.04 为研发目标。当前尚未完成原厂 LinuxApp 绑定、全部功能移植、App33 闪退的实机回归或升级恢复验证。

本仓库只收录可分享的研究源码、说明和合成测试。原厂固件、设备读回、原片、校准记录、模型权重和私人日志留在仓库之外。

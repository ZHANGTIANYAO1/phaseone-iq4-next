# 离线标定、测光与时间分析

所有示例均生成模拟输入，不需要相机、历史报告或照片。使用 Python 3.10+ 和 NumPy 1.22+。XF 对时依赖同级 `iq4af` 目录内的 `windows.py`、`return_window.py`、`latency.py` 及包初始化文件。光学同步只复用对时逻辑和本地三轴旋转校验。

## 运行测试

从仓库根目录执行。各组使用独立 Python 进程，以免不同目录的同名模块互相干扰。请保持 Python 断言开启。

```sh
cd src/iq4-next-af
for d in calibration ettr pipeline xf_timing xf_trials optical_sync
do
    python3 -B -m unittest discover -s "$d" || exit 1
done
```

## 生成示例

在同一目录执行。每个命令创建新的输出子目录。运行时生成的报告可能包含本机输入路径，应保留在工作目录之外。

```sh
out=$(mktemp -d "${TMPDIR:-/tmp}/iq4-data.XXXXXXXX")
echo "$out"
python3 -B calibration/simulate.py --output "$out/frames"
python3 -B calibration/calibration.py validate --manifest "$out/frames/manifest.json" --output "$out/check"
python3 -B calibration/calibration.py analyze --manifest "$out/frames/manifest.json" --output "$out/stats"
python3 -B ettr/ettr.py --output "$out/ettr"
python3 -B pipeline/analyze.py --example --output "$out/pipeline"
python3 -B xf_timing/demo.py --output "$out/clocks"
python3 -B xf_trials/demo.py --output "$out/trials"
python3 -B optical_sync/demo.py --output "$out/optical"
```

| 模块 | 输出与判定边界 |
|---|---|
| calibration | 12 档 ISO、两个温度点、成对暗场、八级平场和灰阶。检查来源、曝光区间、照度、温度、CFA 相位和配对完整性，输出四相位均值、差分方差和拟合。此版本拒绝非模拟清单。 |
| ettr | 独立生成标定数据并复算统计。按四相位高光、运动上限和光学时长区间保留 1/3 EV，单步最多加 1 EV。缺失条件、剪切或非模拟输入时不给出增曝值。 |
| pipeline | 分开计算阶段重叠、未归属时长、丢帧和 p50/p95。缺失样本留在分母，模拟耗时不代表设备性能。 |
| xf_timing | 由成对时钟锚点和漂移约束映射时间区间。拒绝矛盾锚点、外推和不可证的事件顺序。 |
| xf_trials | 近至远、远至近与低照度搜索共 18 次模拟试验。区分首次确认、拍摄确认、独立图像命中和快门延迟，缺失证据保持未知。 |
| optical_sync | 对 IMU 采样、实测语义的曝光边界、时钟映射和右手旋转标定做条件检查。用解析真值验证积分区间。软件通知和批次接收时刻不能替代曝光边界或逐样本采集时刻。结果不证明实际去抖效果。 |

## Offline use

From the repository root, change to `src/iq4-next-af` and run the two command blocks in order. Python 3.10+ and NumPy 1.22+ are sufficient for the synthetic examples. Each run uses new output directories. Calibration and exposure hints are simulation-only. Clock bounds and image reviews are kept separate from autofocus confirmation. No hardware or network access is required.

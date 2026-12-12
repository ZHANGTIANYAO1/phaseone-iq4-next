# 16 位交错采样图对的差分统计

本目录可独立使用。输入是两份同布局的无符号 16 位数组，按全图行列奇偶拆成偶偶、偶奇、奇偶、奇奇四个相位，分别计算差分噪声、行列分量及相邻相关。输出只有统计量。核心不依赖 Python，不读取文件，不产生合成图像。

## 在本目录验证

需要小端环境、支持 C11 和 `__int128` 的编译器。以下命令在支持动态库的类 Unix 环境执行。可选的 Python 数值适配和逐点参考需要 Python 3.10 以上及 NumPy。

```sh
cc -std=c11 -O3 -Wall -Wextra -Werror pair.c test_pair.c -o check
./check
cc -std=c11 -O3 -fPIC -shared pair.c -o pairlib
python3 -IB test_stats.py ./pairlib 0
```

若第一项输出 neon=1，还可执行 `python3 -IB test_stats.py ./pairlib 1`。两次编译均加 `-DP55_SCALAR` 可移除显式 NEON 实现。C 测试覆盖最小容量、极限宽或高、非法范围及缓冲区别名。Python 测试使用独立逐点整数参考，检查交错尾部、阈值、条纹、近常量差与非法输入。全部输入在内存合成。

## 简短示例

```python
from pathlib import Path
import numpy as np
from stats import kernel, scan, unpack

fn = kernel(Path("pairlib").resolve())
a = np.full((64, 64), 3000, dtype="<u2")
b = a.copy()
b[0, 0] += 1
words = scan(fn, a, b, (0, 0, 64, 64), (65535,) * 4, 0)
print([unpack(phase)["variance"] for phase in words])
```

Python 适配仅接收两张独立且连续的小端 uint16 二维数组。矩形依次为起始列、起始行、宽、高，使用零基原始坐标。四个阈值按绝对相位顺序，范围 2 至 65535。零码或大于等于对应阈值计入越界数，统计仍包括这些样本。最后一个参数为 0 时走普通 C 路径，为 1 时要求已编译 AArch64 NEON。

C 接口见 pair.h。全图宽高各不超过 65536，矩形宽高各至少 4，支持奇数边界和额外行距。输入长度与行距均按元素计。调用者需提供各自自然对齐、互不重叠的稳定缓冲区和真实容量，包括四个阈值、两倍矩形宽度个 int32 工作元素、四个 phase55 结果。工作区与宽度成正比。错误返回 −1，成功返回 0。虚拟地址检测无法判断同一底层数据的重复映射。

## 解释结果

每相位有 R 行、C 列，n=RC，差 d=A−B，S=Σd。前七个整数为 R、C、ΣA、ΣB、两侧越界数和 Σd²。其后六个数为有符号 128 位整数，每个由无符号低位和有符号高位组成。T=nΣd²−S²，U=RΣ行和²−S²，V=CΣ列和²−S²，E=T−U−V。最后两个数分别是水平、垂直同相位邻点对的 Σ(nd₁−S)(nd₂−S)。

- mean 表示两侧合并均值，delta 表示均值之差。variance=T/[2n(n−1)]。只有两侧独立且同方差时，差分方差除以二才对应单侧方差。
- row_component、column_component、residual_component 分别以 U、V、E 除以上述同一分母，三者合计为 variance。去趋势量 detrended_variance=E/[2n(R−1)(C−1)] 另校正自由度，不能直接与前两项求和。
- corr 取两个方向相邻乘积和绝对值各自除以该方向邻对数与 T 的乘积，再取较大者。T 为零时返回 None。
- original 返回样本量、均值、均值差、原方差和相关。仅检查相位尺寸至少 16×16、无越界、相关已定义。相关过高、漂移、重复来源与采集条件仍须独立判断。行列结构可能来自输入变化，不能据此自动扣除或推导物理参数。

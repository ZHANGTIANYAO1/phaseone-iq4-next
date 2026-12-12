# 单幅阵列高光邻接诊断

只要 Python 3.10+ 和 NumPy。将三个文件放在同一目录，进入该目录运行合成测试。

```sh
python3 -IB -m unittest discover -s . -p test_highlight.py -v
```

## 示例

以下代码可以在当前目录直接运行。四个高点位于同一相位，组成连续 2×2 块。

```python
import numpy as np
from highlight import diagnose

a = np.full((12, 12), 120, dtype="<u2")
a[2:6:2, 2:6:2] = 1100
a.setflags(write=False)
report = diagnose(a, (0, 0, 12, 12), black=100, white=1100, step=1)
print(report["summary"]["supported99"])           # 4
print(report["phases"]["EE"]["block_2x2_peak"])  # 1100
```

将赋值切片改为 `a[2:10:6, 2:10:6]`，四个高点彼此分开，总直方图保持不变。两项结果分别变为 0 和 120。

## 输入与结果

- `raw` 为二维小端无符号 16 位 NumPy 数组。程序仅读取，返回字典。
- `active` 为整数矩形 `(x, y, width, height)`，须在数组内，宽、高至少为 4。行列奇偶均按原数组零基坐标计算。EE、EO、OE、OO 的首字母表示行，第二个字母表示列，E 为偶数，O 为奇数。
- `black` 和 `white` 为绝对码值，满足 `0 < black < white <= 65535` 且跨度至少 100。`step` 是每带的相位平面行数，须为正整数。跨带邻接会保留，矩形外的值始终排除。
- 低端计数含不高于 `black + 0.01 × (white − black)` 的值。高端计数含不低于 `black + 0.99 × (white − black)` 的值。两者按整数精确比较。`percent_lt_truncated` 另列将低端阈值截整后严格小于的比例，便于核对边界。
- `supported99` 统计同相位八邻中至少另有一个高点的高点数，`isolated99` 统计其余高点。相位平面一步等于原数组两格。`adjacent_pair_peak` 取所有相邻对中较低值的最大值，`block_2x2_peak` 取所有连续 2×2 相位块最小值的最大值。

孤立点可能是真实细节。不能仅凭邻接关系删除高点、确认物理剪切或推导曝光调整。合成测试还覆盖奇数裁切、条带切分、阈值等号和无效输入。

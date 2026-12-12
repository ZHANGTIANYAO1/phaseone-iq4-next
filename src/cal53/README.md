# 单幅阵列边带诊断 / Single-array margin diagnostics

在本目录中使用 Python 3.10+ 和 NumPy 运行合成测试。无需额外输入。

Run the synthetic controls from this directory with Python 3.10+ and NumPy.

```sh
python3 -IB -m unittest discover -s . -p test_margins.py -v
```

## 用法

`inspect(raw, active, tag)` 接受二维小端无符号 16 位 NumPy 数组、以整数表示的有效矩形 `(x, y, width, height)` 和名义基准码值 `tag`（1 至 65534）。宽高至少 256。相位按原数组行列奇偶分组。返回值仅含统计和筛选结果，不修改输入。没有候选的边会给出原因，非法输入或退化的拟合样本可能引发 `ValueError`。

先用边带的一部分检查中位数和分位跨度。候选范围 `use` 沿该边带的短轴计数，起点包含、终点排除。上、下边估计列偏移，左、右边估计行偏移。分半验证排除预筛坐标，交换训练和检查方向。收缩估计按线内方差削弱线均值的随机波动。有效区只用于检验，不参与拟合。

两种合成对照使用相同边带。边带内部检查均改善，但仅当中心区域与边带共享偏移时，中心二阶差分指标才改善。此指标也受纹理影响，不能单独证明校正有效。

## Interpretation

Call `inspect(raw, active, tag)` with a two-dimensional little-endian unsigned 16-bit NumPy array, an integer rectangle `(x, y, width, height)` of at least 256 by 256 and a nominal integer reference code from 1 through 65534. The four phases follow absolute row and column parity. The function returns aggregate statistics without changing the input. A rejected side reports its reason. Invalid input or degenerate fitting samples may raise `ValueError`.

Each side is screened by median and percentile span on a pilot subset. The half-open interval `use` is measured along its short axis. Top and bottom estimate column offsets. Left and right estimate row offsets. Two reciprocal folds exclude pilot coordinates. Shrinkage discounts within-line sampling variance. Interior probes never enter the fit.

Both synthetic controls have identical margins and lower held-out margin error. Only the shared-offset control improves the interior second-difference score. Texture can affect this score, so treat it as a diagnostic only.

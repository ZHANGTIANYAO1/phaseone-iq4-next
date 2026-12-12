# 32 个候选分数的保守筛查

这是一个独立 C11 头文件。分类和目标分数分别传入两个数组，每个数组必须有至少 32 个可读的 IEEE 754 单精度数。只在剩余候选不少于 32 个时调用。两数组应采用相同的候选顺序。

当原规则为单精度乘积小于 `.86f * .86f` 时淘汰，且合法分数范围为 0 到 1，才适用这个筛查。返回 1 表示可跳过整组。返回 0 时仍须按原规则校验、评分。尾部和不满足前提的批次直接走原路径。

分类分数至多为 1，因此乘积按最近值舍入后不会超过目标分数。非负有限单精度数的无符号位序保持数值顺序。负零、负数、无穷和 NaN 都交回原路径。该方法不保留浮点异常标志。

AArch64 NEON 路径和标量路径共用判据。测试以合成数字检查每个位置的异常值、阈值边界以及十万组输入。此增量不改变现有调用方，没有模型、图像、设备或实际性能结论。

## Host checks

The header provides an optional block rejection test for two arrays of 32
binary32 scores. Only a positive result allows skipping the block. Keep
the existing validation and product comparison for all remaining cases.
This standalone exercise does not enable any application feature.

```sh
cmake -S . -B build-filter51
cmake --build build-filter51 --target check_filter51 check_filter51_scalar
ctest --test-dir build-filter51 -R '^check_filter51' --output-on-failure
```

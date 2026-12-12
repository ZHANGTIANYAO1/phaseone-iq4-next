# 高光统计的 C11 实现

在本目录使用 GCC 或 Clang 编译运行。要求小端平台和 16 位无符号采样。测试只使用内存生成的合成矩阵。

```sh
cc -std=c11 -O3 -Wall -Wextra -Werror -DH54_SCALAR highlight.c test_highlight.c -o check_scalar
./check_scalar
cc -std=c11 -O3 -Wall -Wextra -Werror highlight.c test_highlight.c -o check_native
./check_native
```

第一组强制使用标量实现。第二组在编译器启用 AArch64 NEON 时同时验证向量路径，输出 neon=1。其他平台输出 neon=0，测试还会检查不支持的向量请求是否被拒绝。

传入整幅矩阵及矩形区域。步长、输入容量和工作区容量以 uint16_t 元素计，工作区大小取 h54_words(区域宽度)。输入、工作区和四个结果槽不得重叠。区域宽高各为 4 至 65535。黑位须大于零，白位不超过 65535，跨度至少 100。

按原始行列奇偶分四组。邻点限区域内同行列相位的八邻域，每轴偏移两个采样。测试覆盖奇偶起点、跨行填充、向量尾部和工作区不足，使用直接索引的独立参考逐项对照。合成阈值仅用于测试，未进行传感器标定。

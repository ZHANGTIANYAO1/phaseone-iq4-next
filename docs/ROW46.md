# 单帧降噪偏好 / Single-frame noise reduction preference

## 中文

一个设置所有者串行调用 `row46_init`、`row46_set` 和 `row46_snapshot`。在菜单回调之外绑定，保持函数表和存储对象有效，停止访问后再关闭。开启只保存偏好。处理前由宿主独立验证标定，再通过 [guard45](GUARD45.md) 授权。

关闭先撤销许可。若保存失败，`requested` 仍显示旧的开启偏好，`admitted` 为零，`save_failed` 保留到有效重试。重新打开仍可能读到旧值。目录同步警告需单独检查，不能据此确认断电后可恢复。

## English

One settings owner serializes `row46_init`, `row46_set` and `row46_snapshot`. Bind outside callbacks. Keep the function table and store alive until all access stops. Enabling saves a preference. The host must validate calibration separately before authorizing processing through [guard45](GUARD45.md#english).

Disabling revokes permission first. If saving fails, `requested` still shows the saved enabled state, `admitted` is zero and `save_failed` remains set until a successful retry. Reopening may recover the previous preference. Check directory sync warnings separately. Persistence after power loss is unverified.

## 主机合成测试 / Synthetic host test

POSIX, 64-bit pointers, C11 with `__typeof__`. CTest creates isolated temporary preferences under the build tree.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target check_row46
(cd build && ctest -C Release --output-on-failure -R '^check_row46$')
```

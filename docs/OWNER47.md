# 菜单事件与空闲刷新 / Menu delivery and idle refresh

## 中文

将所有者对象清零，绑定一次。所有调用在同一 UI 线程串行执行。保持绑定和回调有效，退出时先使代次失效，再等待调用返回，最后丢弃对象。重新打开需使用新对象和新代次。

`iq47_deliver` 返回 `SM_OK` 表示事件已经交付，即使刷新失败也不能再次派发。最外层调用返回时尝试刷新。若仍有输入、绘制或回调占用，待安全空闲时调用 `iq47_idle` 重试刷新。终止性刷新错误保存在 `refresh`，同一绑定仍可交付输入。

## English

Zero the owner and bind once. Serialize all calls on one UI thread. Keep the binding and callbacks alive. Invalidate the generation before teardown, wait for calls to unwind, then discard the owner. Use a fresh object and generation when reopening.

An `SM_OK` result from `iq47_deliver` confirms delivery. Never replay the event after a refresh failure. The outermost dispatch attempts a refresh. If input, painting or a callback keeps it busy, retry via `iq47_idle` at a safe idle boundary. A terminal refresh error remains in `refresh`. Input delivery remains available.

## 主机合成测试 / Synthetic host test

测试使用本地模拟回调。The tests use in-process callbacks only.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target check_owner47
(cd build && ctest -C Release --output-on-failure -R '^check_owner47$')
```

# 菜单事件路由 / Menu event routing

在同一 UI 线程上按顺序提交按键、定时器和触点。每个菜单周期使用全新的零初始化对象和代次。宿主须显式取得 `IQ48_GET_UI`，提供命中行及事件后的按键与触点状态。滑动、超时、接触重叠或按键交叠会取消点击。

`SM_OK` 表示事件已消费。遇到 `SM_BUSY` 保留原事件重试，遇到 `SM_ALREADY` 丢弃重复项。完成刷新后，宿主在对应列表实际绘制完成时调用 `route48_presented`，使用相同代次及序号。缺号或时间倒退会终止会话。退出遇忙时仅重试原退出事件或直接完成关闭。

测试使用仓库已有的模拟接口与进程内回调。它检查输入顺序、重入、刷新与退出，不验证真实界面、输入时延或拍摄效果。

Submit keys, timer repeats and contacts in order on a single UI thread. Use a fresh zeroed object and generation per menu lifetime. The host explicitly acquires `IQ48_GET_UI`, supplies the hit row and reports key and contact masks after each event. Sliding away, timeout, overlapping contacts or a concurrent key cancel a tap.

An `SM_OK` consumes one event. Keep the original event on `SM_BUSY` and discard duplicates on `SM_ALREADY`. After a successful refresh, call `route48_presented` with the matching generation and sequence once the list has painted. Sequence gaps and clock reversal end the session. Retry a busy exit with the original event or finish closing directly.

The host test uses the existing mock interface and in-process callbacks. It checks ordering, reentry, refresh and exit. Live UI behavior, input latency and capture effects remain unverified.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target check_route48
ctest --test-dir build -C Release -R '^check_route48$' --output-on-failure
```

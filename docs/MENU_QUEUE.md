# 菜单通知队列 / Menu notification queue

在同一界面线程上，父菜单与列表可合并重复的刷新请求。每次只交付一项，列表成功后等下一次帧时钟再绘制。回调内收到的新请求保持待办。队列只保存刷新状态，按键和设置写入由宿主管理。

- 每次重建菜单都分配递增的非零票据。关闭期间保留回调对象直到最外层调用返回，丢弃旧票据对应的迟到通知。
- 新按下须在改变输入源前调用 `q43_admit`。有待办时仅允许明确的返回键，执行回调期间两者都延后。上一次松开和长按计时继续按[按键会话](MENU_SESSION.md)处理。
- 合成主机测试覆盖同一票据的 256 轮通知，以及 100,000 步独立状态模型对照。结果只适用于单线程主机模型，未测试设备或实际屏幕。

在已绑定的单线程模型中，`q43_ingress` 会检查票据、来源及上次序号，并在发布新按下前调用 `q43_admit`。返回 `Q43_POSTED` 时，调用方须立即更新独立的模拟按键值，之后才能执行其他操作。需要重试时保留输入和值。1 表示返回键，0 表示松开，长按计时直接交给 `iq42_turn`。

### 连续输入与重试

第 44 版在同一线程内暂存最多 8 次按键变化。预绑定后用 `q44_capture` 记录，`q44_emit` 发布。每次解释、忙后重试和长按计时均经 `q44_turn`。已按下的键仍须真实松开，缺少松开时不能补造输入。

`check_menu_stream` 刻意直接调用旧入口 `iq42_turn` 做对照。测试时限为 20 个模拟时间单位，旧入口在 500 时仍会派发，返回键也不能取消已发布的按下。复现这两点是对照通过的条件。`check_menu_stream_guard` 验证新入口拒绝过期输入和错误绑定。任何非零的 `boundary_findings` 都会令测试失败。

## English

On one UI thread, the queue combines duplicate parent and list refresh requests. Each step delivers at most one item. A successful list update schedules a draw for a frame tick. Requests posted during delivery stay pending. The host owns key events and preference writes.

- Assign a strictly increasing nonzero ticket to each new menu lifetime. Keep callback objects alive through the outermost return and discard late notifications for retired tickets.
- Call `q43_admit` before publishing a new press. Only an explicit Back press may pass while work is pending. Defer both during callbacks. Continue routing releases and repeat timers through the [input session](MENU_SESSION.md).
- The synthetic host test checks 256 cycles on one ticket and 100,000 operations against an independent state model. It covers single-thread behavior. Device input and screen rendering remain untested.

For a bound single-thread session, `q43_ingress` checks the ticket, source and previous stamp, then calls `q43_admit` before publishing a new press. On `Q43_POSTED`, update the separate synthetic key word immediately, before any other action. On retry, retain the input and leave the word unchanged. Use 1 for Back and 0 for release. Route repeat timers directly to `iq42_turn`.

### Buffered input and retries

Version 44 buffers up to eight key transitions on one thread. After binding, record changes with `q44_capture` and publish them with `q44_emit`. Use `q44_turn` for dispatch, busy retries and repeat timers. A held key requires an observed release.

The control in `check_menu_stream` deliberately calls the older `iq42_turn` directly. It expects delivery at simulated time 500 despite a limit of 20, and expects Back to leave an already published press intact. The companion `check_menu_stream_guard` checks that the new path rejects expired presses and mismatched bindings. Any nonzero `boundary_findings` count fails the test.

## 复跑 / Run

~~~sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target check_menu_queue check_menu_ingress check_menu_stream check_menu_stream_guard
ctest --test-dir build -R '^check_menu_(queue|ingress|stream|stream_guard)$' --output-on-failure
~~~

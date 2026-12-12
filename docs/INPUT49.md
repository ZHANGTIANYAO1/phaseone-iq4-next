# 输入队列与绘制回执 / Input queue and frame receipts

## 中文

同一 UI 线程为每代菜单创建一个清零的队列。队列按值保存最多 16 条待处理事件。序号从 1 开始，时间不能倒退。`i49_post` 返回 `SM_BUSY` 时，上游应保留原事件，在可用时以相同内容和序号重试。已接受的输入无需重发。

用 `i49_step` 推进一个事件或一次待处理刷新。等待绘制时，从正常帧边界调用 `i49_frame`。仅在对应列表实际画完后返回同代、同序号的回执。旧回执不能使新输入通过。停止来源后再关闭队列，只有已隔离旧事件时才可跳过排空检查。宿主负责事件来源、线程身份和绘制确认。

若打开失败后队列代次仍然非零，服务可能仍持有引用。保留队列内存，等原所有者确认旧事件已隔离并完成关闭后再释放。

## English

Start each menu generation with a zeroed queue on one UI thread. The queue holds up to 16 pending events by value. Start sequence numbers at one and keep timestamps nondecreasing. If `i49_post` returns `SM_BUSY`, retain the original event upstream and retry it unchanged when possible. Never replay accepted input.

Use `i49_step` to advance one event or a pending refresh. Call `i49_frame` at a normal frame boundary. Return the matching generation and sequence only after the intended list has painted. A stale receipt cannot release new input. Stop the source before closing. Skip draining only when old events have been isolated. The host supplies the event source, owner identity and paint confirmation.

If open fails with a nonzero queue generation, the service may retain a reference. Keep storage pinned until the original owner isolates old events and successfully closes the queue.

## 主机合成测试 / Synthetic host test

使用模拟回调验证队列回绕、重入、重试和回执。The host test uses synthetic callbacks for ring wraparound, reentry, retries and receipts.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target check_input49
(cd build && ctest -C Release --output-on-failure -R '^check_input49$')
```

# 菜单按键与刷新测试

此模块供主机离线测试。使用单个串行 UI 所有者和合成事件。没有后背接口、设备驱动、可安装镜像或原厂输入队列。拍摄和 RAW 处理不经过该测试。

- 在同一会话中为每次按下分配递增序号。输入源必须保持事件有效，核对底层值后才可提供松开样本。
- 若保存期间已松开，按下处理返回后递送一次匹配的零值。长按保留重复事件。过期、重复、跨会话和被覆盖的输入不会清掉当前键。
- 调用方收到 IQ4KO_PENDING 应保留下一键。先用旧序号的稳定松开样本完成处理，再重试下一键。没有可靠松开时不按时间猜测。
- 照片开关的保存结果和刷新结果分开处理。通知重入被拒绝。只有宿主确认最外层事件已经返回时才能安排空闲检查。

## Host regression

The host supplies pinned events, one serialized UI owner and a synthetic refresh callback. An event record alone cannot establish that the backing value is still zero. Preserve the pending next key until a matching release is available. The idle check must run after the outermost UI dispatch has unwound.

Run the following commands at the repository root.

```sh
cmake -S . -B build/host -DBUILD_TESTING=ON
cmake --build build/host --target check_menu_input
ctest --test-dir build/host -R '^check_menu_input$' --output-on-failure
```

The test covers late and overwritten releases, a held key, callback reentry, missing APIs and idle retries. It cannot establish hardware scheduling, image quality, actual screen updates or crash recovery.

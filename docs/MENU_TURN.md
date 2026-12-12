# 按键释放后的菜单刷新

这是一个只使用合成输入和模拟回调的 C11 主机测试。每次按下都带有菜单代际和按次序号。输入源确认同一次按键已松开、按键解释器返回后，才允许消费待刷新状态。调用方不需要单独标记照片按键。保存失败也可能需要更新错误提示，刷新成功不代表保存成功。

测试模拟 200 次按下和松开，其中 100 次首次刷新返回忙，下一次空闲再试。检查重复、错序、旧代际、回调重入和没有待刷新内容的情况。丢失松开样本时会等待，无法据此推断真实屏幕刷新、存储可靠性或后背上的崩溃修复。

## Host regression

This C11 model associates each press with one menu generation and a sequence number. The host supplies a stable release sample and waits for key dispatch to return. The client retries a busy refresh on an idle turn. A failed save may still need an error label, so a refresh result does not confirm persistence.

The test runs 200 synthetic presses, including 100 busy retries. It also checks stale generations, duplicate events, callback reentry and a clean release with no pending refresh. The fixture has no camera bindings. It cannot verify display timing or device recovery.

Run from the repository root. The two menu tests build separate clients and share the key interpreter.

```sh
cmake -S . -B build/host -DBUILD_TESTING=ON
cmake --build build/host
ctest --test-dir build/host -R '^check_menu_(input|turn)$' --output-on-failure
```

# Offline menu component / 离线菜单组件

The five rows cover USB-C network preference, preview stabilization, shutter sound, photo stabilization and high-ISO noise reduction. The component includes English and Simplified Chinese labels from the local dictionary. All menu callbacks are supplied by the caller. Tests use a host fixture and disposable preference files. No external source checkout, device, images or firmware files are needed.

五个开关分别控制 USB-C 网络偏好、预览防抖、快门音效、照片防抖和高感降噪。测试使用模拟菜单与临时偏好文件。保存偏好不会直接切换 USB 或启动图像处理。主机结果不能证明真机兼容性。

## Build and test / 构建与测试

Requires a 64-bit LP64 POSIX host with C11 atomics, pthreads and CMake 3.16 or newer. The optional tests also need Python 3.8 or newer. Include the component from the project root after enabling C.

在根目录的 CMake 配置中启用 C，并加入以下内容。测试可选，默认只构建静态库。

```cmake
enable_testing()
include(cmake/menu.cmake)
```

```sh
cmake -S . -B out -DIQ4_NEXT_MENU_TESTS=ON
cmake --build out --target iq4_next_menu iq4_next_menu_test
(cd out && ctest --output-on-failure -R '^iq4_next_menu_89$')
```

Link the library with `target_link_libraries(your_target PRIVATE iq4::next_menu)`. The host test builds its own copy with fault injection. The storage implementation already includes the legacy file backend through `nr_store.c`. Do not link extra copies of the standalone adapter, file backend or photo choice implementation.

The suite covers 89 scenarios, each followed by a fresh process read. It checks independent preferences, reentrant events, failed notifications, allocation failures, persistence faults, malformed files and unavailable features. Failed notifications deliberately quarantine menu objects until process exit. The suite disables leak detection in its child processes.

## Ownership / 调用约定

- The UI thread opens and attaches one owner, submits through a row proxy, and consumes results later with `iq4n_pump`. A busy slot rejects further submissions. A worker calls `iq4n_drain`.
- The capture adapter accepts ratio indices 0 through 8. Only photo stabilization and noise reduction can enter a capture job. Readiness starts empty and may be withdrawn while a preference is being written.
- Stop all readers and join workers before detach and close. Never reuse row pointers after teardown. Treat a quarantined menu as unavailable.

UI 线程负责创建、挂载、提交和稍后取结果。工作线程执行保存。槽位占用时拒绝新请求。运行能力默认关闭，写盘期间仍可撤销。退出前先停止读取并等待工作线程结束。通知失败后隔离对象，禁止重复释放。

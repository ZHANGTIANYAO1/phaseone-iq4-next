# Changelog

## 2026-12-18 · Offline experiments and bilingual guides

- 增加可复现的 [XF 对焦图](README.md#快速开始)、四相位增益估计、曝光时序检查、FAT32 表范围计算和模拟性能日志解析。
- Add a [reproducible focus plot](README.en.md#quick-start), paired-frame gain estimator, exposure timing checks, FAT32 range calculator and offline trace reader.
- [实验与验证 / Experiment notes](docs/VALIDATION.md) separate host checks, QEMU measurements and hardware observations.

## 2026-12-13 · Single-frame preference connector

- [单帧降噪偏好](docs/ROW46.md)的主机测试覆盖关闭保存失败、重试、重入和重开。
- [Synthetic host tests](docs/ROW46.md#english) cover failed saves during disable, retries, reentry and reopening.

## 2026-12-13 · Single-frame tile guard

- [单帧测试](docs/GUARD45.md)检查图块重复、缺失、撤权与偏好保存失败后的重开。
- [Synthetic tests](docs/GUARD45.md#english) cover incomplete frames, duplicate tiles, revocation and reopening after a failed save.

## 2026-12-13 · Optional menu service

- [菜单服务查询](docs/MENU_UI45.md)在主机模拟旧服务和不完整回调表，核对失败后指针清零。
- The [host query test](docs/MENU_UI45.md#english) checks callback completeness, stale pointers and locale selection.

## 2026-12-13 · Buffered menu input

- [连续输入测试](docs/MENU_QUEUE.md)对照旧入口，验证忙后重试、返回键与过期输入处理。
- [Host stream tests](docs/MENU_QUEUE.md#buffered-input-and-retries) compare legacy dispatch with expiry checks on retries.

## 2026-12-13 · Menu input admission

- [菜单输入入口](docs/MENU_QUEUE.md)在发布按键前复核来源，测试忙时重试及回调中的松开。
- The [host input test](docs/MENU_QUEUE.md#english) checks retries, releases during callbacks and stale input after a menu is rebuilt.

## 2026-12-13 · Menu notification queue

- [菜单通知队列](docs/MENU_QUEUE.md)在主机模型中分开处理按键准入和帧刷新。
- Check refresh ordering, reentry and menu lifetime changes in the [host queue test](docs/MENU_QUEUE.md#english).

## 2026-12-13 · Menu session ownership

- Check the key value just before dispatch and keep UI delivery independent of network acknowledgement.
- Test identity changes during held keys and deferred notifications in [two host fixtures](docs/MENU_SESSION.md).

## 2026-12-13 · Refresh after release

- Add a [host test](docs/MENU_TURN.md) for matching each press to its release, retrying a busy refresh and rejecting stale input.

## 2026-12-13 · Menu input and refresh

- Validate release samples against the current press before dispatching the next key.
- Exercise delayed input, long presses and reentrant or unavailable refresh callbacks in the [host regression](docs/MENU_INPUT.md).
- Camera validation and firmware deployment remain pending.

## 2026-12-12 · First offline source snapshot

- Separated preference submission, background persistence and UI refresh. Added five bilingual rows, save failure handling and capture admission withdrawal.
- Added independent XF timing, focus sweep and return-to-peak review. The user-facing eye choice is off or automatic.
- Added portable RAW threshold metering, an optional AArch64 kernel, phase histograms, signal calibration and a constrained ETTR simulation.
- Added independent preview remapping, FFT processing, 2–4 frame fusion experiments and a host-only NTB16 codec.
- Added local CMake targets, deterministic synthetic inputs and isolated Python test suites.

No firmware image, recovery package or device validation accompanies this snapshot.

# 单帧图块检查 / Single-frame tile guard

## 中文

每帧使用递增编号，每个图块使用唯一空间编号，最多 1024 块。只向预填充的私有输出写入。全部图块完成且 `guard45_finish` 再次确认许可后，才可在同一串行操作中提交。失败时丢弃整帧暂存并保留原件。

关闭先撤销许可。若保存失败，重开时仍可能读到开启偏好。初始许可保持关闭，重新启用前必须单独确认标定。测试使用合成数据，在构建目录内为每次运行保留独立的临时偏好文件。

## English

Use increasing frame IDs and unique spatial indices for up to 1,024 tiles. Write only to prefilled private outputs. Serialize publication with the final permission check in `guard45_finish`. Discard all staged tiles on failure and retain the original.

Disabling revokes permission first. After a failed save, reopening can recover the old preference. Admission starts off and requires independent calibration validation before rearming. Each synthetic test keeps its own temporary settings directory in the build tree.

## 复跑 / Run

POSIX, 64-bit pointers, C11 with `__typeof__`. Use CTest to isolate fault injection.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target check_guard45 check_guard45_reopen
(cd build && ctest -C Release --output-on-failure -R '^check_guard45')
```

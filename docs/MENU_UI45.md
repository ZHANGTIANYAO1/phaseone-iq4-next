# 菜单服务查询 / Menu service query

## 中文

主机测试用进程内合成服务验证可选的菜单接口。每次连接都调用 `iq45_acquire`，仅在返回 `SM_OK` 时使用新表。旧服务、附件号错误、版本或大小不符、缺少回调时，输出指针必须清空。服务和表在使用期间须保持有效。不得保存地址供重连使用。

测试检查 11 项回调和中英文配置选择，不加载实际应用，也不验证字体渲染。表大小字段的故障测试使用完整可读对象。调用方仍须保证地址有效。需 64 位指针和支持 `__typeof__` 的 C 编译器。

## English

A synthetic in-process service exercises the optional menu interface. Call `iq45_acquire` on each attachment and use the new table only after `SM_OK`. A legacy service, stale attachment, version or size mismatch, or missing callback must leave the output pointer empty. Keep the service and table alive while using them. Never reuse addresses across attachments.

The test covers all 11 callbacks and English and Chinese profile selection. It does not load an application or check font rendering. Size tests use fully readable objects with incorrect size fields. Callers must still supply valid addresses. The test requires 64-bit pointers and a C compiler with `__typeof__` support.

## 复跑 / Run

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target check_menu_ui45
(cd build && ctest -C Release --output-on-failure -R '^check_menu_ui45$')
```

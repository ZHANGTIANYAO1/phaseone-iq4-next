# Menu fit / 菜单排版选择

This standalone C selector uses a **synthetic test table only**. It does
not load fonts, measure text, change the UI or certify a display.
The test include directory is private to check_fit50. Identifiers,
coverage flags and bounds are invented.

独立 C 选择器仅配套**纯合成测试表**。标识、覆盖标志、文字边界均为虚构。
程序不加载字体、不测量文本、不更改界面，也无法据此确认实际显示效果。
示例表仅加入 check_fit50 的头文件搜索路径。

Supported sizes are 32, 36, 48 and 64. Use text-relative coordinates for
the 64 by 64 icon and keep its entire box inside the enclosing control.
The usable width ends at the earlier of the text edge and the icon box.
Set smaller to zero for fixed size. A known face without Chinese coverage
falls back to short English. Unknown identities fail closed.

支持 32、36、48、64 四档。图标为 64 像素正方形，坐标相对文本框，
调用方保证图标在控件内。文本右界取文本框右沿和图标左沿中较小者。
固定字号时 smaller 置零。已知字体缺少中文覆盖时选短英文，未知标识拒绝。

Only FIT50_KEEP accepts the current size. For FIT50_CHANGE_REQUIRED
apply the suggested size externally and recheck. Stop on any other result.
For separate integrations supply a validated table for the exact text,
font identities and rendering rules. Each extent contains required width,
top, exclusive bottom and baseline rounding parity for a centered reference
box of height 86. Reject missing or unverified inputs.

仅 FIT50_KEEP 接受当前字号。FIT50_CHANGE_REQUIRED 需要调用方先应用建议
字号再复核，其他结果停止显示。另行集成需针对确切文本、字体身份和渲染
规则提供经过验证的表。每组边界依次为必要宽度、上沿、下沿开区间终点
及居中基线取整的奇偶位，参考框高为 86。缺失或未核实输入应拒绝。

## Host test / 主机测试

```sh
cmake -S . -B build-fit50
cmake --build build-fit50 --target check_fit50
ctest --test-dir build-fit50 -R '^check_fit50$' --output-on-failure
```

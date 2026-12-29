<p align="center">
  <img src="extension/icons/128.png" width="76" alt="">
</p>
<h1 align="center">奶龙输入助手</h1>
<p align="center">用原来的中文输入法打字。选好词或粘贴中文，刚输入的那段就变成「奶龙」。</p>
<p align="center">
  <a href="https://github.com/brqs/nailong-ime/releases/latest/download/Nailong.exe">下载 Windows 版</a>
  · <a href="https://github.com/brqs/nailong-ime/releases/latest/download/Nailong-browser.zip">下载 Edge / Chrome 扩展</a>
  · <a href="https://github.com/brqs/nailong-ime/releases/latest">版本与校验值</a>
</p>

## 试试新版

**从 1.0 升级时，先右键托盘图标退出旧程序。** 只关窗口会让旧版继续在后台运行。浏览器用户请移除旧扩展、加载新版并刷新目标网页。网页里建议只用扩展，避免两套工具同时处理。

1. 双击运行 `Nailong.exe`，窗口底部应显示 **v1.1.0**。支持 Windows 10 / 11 x64，无需安装或管理员权限。
2. 在窗口的试打框里用微软拼音输入 `nihao`，按空格确认「你好」，稍等片刻。看到「奶龙」后，再试一次粘贴「早上好」。
3. 切到日常应用，点击普通输入框，照常用空格选词。自动模式默认开启，关闭窗口后仍在托盘运行。

| 操作 | 预期结果 |
| --- | --- |
| 在 `A｜B` 的光标处一次选中「今天吃什么」 | `A奶龙｜B` |
| 分两次确认「今天」「吃什么」，每次等替换完成 | 奶龙奶龙 |
| 一次粘贴「周末去哪玩」 | 奶龙 |
| 输入英文、数字、普通空格，或取消选词 | 保持原样 |

## 在 Windows 其他应用里使用

| 快捷键 | 作用 |
| --- | --- |
| **Ctrl + Alt + N** | 暂停或恢复自动转换 |
| **Ctrl + Alt + V** | 把当前选中的文字换成「奶龙」。没有选中文字时，直接在光标处输入「奶龙」 |
| **Ctrl + Alt + J** | 在原文本框呼出一次性浮窗，选词或粘贴中文后写回。Esc 取消，未自动写回时可按回车 |

**原文没有变化时**，选中那段文字按 **Ctrl + Alt + V**，松开所有按键。这个快捷键和浮窗在自动模式暂停时仍可用。如果目标应用不接受模拟输入，可以点主窗口的「复制奶龙」，再回到原处选中文字，按 Ctrl + V 正常粘贴。只有主动点复制按钮才会覆盖剪贴板。

## 在网页上使用

[下载扩展](https://github.com/brqs/nailong-ime/releases/latest/download/Nailong-browser.zip)并解压，在 `edge://extensions` 或 `chrome://extensions` 开启开发者模式，加载包含 `manifest.json` 的文件夹。打开普通网页，点击工具栏「奶龙选词」图标，出现「开」才生效。刷新或完整跳转后需要重新开启。详见[浏览器使用说明](extension/README.md)。

## 原理、适用范围与隐私

- Windows 首先尝试处理 [CompositionFinalized 选词通知](https://learn.microsoft.com/windows/win32/winauto/textedit-control-pattern)。应用未提供通知时，后台每约 90 毫秒检查一次前台可编辑控件。比较光标两侧的文字，在新增内容稳定后核对焦点、选区和原文，只替换符合条件的部分。普通空格、回车按键不被拦截。
- 此检查需要控件支持 Windows UI Automation 文本范围。为避免误改，自动检测仅处理光标两侧各不超过 1024 个 UTF-16 代码单元、单次新增不超过 256 个代码单元的单行内容。长文档、已有选区、自绘编辑器、游戏或管理员窗口可能不支持。试打框和浮窗另有本地检测，试打成功不代表其他应用兼容。
- 多次快速输入可能合并或漏掉。输入后检查无法总是区分撤销、应用自动填入和用户粘贴。编辑重要内容时请先暂停。网页使用浏览器事件和独立的输入后检查。
- 工具在本机临时比较输入内容，跳过可识别的密码框，不记录输入日志，不联网，不修改输入法设置。自动模式不会覆盖剪贴板。**原词可能在被替换前就已被应用或网站接收。** 请勿用于保密或脱敏。

## 构建与验证

使用 Visual Studio 2022「使用 C++ 的桌面开发」、Windows SDK 和 CMake。扩展单元测试需要 Node.js 22 或更新版本。

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --verbose
node --test tests/extension.test.mjs
```

程序位于 `build/Release/Nailong.exe`。集成测试会打开独立文本框并向它输入「奶龙」，请保持其焦点。无交互桌面时会标记为跳过。GitHub 托管的隔离 Windows 环境还会启动实际程序，测试粘贴、无输入法通知的文字插入、暂停、手动替换和浮窗。自动化模拟的选词不能代替 Windows 11 上具体输入法和应用的联调。

macOS / Linux 可用 `cmake -S . -B build`、`cmake --build build` 和 `ctest --test-dir build` 运行规则测试。图标由 `scripts/icons.mjs` 生成。

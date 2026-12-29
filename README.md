<p align="center">
  <img src="extension/icons/128.png" width="76" alt="">
</p>
<h1 align="center">奶龙输入助手</h1>
<p align="center">继续用你习惯的中文输入法。每确认一次含汉字的候选词，就输出一次「奶龙」。</p>
<p align="center">
  <a href="https://github.com/brqs/nailong-ime/releases/latest/download/Nailong.exe">下载 Windows 版</a>
  · <a href="https://github.com/brqs/nailong-ime/releases/latest/download/Nailong-browser.zip">下载 Edge / Chrome 扩展</a>
  · <a href="https://github.com/brqs/nailong-ime/releases/latest">版本与校验值</a>
</p>

| 你的操作 | 转换后的文字 |
| --- | --- |
| 一次选中「今天吃什么」 | 奶龙 |
| 先选「今天」，再选「吃什么」 | 奶龙奶龙 |
| 选中「你好」，再输入标点「！」 | 奶龙！ |
| 直接敲英文、粘贴或取消选词 | 保持原样 |

## Windows 10 / 11 x64

1. 双击运行 `Nailong.exe`，无需安装或管理员权限。启动后自动转换默认开启，可先在窗口内试打。
2. 切到要用的应用，按平时的方式输入中文并确认候选词。关闭助手窗口后，程序会留在系统托盘。
3. **Ctrl + Alt + N** 暂停或恢复转换。单击托盘图标可重新打开窗口，右键选择「退出」可完全关闭。

**选词后还是原文？** 部分编辑器不向 Windows 报告选词完成事件。在目标文本框按 **Ctrl + Alt + J**，用原输入法在浮窗中选一次词。浮窗会关闭并向原输入框写入「奶龙」。候选词已出现在浮窗但未写回时，可以按回车确认。按 Esc 或切到别处可取消。每次呼出只处理一次选词，暂停自动转换时仍可手动呼出。

## 在网页上使用

建议直接用[浏览器扩展](extension/README.md)，无需运行桌面版。解压 `Nailong-browser.zip`，在 `edge://extensions` 或 `chrome://extensions` 开启开发者模式，选择加载解压后的文件夹。在普通网页点击「奶龙选词」图标，出现「开」即生效。再次点击可关闭。刷新网页或打开新页面后需要重新开启。

## 适用范围和隐私

- 桌面版通过 Windows UI Automation 的 [CompositionFinalized 事件](https://learn.microsoft.com/windows/win32/winauto/textedit-control-pattern)识别上屏。只有目标控件提供事件、可操作的文本选区，且光标前的原词完全匹配时才替换。桌面版单次处理上限为 256 个 UTF-16 代码单元。
- 浮窗通过 [WM_IME_COMPOSITION](https://learn.microsoft.com/windows/win32/intl/wm-ime-composition) 获取结果，写回前核对原窗口和控件。管理员窗口、部分游戏和自绘编辑器可能不接受模拟输入。快捷键冲突时，主窗口会提示。
- 网页版使用浏览器的输入法事件，适用于普通文本框、搜索框和简单的可编辑区域。复杂编辑器、跨节点富文本和内嵌框架可能不支持。
- 程序不联网，不写入输入日志，不使用剪贴板，不修改输入法配置。自动模式跳过能识别的密码框。**应用或网页可能在替换之前收到原词，撤销操作也可能恢复原词。** 请勿用于保密或脱敏，输入敏感信息前请暂停或退出。

## 从源码构建

在装有 Visual Studio 2022「使用 C++ 的桌面开发」、Windows SDK 和 CMake 的 Windows 环境中执行以下命令。扩展测试需要 Node.js 22 或更新版本。

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --verbose
node --test tests/extension.test.mjs
```

可执行文件位于 `build/Release/Nailong.exe`。集成测试会临时打开独立的测试文本框并向它输入「奶龙」，请在测试期间保持该窗口的焦点。无交互桌面时会标记为跳过。测试模拟上屏事件后检查真实选区和输入结果，无法代替具体输入法与目标应用的联调。

macOS / Linux 上可用 `cmake -S . -B build`、`cmake --build build` 和 `ctest --test-dir build` 运行转换规则测试。图标源文件为 `scripts/icons.mjs`。

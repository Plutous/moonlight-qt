# 自定义串流键盘快捷键

本文说明 Moonlight V+ for PC 串流键盘快捷键的配置机制、持久化格式与匹配逻辑。

## 原有实现

修改前，`app/streaming/input/keyboard.cpp` 中的编译期常量表 `k_StreamingShortcuts[]`
同时承担了动作定义、默认按键、界面文案与事件匹配四项职责：

- 所有动作固定为 `Ctrl+Alt+Shift+<A-Z>`，由 `ShortcutText::streaming()` 生成提示文本。
- `SdlInputHandler::matchSpecialKeyCombo()` 检查三个修饰键同时按下，再按 `SDL_Keycode`
  与 `SDL_Scancode` 依次匹配字母。
- `SystemProperties::streamingKeyboardShortcuts()` 把只读列表交给
  `app/gui/settings/ShortcutReference.qml` 展示。
- 主窗口快捷键受 Qt/操作系统标准键约束，悬浮菜单组合键硬编码在 `session.cpp` 的
  SDL 事件循环中，手柄快捷键走独立路径。

## 统一配置机制

新增 `app/settings/streamingshortcuts.h/.cpp`，将以下职责分离：

1. **动作定义**：`StreamingShortcuts::Action`，数值与 `SdlInputHandler::KeyCombo` 一一对应，
   配置使用稳定字符串 id，不使用界面翻译文本。
2. **默认配置**：`definition()` / `defaultBinding()`，默认仍为 `Ctrl+Alt+Shift+<原字母>`，
   不修改任何原有默认快捷键。
3. **用户自定义配置**：仅保存与默认不同的绑定，缺省或损坏时自动回退默认。
4. **生效配置**：进程启动时一次性载入内存，键盘事件匹配路径不读磁盘、不做字符串解析。
5. **事件匹配与动作执行**：`keyboard.cpp` 将 SDL 事件转换为平台无关修饰键掩码与 `Qt::Key`
   后调用 `StreamingShortcuts::match()`；命中后本地消费并释放已转发的按键。
6. **界面展示**：`ShortcutReference.qml`、`SystemProperties::streamingShortcutText()` 与
   `OverlayMenuPanel` 的快捷键提示均读取同一份生效配置，提示文案与实际行为保持一致。

### 修饰键表示

配置采用平台无关的 `NativeModifier` 位掩码（Ctrl/Alt/Shift/Meta），其中 Ctrl 始终代表物理
Control 键，Meta 始终代表 Win/Command 键。macOS 上 Qt 对物理 Control 与 Command 的命名相反，
转换集中在 `nativeModifiersFromQt()` / `qtModifiersFromNative()`；
输入层通过 `nativeModifiersFromSdl()` 把 SDL `KMOD_*` 映射到同一表示。

### 持久化格式

复用项目现有 `QSettings`（`streamsettings` 同一配置文件），独立分组 `streamshortcuts`：

```ini
[streamshortcuts]
toggle_fullscreen=9,16777255
toggle_stats=5,16777273
```

- 键名为稳定动作 id（如 `quit`、`toggle_fullscreen`、`toggle_stats`）。
- 值为 `modifiers,key`：`modifiers` 是 `NativeModifier` 十进制位掩码，
  `key` 是 `Qt::Key` 整数值。
- 修改后立即 `QSettings::sync()`；恢复默认时移除对应键，不影响其他串流、主机、手柄设置。
- 解析时校验格式、修饰键范围、主键可识别性及保留键规则，任意异常均回退默认。
- 新增动作未出现在旧配置中时自动使用默认值。

## 可编辑动作

| 动作 id | 功能 | 默认快捷键 |
|---|---|---|
| `quit` | Disconnect stream | Ctrl+Alt+Shift+Q |
| `ungrab_input` | Toggle mouse capture | Ctrl+Alt+Shift+Z |
| `toggle_fullscreen` | Toggle fullscreen | Ctrl+Alt+Shift+X |
| `toggle_stats` | Toggle performance stats | Ctrl+Alt+Shift+S |
| `toggle_mouse_mode` | Switch relative and absolute mouse modes | Ctrl+Alt+Shift+M |
| `toggle_cursor_hide` | Toggle local rendering of the host cursor | Ctrl+Alt+Shift+C |
| `toggle_minimize` | Minimize stream window | Ctrl+Alt+Shift+D |
| `paste_text` | Type clipboard text on the host | Ctrl+Alt+Shift+V |
| `toggle_pointer_region_lock` | Toggle pointer region lock | Ctrl+Alt+Shift+L |
| `quit_and_exit` | Disconnect and quit Moonlight | Ctrl+Alt+Shift+E |
| `toggle_keyboard_grab` | Toggle system shortcut capture | Ctrl+Alt+Shift+K |
| `toggle_overlay_menu` | Toggle overlay menu | Ctrl+Alt+Shift+O |

悬浮菜单切换也接入统一配置：`session.cpp` 通过 `SdlInputHandler::matchSpecialKeyCombo()`
与 `isKeyBoundToAction()` 读取生效绑定（含 Wayland 特殊路径），命中后本地消费并清理
已转发的修饰键；长按自动重复不重复触发。

以下快捷键保持原有只读展示：

- 主窗口快捷键：受操作系统 / Qt 平台标准键约束（分组标题标注只读）。
- `Toggle Sunshine video cursor`：由 Sunshine 服务端识别，必须原样转发至主机，
  保持原有展示与描述，不提供编辑入口。
- 手柄快捷键：本次不重构手柄输入体系。

## 冲突检测与 UI 交互

保存前校验：与其他动作重复绑定、操作系统保留组合、无修饰键组合、修饰键本身作主键、
无法识别的按键。冲突时明确列出冲突功能名称，不静默覆盖。

在「设置 → 快捷键」中点击快捷键区域进入录入：

- 直接按下组合键完成录入；修饰键单独按下仅更新提示，与按下顺序无关。
- `Esc` 取消录入，再次点击可重新录入，忽略自动重复事件。
- 已修改项显示「恢复默认」单项恢复入口；页面底部提供「恢复全部默认键盘快捷键」，
  经确认对话框后仅重置键盘快捷键，其他设置保持不变。
- 新增 UI 文案已同步至 `app/languages/qml_zh_CN.ts/.qm` 与 `qml_zh_TW.ts/.qm`。

## 安全退出与输入边界

- 悬浮菜单的退出、释放键鼠操作直接调用 `performSpecialKeyCombo()`，不依赖键盘配置，
  因此即使自定义组合无法触发，仍可退出全屏并恢复本地控制。
- 快捷键命中时调用 `raiseAllKeys(true, true, true)`，释放之前已转发到远端的修饰键，
  避免远程修饰键卡住；主键事件本身不转发。

## 已知限制

- 系统级或第三方软件全局快捷键冲突无法可靠穷举检测，仅覆盖常见操作系统保留组合。
- 部分键盘布局下 `Qt::Key` 与 SDL 键码/扫描码的映射依赖 US 键位兜底。
- 录入期间事件由设置页消费，不发送到远程主机；实际串流场景（全屏切换、鼠标模式、
  断线重连、输入法状态）需实机回归验证。

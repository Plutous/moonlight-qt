#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <Qt>

#include <array>

class QSettings;

// 统一的串流键盘快捷键配置。
//
// 设计要点：
// - 动作定义、默认配置、用户配置、生效配置四者分离；配置键使用稳定的动作 id，
//   不使用界面翻译文本。
// - 生效配置在构造时一次性从 QSettings 载入内存，键盘事件匹配路径不读磁盘。
// - 本模块只依赖 Qt Core；输入层把 SDL 事件转换为 native 修饰键掩码与 Qt::Key
//   后调用 match()，保证设置页、提示文案与实际匹配读取同一份数据。
class StreamingShortcuts : public QObject
{
    Q_OBJECT

public:
    // 稳定的动作标识。数值与 SdlInputHandler::KeyCombo 一一对应。
    // 新增动作只能追加，禁止重排或复用旧值。
    enum Action
    {
        Quit = 0,
        UngrabInput,
        ToggleFullScreen,
        ToggleStatsOverlay,
        ToggleMouseMode,
        ToggleCursorHide,
        ToggleMinimize,
        PasteText,
        TogglePointerRegionLock,
        QuitAndExit,
        ToggleKeyboardGrab,
        ToggleOverlayMenu,
        ActionCount
    };
    Q_ENUM(Action)

    // 平台无关的修饰键表示。Ctrl 始终代表物理 Control 键，Meta 始终代表
    // Win/Command 键；macOS 上 Qt 对这两者的命名与物理键相反，转换集中在此模块。
    enum NativeModifier : quint32
    {
        NoModifier = 0,
        CtrlModifier = 1u << 0,
        AltModifier = 1u << 1,
        ShiftModifier = 1u << 2,
        MetaModifier = 1u << 3,
        AllModifiers = CtrlModifier | AltModifier | ShiftModifier | MetaModifier
    };

    struct Binding
    {
        quint32 modifiers = NoModifier;
        int key = 0; // Qt::Key

        bool operator==(const Binding& other) const
        {
            return modifiers == other.modifiers && key == other.key;
        }
        bool operator!=(const Binding& other) const { return !(*this == other); }
    };

    struct Definition
    {
        Action action;
        const char* id; // 持久化键，稳定不变
        int defaultKey; // Qt::Key
        const char* title;
        const char* description;
        bool requiresDesktop;
    };

    // 校验结果。界面按 reason 显示本地化提示，conflictAction 用于命名冲突项。
    enum ConflictReason
    {
        NoConflict = 0,
        DuplicateAction,  // 与其他自定义动作绑定相同
        ReservedBySystem, // 操作系统保留组合
        InvalidKey,       // 无法可靠识别的按键
        MissingModifier,  // 无修饰键，容易干扰正常输入
        ReservedByApp,    // 应用内部保留（主窗口快捷键等）
    };
    struct ValidationResult
    {
        bool ok = false;
        ConflictReason reason = NoConflict;
        Action conflictAction = ActionCount;
    };

    static StreamingShortcuts* get();

    static const std::array<Definition, ActionCount>& definitions();
    static const Definition& definition(Action action);
    static Binding defaultBinding(Action action);
    static bool isSupportedKey(int key);
    static bool isModifierKey(int key);

    // 生效配置：构造时载入，运行期只读，无磁盘 IO、无字符串解析。
    Binding binding(Action action) const { return m_Bindings[action]; }
    bool isCustomized(Action action) const
    {
        return action >= 0 && action < ActionCount && m_Customized[action];
    }
    // 返回 ActionCount 表示无匹配。要求修饰键完全一致，主键先按 sym 后按 scancode
    // 由输入层转成 Qt::Key 后传入。
    Action match(quint32 nativeModifiers, int key) const;

    // 修饰键体系转换。Qt 侧用于录入与显示，native 侧用于匹配与持久化。
    static quint32 nativeModifiersFromQt(Qt::KeyboardModifiers modifiers);
    static Qt::KeyboardModifiers qtModifiersFromNative(quint32 nativeModifiers);
    // 输入层把 SDL KMOD_* 转换到 native 表示，避免本模块依赖 SDL。
    static quint32 nativeModifiersFromSdl(int sdlModifiers);

    QString displayText(const Binding& binding) const;
    QString displayText(Action action) const;

    ValidationResult validate(Action action, const Binding& binding) const;
    bool setBinding(Action action, const Binding& binding);
    void resetAction(Action action);
    void resetAll();

    // 供 QML 展示：包含动作 id、标题、说明、生效文本、是否自定义等字段。
    QVariantList rows(bool hasDesktopEnvironment) const;
    QString translatedTitle(Action action) const;

    // 持久化。load 对缺失、损坏、格式错误、非法值安全回退到默认配置。
    void load(QSettings& settings);
    void save(QSettings& settings) const;
    static QString settingsGroup() { return QStringLiteral("streamshortcuts"); }

    // 按默认主键查找动作，供既有提示文案（如 streamingShortcutText）复用生效配置。
    static Action actionForDefaultKey(int key);

signals:
    void bindingsChanged();

private:
    StreamingShortcuts();
    void persist();

    std::array<Binding, ActionCount> m_Bindings;
    std::array<bool, ActionCount> m_Customized;
};

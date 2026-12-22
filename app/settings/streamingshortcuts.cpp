#include "streamingshortcuts.h"

#include <QCoreApplication>
#include <QKeySequence>
#include <QSettings>
#include <QStringList>
#include <QVariantMap>

#include <cstring>

namespace {

// 与 SdlInputHandler::KeyCombo 一一对应；顺序固定，禁止重排。
constexpr std::array<StreamingShortcuts::Definition, StreamingShortcuts::ActionCount>
    kDefinitions = {
        { { StreamingShortcuts::Quit, "quit", Qt::Key_Q,
            QT_TRANSLATE_NOOP("ShortcutReference", "Disconnect stream"), nullptr, false },
          { StreamingShortcuts::UngrabInput, "ungrab_input", Qt::Key_Z,
            QT_TRANSLATE_NOOP("ShortcutReference", "Toggle mouse capture"), nullptr, true },
          { StreamingShortcuts::ToggleFullScreen, "toggle_fullscreen", Qt::Key_X,
            QT_TRANSLATE_NOOP("ShortcutReference", "Toggle fullscreen"), nullptr, true },
          { StreamingShortcuts::ToggleStatsOverlay, "toggle_stats", Qt::Key_S,
            QT_TRANSLATE_NOOP("ShortcutReference", "Toggle performance stats"), nullptr, false },
          { StreamingShortcuts::ToggleMouseMode, "toggle_mouse_mode", Qt::Key_M,
            QT_TRANSLATE_NOOP("ShortcutReference", "Switch relative and absolute mouse modes"),
            nullptr, false },
          { StreamingShortcuts::ToggleCursorHide, "toggle_cursor_hide", Qt::Key_C,
            QT_TRANSLATE_NOOP("ShortcutReference", "Toggle local rendering of the host cursor"),
            QT_TRANSLATE_NOOP("ShortcutReference", "Requires absolute mouse mode."), false },
          { StreamingShortcuts::ToggleMinimize, "toggle_minimize", Qt::Key_D,
            QT_TRANSLATE_NOOP("ShortcutReference", "Minimize stream window"), nullptr, true },
          { StreamingShortcuts::PasteText, "paste_text", Qt::Key_V,
            QT_TRANSLATE_NOOP("ShortcutReference", "Type clipboard text on the host"), nullptr,
            false },
          { StreamingShortcuts::TogglePointerRegionLock, "toggle_pointer_region_lock", Qt::Key_L,
            QT_TRANSLATE_NOOP("ShortcutReference", "Toggle pointer region lock"),
            QT_TRANSLATE_NOOP("ShortcutReference", "Requires absolute mouse mode."), false },
          { StreamingShortcuts::QuitAndExit, "quit_and_exit", Qt::Key_E,
            QT_TRANSLATE_NOOP("ShortcutReference", "Disconnect and quit Moonlight"), nullptr,
            false },
          { StreamingShortcuts::ToggleKeyboardGrab, "toggle_keyboard_grab", Qt::Key_K,
            QT_TRANSLATE_NOOP("ShortcutReference", "Toggle system shortcut capture"), nullptr,
            true },
          { StreamingShortcuts::ToggleOverlayMenu, "toggle_overlay_menu", Qt::Key_O,
            QT_TRANSLATE_NOOP("ShortcutReference", "Toggle overlay menu"),
            QT_TRANSLATE_NOOP("ShortcutReference", "Requires the overlay menu to be enabled."),
            false } }
    };

static_assert(kDefinitions.size() == StreamingShortcuts::ActionCount,
              "Every KeyCombo must have a shortcut definition");

// SDL KMOD_* 位值（SDL_keycode.h）：这些值是 SDL2 稳定 ABI，输入层无需依赖本模块。
constexpr int kSdlKmodShift = 0x0003;
constexpr int kSdlKmodCtrl = 0x00C0;
constexpr int kSdlKmodAlt = 0x0300;
constexpr int kSdlKmodGui = 0x0C00;

bool isAsciiLetterOrDigit(int key)
{
    return (key >= Qt::Key_A && key <= Qt::Key_Z) || (key >= Qt::Key_0 && key <= Qt::Key_9);
}

bool isFunctionKey(int key)
{
    return key >= Qt::Key_F1 && key <= Qt::Key_F24;
}

bool isPunctuationKey(int key)
{
    switch (key) {
    case Qt::Key_Minus:
    case Qt::Key_Equal:
    case Qt::Key_BracketLeft:
    case Qt::Key_BracketRight:
    case Qt::Key_Backslash:
    case Qt::Key_Semicolon:
    case Qt::Key_Apostrophe:
    case Qt::Key_Comma:
    case Qt::Key_Period:
    case Qt::Key_Slash:
    case Qt::Key_QuoteLeft:
        return true;
    default:
        return false;
    }
}

bool isNavigationKey(int key)
{
    switch (key) {
    case Qt::Key_Space:
    case Qt::Key_Tab:
    case Qt::Key_Backspace:
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Delete:
    case Qt::Key_Insert:
    case Qt::Key_Home:
    case Qt::Key_End:
    case Qt::Key_PageUp:
    case Qt::Key_PageDown:
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_Down:
        return true;
    default:
        return false;
    }
}

// 操作系统和主流桌面环境普遍保留的组合。仅做保守检测，无法覆盖第三方软件的全局快捷键。
bool isReservedBySystem(quint32 modifiers, int key)
{
    const bool ctrl = (modifiers & StreamingShortcuts::CtrlModifier) != 0;
    const bool alt = (modifiers & StreamingShortcuts::AltModifier) != 0;
    const bool shift = (modifiers & StreamingShortcuts::ShiftModifier) != 0;
    const bool meta = (modifiers & StreamingShortcuts::MetaModifier) != 0;

    // Windows: 安全注意键、任务管理器、窗口/系统菜单、切换窗口
    if (ctrl && alt && shift && key == Qt::Key_Delete) {
        return true;
    }
    if (ctrl && shift && key == Qt::Key_Escape) {
        return true;
    }
    if (alt && key == Qt::Key_Tab) {
        return true;
    }
    if (alt && (key == Qt::Key_Escape || key == Qt::Key_Space || key == Qt::Key_F4)) {
        return true;
    }
    if (meta && (key == Qt::Key_L || key == Qt::Key_R || key == Qt::Key_D || key == Qt::Key_E ||
                 key == Qt::Key_I || key == Qt::Key_Tab || key == Qt::Key_Space ||
                 key == Qt::Key_P || key == Qt::Key_X || key == Qt::Key_G)) {
        return true;
    }

    // Linux: 控制台切换、X server 终止；其他平台仅保守避开安全注意键。
#ifdef Q_OS_LINUX
    if (ctrl && alt && (key == Qt::Key_Backspace || isFunctionKey(key))) {
        return true;
    }
#else
    if (ctrl && alt && key == Qt::Key_Backspace) {
        return true;
    }
#endif

    // macOS: Command 系系统组合（meta 代表物理 Command 键）
#ifdef Q_OS_MACOS
    if (meta && (key == Qt::Key_Tab || key == Qt::Key_Space || key == Qt::Key_Q ||
                 key == Qt::Key_W || key == Qt::Key_Escape)) {
        return true;
    }
    if (meta && alt && key == Qt::Key_Escape) {
        return true;
    }
#else
    // Windows/Linux 主窗口内由 QShortcut 注册且不应被串流快捷键抢占的组合。
    if (ctrl && key == Qt::Key_K) {
        return true;
    }
#endif

    return false;
}

QString modifierName(quint32 modifier)
{
#ifdef Q_OS_MACOS
    switch (modifier) {
    case StreamingShortcuts::CtrlModifier:
        return QStringLiteral("\u2303"); // ⌃ Control
    case StreamingShortcuts::AltModifier:
        return QStringLiteral("\u2325"); // ⌥ Option
    case StreamingShortcuts::ShiftModifier:
        return QStringLiteral("\u21e7"); // ⇧ Shift
    case StreamingShortcuts::MetaModifier:
        return QStringLiteral("\u2318"); // ⌘ Command
    default:
        return QString();
    }
#else
    switch (modifier) {
    case StreamingShortcuts::CtrlModifier:
        return QStringLiteral("Ctrl");
    case StreamingShortcuts::AltModifier:
        return QStringLiteral("Alt");
    case StreamingShortcuts::ShiftModifier:
        return QStringLiteral("Shift");
    case StreamingShortcuts::MetaModifier:
        return QStringLiteral("Win");
    default:
        return QString();
    }
#endif
}

} // namespace

const std::array<StreamingShortcuts::Definition, StreamingShortcuts::ActionCount>&
StreamingShortcuts::definitions()
{
    return kDefinitions;
}

const StreamingShortcuts::Definition& StreamingShortcuts::definition(Action action)
{
    Q_ASSERT(action >= 0 && action < ActionCount);
    return kDefinitions[action];
}

StreamingShortcuts::Binding StreamingShortcuts::defaultBinding(Action action)
{
    const Definition& def = definition(action);
    return Binding{ CtrlModifier | AltModifier | ShiftModifier, def.defaultKey };
}

bool StreamingShortcuts::isModifierKey(int key)
{
    switch (key) {
    case Qt::Key_Control:
    case Qt::Key_Alt:
    case Qt::Key_Shift:
    case Qt::Key_Meta:
    case Qt::Key_AltGr:
        return true;
    default:
        return false;
    }
}

bool StreamingShortcuts::isSupportedKey(int key)
{
    return isAsciiLetterOrDigit(key) || isFunctionKey(key) || isPunctuationKey(key) ||
           isNavigationKey(key);
}

StreamingShortcuts* StreamingShortcuts::get()
{
    // 进程级单例，不析构：QSettings 的生命周期可能早于静态析构。
    static StreamingShortcuts* instance = new StreamingShortcuts();
    return instance;
}

StreamingShortcuts::StreamingShortcuts()
{
    for (int i = 0; i < ActionCount; ++i) {
        m_Bindings[i] = defaultBinding(static_cast<Action>(i));
        m_Customized[i] = false;
    }

    QSettings settings;
    load(settings);
}

quint32 StreamingShortcuts::nativeModifiersFromQt(Qt::KeyboardModifiers modifiers)
{
    quint32 native = NoModifier;
#ifdef Q_OS_MACOS
    // Qt 在 macOS 上把物理 Control 报成 Meta，把 Command 报成 Control。
    if (modifiers & Qt::MetaModifier) {
        native |= CtrlModifier;
    }
    if (modifiers & Qt::AltModifier) {
        native |= AltModifier;
    }
    if (modifiers & Qt::ShiftModifier) {
        native |= ShiftModifier;
    }
    if (modifiers & Qt::ControlModifier) {
        native |= MetaModifier;
    }
#else
    if (modifiers & Qt::ControlModifier) {
        native |= CtrlModifier;
    }
    if (modifiers & Qt::AltModifier) {
        native |= AltModifier;
    }
    if (modifiers & Qt::ShiftModifier) {
        native |= ShiftModifier;
    }
    if (modifiers & Qt::MetaModifier) {
        native |= MetaModifier;
    }
#endif
    return native;
}

Qt::KeyboardModifiers StreamingShortcuts::qtModifiersFromNative(quint32 nativeModifiers)
{
    Qt::KeyboardModifiers modifiers = Qt::NoModifier;
#ifdef Q_OS_MACOS
    if (nativeModifiers & CtrlModifier) {
        modifiers |= Qt::MetaModifier;
    }
    if (nativeModifiers & AltModifier) {
        modifiers |= Qt::AltModifier;
    }
    if (nativeModifiers & ShiftModifier) {
        modifiers |= Qt::ShiftModifier;
    }
    if (nativeModifiers & MetaModifier) {
        modifiers |= Qt::ControlModifier;
    }
#else
    if (nativeModifiers & CtrlModifier) {
        modifiers |= Qt::ControlModifier;
    }
    if (nativeModifiers & AltModifier) {
        modifiers |= Qt::AltModifier;
    }
    if (nativeModifiers & ShiftModifier) {
        modifiers |= Qt::ShiftModifier;
    }
    if (nativeModifiers & MetaModifier) {
        modifiers |= Qt::MetaModifier;
    }
#endif
    return modifiers;
}

quint32 StreamingShortcuts::nativeModifiersFromSdl(int sdlModifiers)
{
    quint32 native = NoModifier;
    if (sdlModifiers & kSdlKmodCtrl) {
        native |= CtrlModifier;
    }
    if (sdlModifiers & kSdlKmodAlt) {
        native |= AltModifier;
    }
    if (sdlModifiers & kSdlKmodShift) {
        native |= ShiftModifier;
    }
    if (sdlModifiers & kSdlKmodGui) {
        native |= MetaModifier;
    }
    return native;
}

QString StreamingShortcuts::displayText(const Binding& binding) const
{
    QStringList parts;
    if (binding.modifiers & CtrlModifier) {
        parts.append(modifierName(CtrlModifier));
    }
    if (binding.modifiers & AltModifier) {
        parts.append(modifierName(AltModifier));
    }
    if (binding.modifiers & ShiftModifier) {
        parts.append(modifierName(ShiftModifier));
    }
    if (binding.modifiers & MetaModifier) {
        parts.append(modifierName(MetaModifier));
    }
    if (binding.key != 0) {
        parts.append(QKeySequence(binding.key).toString(QKeySequence::NativeText));
    }
    return parts.join(QStringLiteral("+"));
}

QString StreamingShortcuts::displayText(Action action) const
{
    return displayText(binding(action));
}

StreamingShortcuts::Action StreamingShortcuts::match(quint32 nativeModifiers, int key) const
{
    for (int i = 0; i < ActionCount; ++i) {
        const Binding& candidate = m_Bindings[i];
        if (candidate.modifiers == nativeModifiers && candidate.key == key) {
            return static_cast<Action>(i);
        }
    }
    return ActionCount;
}

StreamingShortcuts::ValidationResult StreamingShortcuts::validate(Action action,
                                                                  const Binding& binding) const
{
    ValidationResult result;
    if (action < 0 || action >= ActionCount) {
        result.reason = InvalidKey;
        return result;
    }

    if (!isSupportedKey(binding.key) || isModifierKey(binding.key)) {
        result.reason = InvalidKey;
        return result;
    }
    if (binding.modifiers == NoModifier) {
        result.reason = MissingModifier;
        return result;
    }
    if (binding.modifiers & ~quint32(AllModifiers)) {
        result.reason = InvalidKey;
        return result;
    }
    if (isReservedBySystem(binding.modifiers, binding.key)) {
        result.reason = ReservedBySystem;
        return result;
    }

    for (int i = 0; i < ActionCount; ++i) {
        if (i == action) {
            continue;
        }
        if (m_Bindings[i] == binding) {
            result.reason = DuplicateAction;
            result.conflictAction = static_cast<Action>(i);
            return result;
        }
    }

    result.ok = true;
    return result;
}

bool StreamingShortcuts::setBinding(Action action, const Binding& binding)
{
    const ValidationResult result = validate(action, binding);
    if (!result.ok) {
        return false;
    }
    m_Bindings[action] = binding;
    m_Customized[action] = (binding != defaultBinding(action));
    persist();
    emit bindingsChanged();
    return true;
}

void StreamingShortcuts::resetAction(Action action)
{
    if (action < 0 || action >= ActionCount) {
        return;
    }
    m_Bindings[action] = defaultBinding(action);
    m_Customized[action] = false;
    persist();
    emit bindingsChanged();
}

void StreamingShortcuts::resetAll()
{
    for (int i = 0; i < ActionCount; ++i) {
        m_Bindings[i] = defaultBinding(static_cast<Action>(i));
        m_Customized[i] = false;
    }
    persist();
    emit bindingsChanged();
}

QVariantList StreamingShortcuts::rows(bool hasDesktopEnvironment) const
{
    QVariantList rows;
    for (const Definition& def : kDefinitions) {
        if (def.requiresDesktop && !hasDesktopEnvironment) {
            continue;
        }
        const Action action = def.action;
        rows.append(QVariantMap{
            { QStringLiteral("action"), int(action) },
            { QStringLiteral("id"), QString::fromLatin1(def.id) },
            { QStringLiteral("title"), QString::fromLatin1(def.title) },
            { QStringLiteral("description"),
              def.description ? QString::fromLatin1(def.description) : QString() },
            { QStringLiteral("keys"), displayText(action) },
            { QStringLiteral("customized"), m_Customized[action] },
            { QStringLiteral("requiresDesktop"), def.requiresDesktop },
            { QStringLiteral("editable"), true },
        });
    }
    return rows;
}

QString StreamingShortcuts::translatedTitle(Action action) const
{
    if (action < 0 || action >= ActionCount) {
        return QString();
    }
    return QCoreApplication::translate("ShortcutReference", definition(action).title);
}

void StreamingShortcuts::load(QSettings& settings)
{
    settings.beginGroup(settingsGroup());
    for (int i = 0; i < ActionCount; ++i) {
        const Definition& def = kDefinitions[i];
        const Binding fallback = defaultBinding(def.action);
        const QString raw = settings.value(QString::fromLatin1(def.id)).toString();
        Binding parsed = fallback;

        const QStringList parts = raw.split(QLatin1Char(','), Qt::KeepEmptyParts);
        if (parts.size() == 2) {
            bool modifiersOk = false;
            bool keyOk = false;
            const quint32 modifiers = parts.at(0).toUInt(&modifiersOk);
            const int key = parts.at(1).toInt(&keyOk);
            if (modifiersOk && keyOk && modifiers <= AllModifiers && isSupportedKey(key) &&
                !isModifierKey(key) && modifiers != NoModifier &&
                !isReservedBySystem(modifiers, key)) {
                parsed = Binding{ modifiers, key };
            }
        }

        m_Bindings[i] = parsed;
        m_Customized[i] = (parsed != fallback);
    }
    settings.endGroup();
}

void StreamingShortcuts::save(QSettings& settings) const
{
    settings.beginGroup(settingsGroup());
    for (int i = 0; i < ActionCount; ++i) {
        const Definition& def = kDefinitions[i];
        const QString key = QString::fromLatin1(def.id);
        if (m_Customized[i]) {
            settings.setValue(
                key, QStringLiteral("%1,%2").arg(m_Bindings[i].modifiers).arg(m_Bindings[i].key));
        } else {
            settings.remove(key);
        }
    }
    settings.endGroup();
}

void StreamingShortcuts::persist()
{
    QSettings settings;
    save(settings);
    settings.sync();
}

StreamingShortcuts::Action StreamingShortcuts::actionForDefaultKey(int key)
{
    for (const Definition& def : kDefinitions) {
        if (def.defaultKey == key) {
            return def.action;
        }
    }
    return ActionCount;
}

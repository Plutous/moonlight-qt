#include "settings/streamingshortcuts.h"

#include <QCoreApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <QVariantMap>

namespace {
int failures = 0;

void require(bool condition, const QString& message)
{
    if (!condition) {
        qWarning() << "FAIL:" << message;
        ++failures;
    }
}

using S = StreamingShortcuts;
using B = StreamingShortcuts::Binding;
constexpr quint32 kDefaultModifiers = S::CtrlModifier | S::AltModifier | S::ShiftModifier;
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    require(directory.isValid(), QStringLiteral("test settings directory must be available"));

    QSettings settings(directory.filePath("shortcuts.ini"), QSettings::IniFormat);
    S* shortcuts = S::get();

    // 1. 默认快捷键初始化：顺序与 KeyCombo 一致，修饰键为 Ctrl+Alt+Shift。
    for (int i = 0; i < S::ActionCount; ++i) {
        const auto action = static_cast<S::Action>(i);
        require(shortcuts->defaultBinding(action) ==
                    B{ kDefaultModifiers, S::definition(action).defaultKey },
                QStringLiteral("default binding for action %1").arg(i));
        require(!shortcuts->isCustomized(action),
                QStringLiteral("fresh action %1 must not be customized").arg(i));
    }

    // 2. 自定义快捷键保存与读取，使用稳定动作 id 而非界面文本。
    const B custom{ S::CtrlModifier | S::MetaModifier, Qt::Key_F5 };
    require(shortcuts->validate(S::ToggleFullScreen, custom).ok,
            QStringLiteral("four-modifier custom combo must be accepted"));
    require(shortcuts->setBinding(S::ToggleFullScreen, custom),
            QStringLiteral("setBinding must succeed for valid combo"));
    require(shortcuts->binding(S::ToggleFullScreen) == custom,
            QStringLiteral("effective binding must reflect custom combo"));
    require(shortcuts->isCustomized(S::ToggleFullScreen),
            QStringLiteral("customized flag must be set"));
    shortcuts->save(settings);
    require(settings.value(S::settingsGroup() + QStringLiteral("/toggle_fullscreen")).toString() ==
                QStringLiteral("%1,%2").arg(custom.modifiers).arg(custom.key),
            QStringLiteral("persisted combo must use stable action id and numeric encoding"));

    // 模拟重启：清空内存后从 QSettings 重新加载。
    shortcuts->resetAll();
    require(shortcuts->binding(S::ToggleFullScreen) ==
                shortcuts->defaultBinding(S::ToggleFullScreen),
            QStringLiteral("resetAll must restore defaults before reload"));
    shortcuts->load(settings);
    require(shortcuts->binding(S::ToggleFullScreen) == custom,
            QStringLiteral("custom combo must survive reload"));
    require(shortcuts->isCustomized(S::ToggleFullScreen),
            QStringLiteral("customized flag must survive reload"));

    // 3. 快捷键匹配与修饰键精确判断。
    require(shortcuts->match(custom.modifiers, custom.key) == S::ToggleFullScreen,
            QStringLiteral("exact custom combo must match"));
    require(shortcuts->match(custom.modifiers | S::ShiftModifier, custom.key) == S::ActionCount,
            QStringLiteral("extra modifier must not match"));
    require(shortcuts->match(custom.modifiers, Qt::Key_F6) == S::ActionCount,
            QStringLiteral("different key must not match"));
    require(shortcuts->match(S::NoModifier, custom.key) == S::ActionCount,
            QStringLiteral("missing modifiers must not match"));
    // 重复调用无副作用（自动重复事件由输入层过滤，匹配本身保持幂等）。
    require(shortcuts->match(custom.modifiers, custom.key) ==
                shortcuts->match(custom.modifiers, custom.key),
            QStringLiteral("match must be idempotent"));

    // 4. 修饰键体系转换（Qt / SDL / native）。
    require(S::nativeModifiersFromQt(Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier |
                                     Qt::MetaModifier) == S::AllModifiers,
            QStringLiteral("all Qt modifiers must map to all native modifiers"));
    require(S::nativeModifiersFromSdl(0x00C0 | 0x0300 | 0x0003 | 0x0C00) == S::AllModifiers,
            QStringLiteral("all SDL KMOD bits must map to all native modifiers"));
    require(S::qtModifiersFromNative(S::nativeModifiersFromQt(
                Qt::ControlModifier | Qt::AltModifier)) == (Qt::ControlModifier | Qt::AltModifier),
            QStringLiteral("Qt <-> native modifier round-trip must be stable"));

    // 5. 冲突检测：不同动作重复绑定、系统保留、无修饰键、无效按键。
    const auto duplicate = shortcuts->validate(S::Quit, custom);
    require(!duplicate.ok && duplicate.reason == S::DuplicateAction &&
                duplicate.conflictAction == S::ToggleFullScreen,
            QStringLiteral("duplicate combo must identify conflicting action"));

    const auto reserved = shortcuts->validate(S::Quit, B{ kDefaultModifiers, Qt::Key_Delete });
    require(!reserved.ok && reserved.reason == S::ReservedBySystem,
            QStringLiteral("Ctrl+Alt+Shift+Delete must be rejected as reserved"));

    const auto noModifier = shortcuts->validate(S::Quit, B{ S::NoModifier, Qt::Key_F9 });
    require(!noModifier.ok && noModifier.reason == S::MissingModifier,
            QStringLiteral("combo without modifier must be rejected"));

    const auto modifierAsKey = shortcuts->validate(S::Quit, B{ S::CtrlModifier, Qt::Key_Control });
    require(!modifierAsKey.ok && modifierAsKey.reason == S::InvalidKey,
            QStringLiteral("modifier key as primary key must be rejected"));

    const auto unknownKey = shortcuts->validate(S::Quit, B{ S::CtrlModifier, 0x123456 });
    require(!unknownKey.ok && unknownKey.reason == S::InvalidKey,
            QStringLiteral("unrecognized key must be rejected"));

    // 6. 配置缺失、损坏、格式错误时安全回退。
    settings.setValue(S::settingsGroup() + QStringLiteral("/quit"), QStringLiteral("garbage"));
    settings.setValue(S::settingsGroup() + QStringLiteral("/ungrab_input"),
                      QStringLiteral("999,999999"));
    settings.setValue(S::settingsGroup() + QStringLiteral("/toggle_stats"),
                      QStringLiteral("0,%1").arg(Qt::Key_F8));
    settings.setValue(S::settingsGroup() + QStringLiteral("/toggle_mouse_mode"),
                      QStringLiteral("7,0"));
    shortcuts->load(settings);
    require(shortcuts->binding(S::Quit) == shortcuts->defaultBinding(S::Quit),
            QStringLiteral("malformed value must fall back to default"));
    require(shortcuts->binding(S::UngrabInput) == shortcuts->defaultBinding(S::UngrabInput),
            QStringLiteral("out-of-range value must fall back to default"));
    require(shortcuts->binding(S::ToggleStatsOverlay) ==
                shortcuts->defaultBinding(S::ToggleStatsOverlay),
            QStringLiteral("modifier-less value must fall back to default"));
    require(shortcuts->binding(S::ToggleMouseMode) == shortcuts->defaultBinding(S::ToggleMouseMode),
            QStringLiteral("invalid key value must fall back to default"));
    require(shortcuts->binding(S::ToggleFullScreen) == custom,
            QStringLiteral("valid custom value must be preserved"));

    // 7. 单项恢复默认，不影响其他动作。
    shortcuts->resetAll();
    const B altCustom{ S::AltModifier, Qt::Key_F3 };
    require(shortcuts->setBinding(S::Quit, B{ S::CtrlModifier, Qt::Key_F2 }),
            QStringLiteral("custom quit combo must be accepted"));
    require(shortcuts->setBinding(S::ToggleStatsOverlay, altCustom),
            QStringLiteral("custom stats combo must be accepted"));
    shortcuts->resetAction(S::Quit);
    require(shortcuts->binding(S::Quit) == shortcuts->defaultBinding(S::Quit) &&
                !shortcuts->isCustomized(S::Quit),
            QStringLiteral("resetAction must restore only the target action"));
    require(shortcuts->binding(S::ToggleStatsOverlay) == altCustom,
            QStringLiteral("resetAction must not touch other actions"));

    // 8. 全部恢复默认，不重置其他串流设置。
    settings.setValue(QStringLiteral("unrelatedSetting"), 42);
    shortcuts->resetAll();
    shortcuts->save(settings);
    for (int i = 0; i < S::ActionCount; ++i) {
        const auto action = static_cast<S::Action>(i);
        require(shortcuts->binding(action) == shortcuts->defaultBinding(action) &&
                    !shortcuts->isCustomized(action),
                QStringLiteral("resetAll must restore action %1").arg(i));
        require(
            !settings.contains(S::settingsGroup() + QStringLiteral("/") + S::definition(action).id),
            QStringLiteral("resetAll must clear persisted override for %1")
                .arg(S::definition(action).id));
    }
    require(settings.value(QStringLiteral("unrelatedSetting")).toInt() == 42,
            QStringLiteral("resetAll must not reset unrelated settings"));

    // 9. 旧版本配置兼容与新增动作自动使用默认。
    QSettings legacy(directory.filePath("legacy.ini"), QSettings::IniFormat);
    legacy.setValue(QStringLiteral("defaultver"), 1);
    legacy.setValue(QStringLiteral("width"), 1920);
    shortcuts->load(legacy);
    for (int i = 0; i < S::ActionCount; ++i) {
        require(shortcuts->binding(static_cast<S::Action>(i)) ==
                    shortcuts->defaultBinding(static_cast<S::Action>(i)),
                QStringLiteral("legacy config must use defaults for all actions"));
    }
    // 仅保存部分动作时，其余动作自动使用默认。
    legacy.setValue(S::settingsGroup() + QStringLiteral("/quit"),
                    QStringLiteral("7,%1").arg(Qt::Key_Q));
    shortcuts->load(legacy);
    require(shortcuts->binding(S::Quit) == B{ kDefaultModifiers, Qt::Key_Q },
            QStringLiteral("stored legacy-like value must be honored"));
    require(shortcuts->binding(S::ToggleFullScreen) ==
                shortcuts->defaultBinding(S::ToggleFullScreen),
            QStringLiteral("newly added actions must default automatically"));

    // 10. 提示文案与实际生效配置一致。
    const QVariantList rows = shortcuts->rows(true);
    require(rows.size() == S::ActionCount, QStringLiteral("rows must include all actions"));
    for (const QVariant& rowVariant : rows) {
        const QVariantMap row = rowVariant.toMap();
        const auto action = static_cast<S::Action>(row.value(QStringLiteral("action")).toInt());
        require(row.value(QStringLiteral("keys")).toString() == shortcuts->displayText(action),
                QStringLiteral("row display text must match effective binding"));
        require(row.value(QStringLiteral("id")).toString() ==
                    QString::fromLatin1(S::definition(action).id),
                QStringLiteral("row id must be stable"));
    }
    require(S::actionForDefaultKey(Qt::Key_Q) == S::Quit,
            QStringLiteral("default key lookup must resolve Quit"));
    require(S::actionForDefaultKey(Qt::Key_O) == S::ToggleOverlayMenu,
            QStringLiteral("overlay menu key must resolve to its action"));
    require(S::actionForDefaultKey(Qt::Key_N) == S::ActionCount,
            QStringLiteral("host-forwarded Sunshine cursor key must not resolve to an action"));

    // 11. 悬浮菜单快捷键纳入统一配置：默认绑定、匹配与持久化。
    require(shortcuts->binding(S::ToggleOverlayMenu) == B{ kDefaultModifiers, Qt::Key_O },
            QStringLiteral("overlay menu default must be Ctrl+Alt+Shift+O"));
    const B overlayCustom{ S::CtrlModifier | S::AltModifier, Qt::Key_F10 };
    require(shortcuts->setBinding(S::ToggleOverlayMenu, overlayCustom),
            QStringLiteral("overlay menu combo must be configurable"));
    require(shortcuts->match(overlayCustom.modifiers, overlayCustom.key) == S::ToggleOverlayMenu,
            QStringLiteral("custom overlay menu combo must match"));
    require(shortcuts->match(kDefaultModifiers, Qt::Key_O) == S::ActionCount,
            QStringLiteral("old overlay menu combo must no longer match"));

    if (failures != 0) {
        qWarning() << failures << "check(s) failed";
        return 1;
    }
    qInfo() << "All shortcut_config checks passed";
    return 0;
}

import QtQuick
import QtQuick.Controls
import "."
import ".."
import "../theme"

import SdlGamepadKeyNavigation 1.0
import StreamingPreferences 1.0
import SystemProperties 1.0

SettingsCard {
    id: card
    title: qsTr("Shortcuts")
    searchCategory: "shortcuts"
    searchKeywords: "Shortcuts Hotkeys Keyboard Gamepad"

    property var mainWindowShortcuts: []
    property var keyboardShortcuts: StreamingPreferences.streamingShortcutRows()
    property int capturingAction: -1
    property int captureModifiers: 0
    property string captureError: ""

    readonly property var extraKeyboardShortcuts: [
        { title: qsTr("Toggle Sunshine video cursor"), keys: SystemProperties.sunshineCursorShortcutText,
          description: qsTr("Requires a compatible Sunshine host.") }
    ]

    // 手柄文案的刷新锚点：gamepadUiStyle 是带 NOTIFY 的属性（恒 >= 0），
    // 绑定里引用它后，插拔手柄或风格变化时按键名会重新求值。未连接时按
    // Xbox 名称回落，保证隐藏分类时设置搜索的关键词快照也有值。
    readonly property int gamepadUiStyle: SdlGamepadKeyNavigation.gamepadUiStyle
    readonly property string startButton: gamepadUiStyle >= 0
                                          ? SdlGamepadKeyNavigation.startButtonName() : ""

    // 分组标题。字号和字重与卡片标题同档，否则会淹没在下面一排同是亮色的行标题里；
    // 用正文亮色而不是强调色，避免和卡片标题「快捷键」看起来是同一级。
    component SectionTitle: Item {
        id: sectionTitle

        property string text: ""
        // 首个分组紧随卡片标题，其余分组上方多留一格把段落切开。
        property int topSpacing: 0

        width: parent ? parent.width : 0
        implicitHeight: topSpacing + sectionText.implicitHeight

        Rectangle {
            y: sectionTitle.topSpacing
            width: Theme.accentBar
            height: sectionText.implicitHeight
            color: Theme.accent
        }

        Text {
            id: sectionText
            x: Theme.accentBar + Theme.spaceSm
            y: sectionTitle.topSpacing
            width: Math.max(0, parent.width - x)
            text: sectionTitle.text
            color: Theme.text
            font.family: Theme.fontSans
            font.pointSize: Theme.fontCardTitle
            font.weight: Font.ExtraBold
            font.capitalization: Font.AllUppercase
            font.letterSpacing: Theme.tracking(Theme.fontCardTitle, 0.08)
            wrapMode: Text.Wrap
        }
    }

    // 只读行：主窗口快捷键、平台/主机端快捷键与手柄快捷键。
    component ShortcutRow: SettingsRow {
        id: shortcutRow
        required property string keys
        applicable: keys !== ""
        searchKeywords: keys
        Accessible.role: Accessible.StaticText
        Accessible.name: title + ", " + keys
        Accessible.description: description

        Text {
            width: Math.min(implicitWidth, Math.max(1, shortcutRow.width - 2 * Theme.spaceMd))
            text: shortcutRow.keys
            textFormat: Text.PlainText
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            color: Theme.text
            font.family: Theme.fontMono
            font.pointSize: Theme.fontBody
        }
    }

    // 可编辑行：右侧显示当前快捷键，点击进入录入状态；修改后显示单项恢复入口。
    component EditableShortcutRow: SettingsRow {
        id: shortcutRow
        required property var modelData
        readonly property int action: modelData.action
        readonly property bool modified: modelData.customized
        readonly property bool capturing: card.capturingAction === shortcutRow.action
        readonly property bool showError: shortcutRow.capturing && card.captureError !== ""
        readonly property string keysText: shortcutRow.capturing
                                           ? StreamingPreferences.formatStreamingShortcut(card.captureModifiers, 0)
                                           : modelData.keys

        title: qsTranslate("ShortcutReference", modelData.title)
        description: modelData.description ? qsTranslate("ShortcutReference", modelData.description) : ""
        applicable: !modelData.requiresDesktop || SystemProperties.hasDesktopEnvironment
        searchKeywords: qsTranslate("ShortcutReference", modelData.title) + " " + modelData.keys
        searchFocusTarget: keyButton
        Accessible.role: Accessible.Button
        Accessible.name: title + ", " + keysText
        Accessible.description: description

        Column {
            spacing: Theme.spaceXs

            Row {
                spacing: Theme.spaceSm

                FocusScope {
                    id: keyButton
                    property bool capturing: shortcutRow.capturing
                    implicitWidth: Math.max(120, keyLabel.implicitWidth + Theme.spaceMd * 2)
                    implicitHeight: 34

                    Panel {
                        anchors.fill: parent
                        fill: (keyButton.capturing || keyButton.activeFocus)
                              ? Theme.surface2 : Theme.surface
                        borderColor: (keyButton.capturing || keyButton.activeFocus)
                                     ? Theme.accent : Theme.lineStrong
                        borderWidth: keyButton.capturing || keyButton.activeFocus ? 2 : 1
                        shadowDepth: 4
                    }

                    Text {
                        id: keyLabel
                        anchors.centerIn: parent
                        width: Math.min(implicitWidth, parent.width - Theme.spaceMd)
                        text: keyButton.capturing ? shortcutRow.keysText + " ..." : shortcutRow.keysText
                        textFormat: Text.PlainText
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.NoWrap
                        elide: Text.ElideRight
                        color: Theme.text
                        font.family: Theme.fontMono
                        font.pointSize: Theme.fontBody
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            card.beginCapture(shortcutRow.action)
                            keyButton.forceActiveFocus()
                        }
                    }

                    // 录入期间消费所有按键，防止误触发滚动、页面导航或其他快捷键。
                    Keys.onPressed: function(event) {
                        if (!keyButton.capturing) {
                            return
                        }
                        card.handleCaptureKey(shortcutRow.action, event)
                    }
                    Keys.onReleased: function(event) {
                        if (!keyButton.capturing) {
                            return
                        }
                        event.accepted = true
                        card.captureModifiers = event.modifiers
                    }
                }

                HardButton {
                    visible: shortcutRow.modified && !shortcutRow.capturing
                    text: qsTr("Reset")
                    onClicked: {
                        card.cancelCapture()
                        StreamingPreferences.resetStreamingShortcut(shortcutRow.action)
                    }
                }
            }

            Text {
                visible: shortcutRow.showError
                width: Math.min(implicitWidth, Math.max(1, shortcutRow.width - 2 * Theme.spaceMd))
                text: card.captureError
                textFormat: Text.PlainText
                horizontalAlignment: Text.AlignRight
                wrapMode: Text.Wrap
                color: Theme.textSettingsSubtitle
                font.family: Theme.fontSans
                font.pointSize: Theme.fontSettingsSubtitle
            }
        }
    }

    Connections {
        target: StreamingPreferences
        function onStreamingShortcutsChanged() {
            card.keyboardShortcuts = StreamingPreferences.streamingShortcutRows()
        }
    }

    function isModifierKey(key) {
        return key === Qt.Key_Control || key === Qt.Key_Alt || key === Qt.Key_Shift ||
               key === Qt.Key_Meta || key === Qt.Key_AltGr
    }

    function beginCapture(action) {
        card.capturingAction = action
        card.captureModifiers = 0
        card.captureError = ""
    }

    function cancelCapture() {
        card.capturingAction = -1
        card.captureModifiers = 0
        card.captureError = ""
    }

    function conflictMessage(result) {
        switch (result.reason) {
        case 1: // DuplicateAction
            return qsTr("Already used by %1").arg(result.conflictTitle)
        case 2: // ReservedBySystem
            return qsTr("Reserved by the operating system")
        case 3: // InvalidKey
            return qsTr("Unsupported key combination")
        case 4: // NoModifier
            return qsTr("At least one modifier key is required (Ctrl, Alt, Shift or Win)")
        case 5: // ReservedByApp
            return qsTr("Reserved by Moonlight")
        default:
            return qsTr("Invalid shortcut")
        }
    }

    function handleCaptureKey(action, event) {
        event.accepted = true
        if (event.isAutoRepeat) {
            return
        }
        if (event.key === Qt.Key_Escape) {
            card.cancelCapture()
            return
        }
        // 修饰键单独按下只更新提示，不完成录入；依赖 event.modifiers 而非按下顺序。
        if (card.isModifierKey(event.key)) {
            card.captureModifiers = event.modifiers
            return
        }
        const result = StreamingPreferences.checkStreamingShortcut(action, event.modifiers, event.key)
        if (!result.ok) {
            card.captureError = card.conflictMessage(result)
            card.captureModifiers = event.modifiers
            return
        }
        StreamingPreferences.setStreamingShortcut(action, event.modifiers, event.key)
        card.cancelCapture()
    }

    // 整卡作为键盘/手柄的滚动焦点目标，进入分类时由 SettingsView 把焦点交到卡上（Esc 回到分类栏）。
    activeFocusOnTab: true
    signal scrollByRequested(int pixels)
    Keys.onUpPressed: scrollByRequested(-140)
    Keys.onDownPressed: scrollByRequested(140)

    onActiveFocusChanged: {
        if (activeFocus) {
            SdlGamepadKeyNavigation.suspendUiNavMode()
        }
        else {
            SdlGamepadKeyNavigation.resumeUiNavMode()
        }
    }

    // 分类切走后整页会隐藏；主动清掉焦点标记，避免隐藏的卡片继续持有
    // 焦点（挂着 UI 导航会挡住其他页面的手柄操作）。
    onVisibleChanged: {
        if (!visible) {
            card.cancelCapture()
            focus = false
        }
    }

    SectionTitle { text: qsTr("Keyboard shortcuts while streaming") }

    Repeater {
        model: card.keyboardShortcuts
        EditableShortcutRow {}
    }

    Repeater {
        model: card.extraKeyboardShortcuts
        ShortcutRow {
            required property var modelData
            title: modelData.title
            description: modelData.description
            keys: modelData.keys
        }
    }

    SettingsRow {
        id: restoreAllShortcutsRow
        title: qsTr("Restore all default keyboard shortcuts")
        description: qsTr("Only keyboard shortcuts are reset; other settings remain unchanged.")
        searchKeywords: "Restore all default keyboard shortcuts"
        applicable: SystemProperties.hasDesktopEnvironment

        HardButton {
            text: qsTr("Restore defaults")
            onClicked: resetAllShortcutsDialog.open()
        }
    }

    NavigableMessageDialog {
        id: resetAllShortcutsDialog
        text: qsTr("Restore all keyboard shortcuts to their defaults?")
        standardButtons: DialogButtonBox.Ok | DialogButtonBox.Cancel
        onAccepted: {
            card.cancelCapture()
            StreamingPreferences.resetAllStreamingShortcuts()
        }
    }

    SectionTitle {
        text: qsTr("Keyboard shortcuts in the main window") + " (" + qsTr("Read-only") + ")"
        visible: card.mainWindowShortcuts.length > 0
        topSpacing: Theme.spaceMd
    }

    Repeater {
        model: card.mainWindowShortcuts
        ShortcutRow {
            required property var modelData
            title: modelData.title
            description: modelData.description || ""
            keys: modelData.keys
        }
    }

    SectionTitle {
        text: qsTr("Gamepad shortcuts while streaming")
        topSpacing: Theme.spaceMd
    }

    ShortcutRow {
        title: qsTr("Disconnect stream")
        keys: gamepadUiStyle >= 0 && SdlGamepadKeyNavigation.gamepadQuitComboEnabled()
              ? SdlGamepadKeyNavigation.quitComboText(StreamingPreferences.gamepadQuitCombo,
                                                     StreamingPreferences.swapFaceButtons) : ""
        applicable: SdlGamepadKeyNavigation.gamepadQuitComboEnabled()
    }

    ShortcutRow {
        title: qsTr("Toggle performance stats")
        keys: gamepadUiStyle >= 0 ? [SdlGamepadKeyNavigation.selectButtonName(),
                              SdlGamepadKeyNavigation.leftShoulderName(),
                              SdlGamepadKeyNavigation.rightShoulderName(),
                              SdlGamepadKeyNavigation.faceButtonGlyph(StreamingPreferences.swapFaceButtons ? 3 : 2)].join(" + ") : ""
        applicable: true
    }

    ShortcutRow {
        title: qsTr("Open overlay menu")
        description: qsTr("Requires the overlay menu to be enabled and Gamepad Mouse to be off.")
        keys: qsTr("Hold %1").arg(card.startButton)
    }

    ShortcutRow {
        title: qsTr("Toggle Gamepad Mouse")
        description: qsTr("Requires Gamepad Mouse to be enabled.")
        keys: qsTr("Hold %1").arg(card.startButton)
    }

}

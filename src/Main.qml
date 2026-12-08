import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    objectName: "mainWindow"
    width: 1060
    height: 720
    minimumWidth: 720
    minimumHeight: 520
    visible: true
    title: qsTr("OmaDrawr")
    color: "transparent"

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property bool typing: searchField.activeFocus || renameField.activeFocus || help.opened
    readonly property var selected: backend.selectedEntry
    // Match Omarchy's launcher surface alpha while keeping panels at the
    // original opaque value so the application remains solid and readable.
    readonly property color backdropColor: Qt.rgba(theme.background.r, theme.background.g,
                                                   theme.background.b, 0.95)
    readonly property color panelColor: theme.colors.lighter_background || theme.background
    readonly property color mutedColor: theme.colors.muted || theme.foreground
    readonly property color modalScrimColor: Qt.rgba(theme.background.r, theme.background.g,
                                                     theme.background.b, theme.light ? 0.46 : 0.72)

    function iconUrl(icon, revision) {
        const source = backend.iconSource(icon)
        if (!source)
            return ""
        return source + (source.indexOf("?") >= 0 ? "&" : "?") + "rev=" + revision
    }

    function loadSelectedName() {
        renameField.text = selected && selected.defaultName ? selected.defaultName : ""
    }

    onActiveChanged: if (active) backend.refresh()

    Shortcut {
        sequence: "Ctrl+F"
        onActivated: { searchField.forceActiveFocus(); searchField.selectAll() }
    }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }
    Shortcut {
        sequence: "Up"
        enabled: !win.typing && backend.count > 0
        onActivated: backend.selectedIndex = Math.max(0, appList.currentIndex - 1)
    }
    Shortcut {
        sequence: "Down"
        enabled: !win.typing && backend.count > 0
        onActivated: backend.selectedIndex = Math.min(backend.count - 1, appList.currentIndex + 1)
    }
    Shortcut {
        sequence: "F2"
        enabled: !win.typing && selected && selected.canEdit
        onActivated: { renameField.forceActiveFocus(); renameField.selectAll() }
    }
    Shortcut {
        sequence: "Ctrl+H"
        enabled: !win.typing && selected && selected.canEdit
        onActivated: backend.setEntryVisible(selected.entryId, selected.hidden)
    }
    Shortcut {
        sequence: "?"
        enabled: !win.typing
        onActivated: help.open()
    }
    Shortcut {
        sequence: "Ctrl+Shift+R"
        enabled: !win.typing && backend.originalRestoreCandidateCount > 0
        onActivated: restoreOriginalDialog.open()
    }

    Timer {
        id: notificationTimer
        objectName: "notificationTimer"
        interval: 4000
        repeat: false
        property int notificationSerial: 0
        onTriggered: backend.clearMessages()
    }

    Rectangle {
        objectName: "windowBackdrop"
        anchors.fill: parent
        color: win.backdropColor
    }

    Item {
        id: contentRoot
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: contentLayout
            anchors.fill: parent
            anchors.margins: 24
            spacing: 16

            RowLayout {
                Layout.fillWidth: true
                spacing: 14

                Image {
                    objectName: "brandIcon"
                    source: brandIcon.source
                    sourceSize: Qt.size(42, 42)
                    Layout.preferredWidth: 42
                    Layout.preferredHeight: 42
                    fillMode: Image.PreserveAspectFit
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Label {
                        text: qsTr("OmaDrawr")
                        font.pixelSize: 23
                        font.weight: Font.DemiBold
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Find an application, rename it, change its icon, or hide/show it.")
                        color: win.mutedColor
                        elide: Text.ElideRight
                    }
                }

                ToolButton {
                    objectName: "shortcutButton"
                    text: "?"
                    font.pixelSize: 18
                    Material.roundedScale: theme.radius
                    onClicked: help.open()
                }

                Button {
                    objectName: "restoreOriginalButton"
                    visible: backend.originalRestoreCandidateCount > 0
                    text: qsTr("Restore original entries…")
                    Material.roundedScale: theme.radius
                    onClicked: restoreOriginalDialog.open()
                }
            }

            TextField {
                id: searchField
                objectName: "searchField"
                Layout.fillWidth: true
                placeholderText: qsTr("Search by displayed name, original name, or desktop filename")
                Material.roundedScale: theme.radius
                text: backend.searchText
                onTextEdited: backend.searchText = text
                onAccepted: appList.forceActiveFocus()
                Keys.onEscapePressed: {
                    text = ""
                    backend.searchText = ""
                    appList.forceActiveFocus()
                }
            }

            Item {
                id: notificationSlot
                objectName: "notificationSlot"
                Layout.fillWidth: true
                Layout.topMargin: notificationBanner.visible ? -8 : 0
                Layout.preferredHeight: notificationBanner.implicitHeight
                visible: backend.lastError !== "" || backend.lastStatus !== ""

                Rectangle {
                    id: notificationBanner
                    objectName: "notificationBanner"
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(760, parent.width)
                    implicitHeight: notificationLayout.implicitHeight
                    visible: backend.lastError !== "" || backend.lastStatus !== ""
                    radius: theme.radius
                    color: backend.lastError !== ""
                           ? Qt.rgba(theme.colors.red.r, theme.colors.red.g,
                                     theme.colors.red.b, 0.16)
                           : Qt.rgba(theme.accent.r, theme.accent.g,
                                     theme.accent.b, 0.12)
                    border.width: 1
                    border.color: backend.lastError !== "" ? theme.colors.red : theme.accent

                    RowLayout {
                        id: notificationLayout
                        anchors.fill: parent
                        spacing: 4

                        Label {
                            id: notificationMessage
                            objectName: "notificationMessage"
                            Layout.fillWidth: true
                            Layout.leftMargin: 12
                            Layout.topMargin: 10
                            Layout.bottomMargin: 10
                            text: backend.lastError !== "" ? backend.lastError : backend.lastStatus
                            wrapMode: Text.Wrap
                            color: theme.foreground
                        }

                        ToolButton {
                            objectName: "notificationCloseButton"
                            Layout.preferredWidth: 30
                            Layout.preferredHeight: 30
                            Layout.rightMargin: 5
                            Layout.topMargin: 5
                            Layout.alignment: Qt.AlignTop
                            text: "×"
                            font.pixelSize: 17
                            padding: 0
                            Accessible.name: qsTr("Dismiss notification")
                            onClicked: {
                                notificationTimer.stop()
                                backend.clearMessages()
                            }
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 16

                Rectangle {
                    Layout.preferredWidth: 390
                    Layout.minimumWidth: 290
                    Layout.fillHeight: true
                    radius: theme.radius
                    color: win.panelColor
                    border.width: 1
                    border.color: theme.colors.selection
                    clip: true

                    ListView {
                        id: appList
                        objectName: "applicationList"
                        anchors.fill: parent
                        anchors.margins: 6
                        clip: true
                        spacing: 2
                        model: backend
                        currentIndex: backend.selectedIndex
                        ScrollBar.vertical: ScrollBar {
                            objectName: "applicationListScrollBar"
                            policy: ScrollBar.AsNeeded
                            active: appList.contentHeight > appList.height
                            interactive: true
                            width: 8
                        }
                        onCurrentIndexChanged: {
                            if (currentIndex >= 0 && currentIndex !== backend.selectedIndex)
                                backend.selectedIndex = currentIndex
                        }

                        delegate: Rectangle {
                            id: appRow
                            required property int index
                            required property string entryId
                            required property string displayName
                            required property string originalName
                            required property string fileName
                            required property string iconName
                            required property bool hidden
                            required property bool canEdit
                            required property string ownership
                            required property bool nameChanged
                            required property bool visibilityChanged
                            required property string status
                            required property string drawerState
                            required property string visibilityDetail
                            required property bool visibilityToggleAvailable
                            required property bool canRestoreOriginal

                            width: ListView.view.width
                            height: 72
                            radius: Math.min(6, theme.radius)
                            color: ListView.isCurrentItem ? theme.colors.selection : "transparent"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 12

                                Image {
                                    source: win.iconUrl(appRow.iconName, backend.iconRevision)
                                    sourceSize: Qt.size(38, 38)
                                    Layout.preferredWidth: 38
                                    Layout.preferredHeight: 38
                                    fillMode: Image.PreserveAspectFit
                                    smooth: true
                                    mipmap: true
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Label {
                                        Layout.fillWidth: true
                                        text: appRow.displayName
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        visible: appRow.originalName !== appRow.displayName
                                        text: qsTr("Originally %1").arg(appRow.originalName)
                                        color: win.mutedColor
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: appRow.fileName
                                        color: win.mutedColor
                                        font.pixelSize: 11
                                        elide: Text.ElideMiddle
                                    }
                                }

                                ColumnLayout {
                                    spacing: 3
                                    Label {
                                        text: appRow.drawerState === "visible"
                                              ? qsTr("Visible")
                                              : appRow.drawerState === "hidden"
                                                ? qsTr("Hidden")
                                                : qsTr("Excluded")
                                        color: appRow.drawerState === "visible"
                                               ? theme.colors.green
                                               : appRow.drawerState === "hidden"
                                                 ? theme.colors.orange
                                                 : theme.colors.red
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                        horizontalAlignment: Text.AlignRight
                                    }
                                    Label {
                                        visible: !appRow.canEdit
                                        text: appRow.canRestoreOriginal ? qsTr("Override") : qsTr("Read-only")
                                        color: appRow.canRestoreOriginal ? theme.accent : win.mutedColor
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                        horizontalAlignment: Text.AlignRight
                                    }
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.selectEntry(appRow.entryId)
                            }
                        }
                    }

                    ColumnLayout {
                        anchors.centerIn: parent
                        width: parent.width - 48
                        visible: backend.count === 0
                        spacing: 8
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("No applications match")
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignHCenter
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Try another name or clear the search.")
                            color: win.mutedColor
                            wrapMode: Text.Wrap
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: theme.radius
                    color: "transparent"
                    border.width: 1
                    border.color: theme.colors.selection
                    clip: true

                    ScrollView {
                        anchors.fill: parent
                        contentWidth: availableWidth
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                        ColumnLayout {
                            width: Math.max(320, parent.width - 48)
                            x: 24
                            y: 24
                            spacing: 18

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 18

                                Image {
                                    source: win.selected.iconSource
                                            ? win.iconUrl(win.selected.iconName, backend.iconRevision)
                                            : ""
                                    sourceSize: Qt.size(76, 76)
                                    Layout.preferredWidth: 76
                                    Layout.preferredHeight: 76
                                    fillMode: Image.PreserveAspectFit
                                    smooth: true
                                    mipmap: true
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3
                                    Label {
                                        Layout.fillWidth: true
                                        text: win.selected.displayName || qsTr("Select an application")
                                        font.pixelSize: 27
                                        font.weight: Font.DemiBold
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        visible: win.selected.originalName
                                                 && win.selected.originalName !== win.selected.displayName
                                        text: qsTr("Original name: %1").arg(win.selected.originalName || "")
                                        color: win.mutedColor
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: win.selected.entryId || ""
                                        color: win.mutedColor
                                        font.pixelSize: 12
                                        elide: Text.ElideMiddle
                                    }
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                visible: !win.selected.canEdit
                                implicitHeight: readOnlyText.implicitHeight + 20
                                radius: theme.radius
                                color: Qt.rgba(theme.colors.orange.r, theme.colors.orange.g,
                                               theme.colors.orange.b, 0.13)
                                border.width: 1
                                border.color: theme.colors.orange
                                Label {
                                    id: readOnlyText
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    text: win.selected.status || qsTr("This entry is read-only")
                                    wrapMode: Text.Wrap
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                enabled: !!win.selected.canEdit
                                spacing: 8

                                Label {
                                    text: qsTr("Displayed name")
                                    font.weight: Font.DemiBold
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    TextField {
                                        id: renameField
                                        objectName: "renameField"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Name in the app drawer")
                                        Material.roundedScale: theme.radius
                                        onAccepted: saveNameButton.clicked()
                                        Keys.onPressed: function(event) {
                                            if (event.key === Qt.Key_Escape) {
                                                win.loadSelectedName()
                                                appList.forceActiveFocus()
                                                event.accepted = true
                                            }
                                        }
                                    }

                                    Button {
                                        id: saveNameButton
                                        objectName: "saveNameButton"
                                        text: qsTr("Save")
                                        highlighted: true
                                        Layout.preferredWidth: 88
                                        Material.roundedScale: theme.radius
                                        onClicked: {
                                            if (backend.renameEntry(win.selected.entryId, renameField.text))
                                                appList.forceActiveFocus()
                                        }
                                        contentItem: Label {
                                            text: saveNameButton.text
                                            font: saveNameButton.font
                                            color: theme.accentForeground
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                        background: Rectangle {
                                            color: saveNameButton.enabled ? theme.accent
                                                                          : theme.colors.selection
                                            radius: theme.radius
                                        }
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    visible: !!win.selected.localized
                                    text: qsTr("This entry has a localized name. Renaming changes its default name and preserves its localized names.")
                                    color: win.mutedColor
                                    font.pixelSize: 12
                                    wrapMode: Text.Wrap
                                }

                                Button {
                                    objectName: "restoreNameButton"
                                    visible: !!win.selected.nameChanged
                                    text: qsTr("Restore original name")
                                    flat: true
                                    Material.roundedScale: theme.radius
                                    onClicked: backend.restoreOriginalName(win.selected.entryId)
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 1
                                color: theme.colors.selection
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Label {
                                    text: qsTr("Drawer visibility")
                                    font.weight: Font.DemiBold
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: win.selected.drawerState === "visible"
                                          ? qsTr("Visible in the Omarchy drawer")
                                          : win.selected.drawerState === "hidden"
                                            ? qsTr("Hidden from the Omarchy drawer")
                                            : qsTr("Excluded from the Omarchy drawer")
                                    color: win.selected.drawerState === "visible"
                                           ? theme.colors.green
                                           : win.selected.drawerState === "hidden"
                                             ? theme.colors.orange
                                             : theme.colors.red
                                    font.weight: Font.DemiBold
                                    wrapMode: Text.Wrap
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: win.selected.visibilityDetail || ""
                                    color: win.mutedColor
                                    font.pixelSize: 12
                                    wrapMode: Text.Wrap
                                }
                                Button {
                                    id: visibilityButton
                                    objectName: "visibilityButton"
                                    enabled: !!win.selected.visibilityToggleAvailable
                                    text: win.selected.drawerState === "excluded"
                                          ? qsTr("Excluded by Omarchy")
                                          : win.selected.hidden
                                            ? qsTr("Show in drawer")
                                            : qsTr("Hide from drawer")
                                    Material.roundedScale: theme.radius
                                    onClicked: backend.setEntryVisible(win.selected.entryId,
                                                                        win.selected.hidden)
                                    background: Rectangle {
                                        color: visibilityButton.down
                                               ? theme.colors.selection
                                               : Qt.rgba(theme.colors.selection.r, theme.colors.selection.g,
                                                         theme.colors.selection.b, 0.72)
                                        border.width: 1
                                        border.color: theme.colors.edge || theme.colors.selection
                                        radius: theme.radius
                                    }
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 1
                                color: theme.colors.selection
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label {
                                    text: qsTr("Application icon")
                                    font.weight: Font.DemiBold
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 12
                                    Image {
                                        source: win.iconUrl(win.selected.iconName,
                                                            backend.iconRevision)
                                        sourceSize: Qt.size(48, 48)
                                        Layout.preferredWidth: 48
                                        Layout.preferredHeight: 48
                                        fillMode: Image.PreserveAspectFit
                                        smooth: true
                                        mipmap: true
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Label {
                                            Layout.fillWidth: true
                                            text: win.selected.hasCustomIcon
                                                  ? qsTr("Custom icon")
                                                  : win.selected.originalIcon
                                                    ? qsTr("Icon: %1").arg(win.selected.originalIcon)
                                                    : qsTr("No icon")
                                            color: win.mutedColor
                                            elide: Text.ElideMiddle
                                        }
                                        RowLayout {
                                            Button {
                                                objectName: "chooseIconButton"
                                                enabled: !!win.selected.canEdit
                                                text: qsTr("Choose PNG, SVG, or template…")
                                                Material.roundedScale: theme.radius
                                                onClicked: {
                                                    iconDialog.entryId = win.selected.entryId
                                                    iconDialog.open()
                                                }
                                            }
                                            Button {
                                                objectName: "restoreIconButton"
                                                visible: !!win.selected.hasCustomIcon
                                                enabled: !!win.selected.canRestoreIcon
                                                text: qsTr("Restore original icon")
                                                flat: true
                                                Material.roundedScale: theme.radius
                                                onClicked: backend.restoreOriginalIcon(win.selected.entryId)
                                            }
                                        }
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: !!win.selected.userLevel
                                spacing: 8
                                Label {
                                    Layout.fillWidth: true
                                    text: win.selected.canRestoreOriginal
                                          ? qsTr("Original entry available")
                                          : qsTr("No original system entry found")
                                    color: win.selected.canRestoreOriginal
                                           ? theme.colors.green
                                           : win.mutedColor
                                    font.weight: Font.DemiBold
                                    wrapMode: Text.Wrap
                                }
                                Button {
                                    objectName: "restoreOriginalEntryButton"
                                    visible: !!win.selected.canRestoreOriginal
                                    text: qsTr("Restore original entry")
                                    Material.roundedScale: theme.radius
                                    onClicked: {
                                        restoreEntryDialog.entryId = win.selected.entryId
                                        restoreEntryDialog.entryName = win.selected.displayName
                                        restoreEntryDialog.open()
                                    }
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Changes use a user-level desktop entry and never modify files under /usr/share/applications.")
                                color: win.mutedColor
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                            }

                            Item { Layout.preferredHeight: 12 }
                        }
                    }
                }
            }
        }
    }

    Connections {
        target: backend
        function onSelectedEntryChanged() { win.loadSelectedName() }
        function onMessagesChanged() {
            if (backend.lastError !== "" || backend.lastStatus !== "") {
                notificationTimer.notificationSerial += 1
                notificationTimer.restart()
            } else {
                notificationTimer.stop()
            }
        }
    }

    Connections {
        target: iconChooser
        function onFileChosen(path) {
            if (iconDialog.opened)
                backend.prepareCustomIcon(iconDialog.entryId, path)
        }
        function onFailed(message) {
            backend.reportIconSelectionError(message)
        }
    }

    Component.onCompleted: win.loadSelectedName()
    Component.onDestruction: notificationTimer.stop()

    Dialog {
        id: iconDialog
        objectName: "iconDialog"
        property string entryId: ""
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 22
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        Overlay.modal: Rectangle {
            objectName: "modalScrim"
            color: win.modalScrimColor
        }
        onOpened: {
            entryId = win.selected.entryId
            backend.discardPendingCustomIcon()
        }
        onClosed: backend.discardPendingCustomIcon()

        ColumnLayout {
            implicitWidth: 480
            spacing: 14
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Label {
                text: qsTr("Application icon")
                font.pixelSize: 22
                font.weight: Font.DemiBold
            }
            Image {
                objectName: "iconDialogPreview"
                source: backend.hasPendingIcon
                        ? backend.pendingIconSource
                        : win.iconUrl(win.selected.iconName, backend.iconRevision)
                sourceSize: Qt.size(96, 96)
                Layout.preferredWidth: 96
                Layout.preferredHeight: 96
                Layout.alignment: Qt.AlignHCenter
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
            }
            Label {
                Layout.fillWidth: true
                text: backend.pendingIconRendering
                      ? qsTr("Rendering with the current Omarchy theme…")
                      : backend.hasPendingIcon
                        ? qsTr("Selected icon")
                        : qsTr("Current icon")
                color: win.mutedColor
                horizontalAlignment: Text.AlignHCenter
            }
            Button {
                objectName: "iconDialogChooseButton"
                Layout.fillWidth: true
                text: qsTr("Choose PNG, SVG, or template…")
                Material.roundedScale: theme.radius
                onClicked: iconChooser.choose(qsTr("Choose an application icon"))
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Cancel")
                    Material.roundedScale: theme.radius
                    onClicked: iconDialog.close()
                }
                Button {
                    id: applyIconButton
                    objectName: "applyIconButton"
                    enabled: backend.hasPendingIcon && !backend.pendingIconRendering
                    text: qsTr("Apply icon")
                    highlighted: true
                    Material.roundedScale: theme.radius
                    contentItem: Label {
                        text: applyIconButton.text
                        font: applyIconButton.font
                        color: theme.accentForeground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        color: applyIconButton.enabled ? theme.accent
                                                       : theme.colors.selection
                        radius: theme.radius
                    }
                    onClicked: {
                        if (backend.applyPendingCustomIcon())
                            iconDialog.close()
                    }
                }
            }
        }
    }

    Dialog {
        id: restoreEntryDialog
        objectName: "restoreEntryDialog"
        property string entryId: ""
        property string entryName: ""
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 22
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        Overlay.modal: Rectangle {
            objectName: "modalScrim"
            color: win.modalScrimColor
        }

        ColumnLayout {
            implicitWidth: 470
            spacing: 14
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Label {
                text: qsTr("Restore original entry")
                font.pixelSize: 22
                font.weight: Font.DemiBold
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("The current user-level override for %1 will be backed up, then removed. Omarchy will use the lower-priority original entry again.")
                      .arg(restoreEntryDialog.entryName)
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Cancel")
                    Material.roundedScale: theme.radius
                    onClicked: restoreEntryDialog.close()
                }
                Button {
                    id: confirmRestoreEntryButton
                    objectName: "confirmRestoreEntryButton"
                    text: qsTr("Back up and restore")
                    highlighted: true
                    Material.roundedScale: theme.radius
                    contentItem: Label {
                        text: confirmRestoreEntryButton.text
                        font: confirmRestoreEntryButton.font
                        color: theme.accentForeground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        color: theme.accent
                        radius: theme.radius
                    }
                    onClicked: {
                        if (backend.restoreOriginalEntry(restoreEntryDialog.entryId))
                            restoreEntryDialog.close()
                    }
                }
            }
        }
    }

    Dialog {
        id: restoreOriginalDialog
        objectName: "restoreOriginalDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 22
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        Overlay.modal: Rectangle {
            objectName: "modalScrim"
            color: win.modalScrimColor
        }

        ColumnLayout {
            implicitWidth: 620
            spacing: 14
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                text: qsTr("Restore original entries")
                font.pixelSize: 22
                font.weight: Font.DemiBold
            }
            Label {
                Layout.fillWidth: true
                text: backend.originalRestoreUnavailableCount === 0
                      ? qsTr("%1 user-level overrides have matching original entries. All can be restored after a backup.")
                            .arg(backend.originalRestoreCandidateCount)
                      : qsTr("%1 user-level overrides have matching original entries. %2 can be restored after a backup. %3 need review and will be kept.")
                            .arg(backend.originalRestoreCandidateCount)
                            .arg(backend.originalRestoreAvailableCount)
                            .arg(backend.originalRestoreUnavailableCount)
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("No file will be removed until every affected override has been backed up. User-only entries without an original system entry are never deleted.")
                color: win.mutedColor
                wrapMode: Text.Wrap
            }

            ListView {
                objectName: "originalRestoreList"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(312, Math.max(60, backend.originalRestoreCandidateCount * 52))
                clip: true
                spacing: 2
                model: backend.originalRestorePreview
                delegate: Rectangle {
                    required property string entryId
                    required property string displayName
                    required property bool canRestore
                    required property string reason
                    width: ListView.view.width
                    height: 50
                    color: canRestore
                           ? Qt.rgba(theme.colors.green.r, theme.colors.green.g,
                                     theme.colors.green.b, 0.08)
                           : Qt.rgba(theme.colors.orange.r, theme.colors.orange.g,
                                     theme.colors.orange.b, 0.08)
                    radius: Math.min(4, theme.radius)

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 1
                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: displayName
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }
                            Label {
                                text: canRestore ? qsTr("Restore") : qsTr("Keep")
                                color: canRestore ? theme.colors.green : theme.colors.orange
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: entryId + " · " + reason
                            color: win.mutedColor
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Cancel")
                    Material.roundedScale: theme.radius
                    onClicked: restoreOriginalDialog.close()
                }
                Button {
                    id: confirmOriginalRestoreButton
                    objectName: "confirmOriginalRestoreButton"
                    enabled: backend.originalRestoreAvailableCount > 0
                    text: qsTr("Back up and restore")
                    highlighted: true
                    Material.roundedScale: theme.radius
                    contentItem: Label {
                        text: confirmOriginalRestoreButton.text
                        font: confirmOriginalRestoreButton.font
                        color: theme.accentForeground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        color: confirmOriginalRestoreButton.enabled ? theme.accent
                                                                    : theme.colors.selection
                        radius: theme.radius
                    }
                    onClicked: {
                        if (backend.restoreOriginalEntries())
                            restoreOriginalDialog.close()
                    }
                }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        Overlay.modal: Rectangle {
            objectName: "modalScrim"
            color: win.modalScrimColor
        }

        ColumnLayout {
            spacing: 10
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                text: qsTr("Keyboard")
                font.pixelSize: 21
                font.weight: Font.DemiBold
            }

            Repeater {
                model: [
                    { keys: "Ctrl+F", action: qsTr("Search applications") },
                    { keys: "↑ ↓", action: qsTr("Move through applications") },
                    { keys: "F2", action: qsTr("Edit the displayed name") },
                    { keys: "Ctrl+H", action: qsTr("Hide or show the selected application") },
                    { keys: "Ctrl+Shift+R", action: qsTr("Review original-entry restoration") },
                    { keys: "?", action: qsTr("Show or hide these shortcuts") },
                    { keys: "Ctrl+Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24
                    Label {
                        Layout.preferredWidth: 84
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}

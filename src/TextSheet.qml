import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Floating Rich Text & Thai Typography Inspector HUD docked on the right edge
// so every font, size, color, backdrop, and position change updates live on canvas.
Rectangle {
    id: panel

    signal draftUpdated(var props)
    signal committed()
    signal closeRequested()

    property real normX: 0.5
    property real normY: 0.5
    property int editingIndex: -1

    property string fontFamily: backend.defaultThaiFont
    property int fontSize: 42
    property bool bold: false
    property bool italic: false
    property bool underline: false
    property bool strikeout: false
    property string textAlign: "left"         // left | center | right
    property string backgroundStyle: "pill"   // none | shadow | outline | pill | box
    property color textColor: "#ffffff"
    property bool autoBackground: true
    property color backgroundColor: "#cc0e0e12"
    property real textOpacity: 1.0
    property real lineHeight: 1.32
    property real letterSpacing: 0.0
    property real textRotation: 0.0

    property bool fontPickerOpen: false
    property bool thaiFontsOnly: true
    property string fontSearchText: ""
    property bool advancedOpen: false

    readonly property bool inputActiveFocus: textEditor.activeFocus ||
                                             fontSearchInput.activeFocus ||
                                             textHexInput.activeFocus ||
                                             bgHexInput.activeFocus

    readonly property var textSwatches: [
        "#ffffff", "#111115", "#ff453a", "#ffd60a",
        "#30d158", "#0a84ff", "#ff9f0a", "#bf5af2"
    ]

    readonly property var bgSwatches: [
        "#cc0e0e12", "#e0f8f8fc", "#d8ff453a",
        "#d8ffd60a", "#d80a84ff", "#d830d158"
    ]

    readonly property var filteredFonts: {
        const all = backend.availableFonts || []
        const q = fontSearchText.trim().toLowerCase()
        const out = []
        for (let i = 0; i < all.length; ++i) {
            const f = all[i]
            if (thaiFontsOnly && !f.supportsThai)
                continue
            if (q.length > 0 && f.family.toLowerCase().indexOf(q) < 0)
                continue
            out.push(f)
        }
        return out
    }

    readonly property int thaiFontCount: {
        const all = backend.availableFonts || []
        let n = 0
        for (let i = 0; i < all.length; ++i) {
            if (all[i].supportsThai)
                ++n
        }
        return n
    }

    width: 326
    implicitHeight: Math.min(parent ? parent.height - 78 : 600, col.implicitHeight + 24)
    radius: theme.radius
    color: "#f218181f"
    border.color: "#343440"
    border.width: 1

    function colorHexString(c) {
        return Qt.color(c).toString().toUpperCase()
    }

    function currentProps() {
        return {
            x: normX,
            y: normY,
            text: textEditor.text,
            fontFamily: fontFamily,
            fontSize: fontSize,
            bold: bold,
            italic: italic,
            underline: underline,
            strikeout: strikeout,
            align: textAlign,
            backgroundStyle: backgroundStyle,
            color: textColor.toString(),
            backgroundColor: backgroundColor.toString(),
            autoBackground: autoBackground,
            opacity: textOpacity,
            lineHeight: lineHeight,
            letterSpacing: letterSpacing,
            rotation: textRotation
        }
    }

    function emitDraft() {
        if (!visible)
            return
        draftUpdated(currentProps())
    }

    function startNew(nx, ny, initialColor) {
        backend.setEditingAnnotationIndex(-1)
        editingIndex = -1
        normX = Math.max(0.0, Math.min(1.0, nx))
        normY = Math.max(0.0, Math.min(1.0, ny))
        if (initialColor !== undefined)
            textColor = initialColor
        if (!fontFamily || fontFamily.length === 0)
            fontFamily = backend.defaultThaiFont
        textEditor.text = ""
        textHexInput.text = colorHexString(textColor)
        bgHexInput.text = colorHexString(backgroundColor)
        fontPickerOpen = false
        emitDraft()
        textEditor.forceActiveFocus()
    }

    function loadExisting(index) {
        const props = backend.annotationProperties(index)
        if (!props || props.text === undefined)
            return
        editingIndex = index
        backend.setEditingAnnotationIndex(index)
        normX = props.x !== undefined ? props.x : 0.5
        normY = props.y !== undefined ? props.y : 0.5
        fontFamily = props.fontFamily || backend.defaultThaiFont
        fontSize = props.fontSize !== undefined ? props.fontSize : 42
        bold = !!props.bold
        italic = !!props.italic
        underline = !!props.underline
        strikeout = !!props.strikeout
        textAlign = props.align || "left"
        backgroundStyle = props.backgroundStyle || "pill"
        textColor = props.color || "#ffffff"
        autoBackground = props.autoBackground !== undefined ? !!props.autoBackground : true
        backgroundColor = props.backgroundColor || "#cc0e0e12"
        textOpacity = props.opacity !== undefined ? props.opacity : 1.0
        lineHeight = props.lineHeight !== undefined ? props.lineHeight : 1.32
        letterSpacing = props.letterSpacing !== undefined ? props.letterSpacing : 0.0
        textRotation = props.rotation !== undefined ? props.rotation : 0.0
        textEditor.text = props.text
        textHexInput.text = colorHexString(textColor)
        bgHexInput.text = colorHexString(backgroundColor)
        fontPickerOpen = false
        emitDraft()
        textEditor.forceActiveFocus()
    }

    function updatePosition(nx, ny) {
        normX = Math.max(0.0, Math.min(1.0, nx))
        normY = Math.max(0.0, Math.min(1.0, ny))
        emitDraft()
    }

    function commitText() {
        const trimmed = textEditor.text.trim()
        if (trimmed.length === 0) {
            if (editingIndex >= 0) {
                backend.deleteAnnotation(editingIndex)
                editingIndex = -1
            } else {
                backend.setEditingAnnotationIndex(-1)
            }
            committed()
            return
        }
        const props = currentProps()
        if (editingIndex >= 0)
            backend.updateTextAnnotation(editingIndex, props)
        else
            backend.addRichTextAnnotation(props)
        editingIndex = -1
        textEditor.text = ""
        committed()
    }

    function deleteEditing() {
        if (editingIndex >= 0) {
            backend.deleteAnnotation(editingIndex)
            editingIndex = -1
        } else {
            backend.setEditingAnnotationIndex(-1)
        }
        textEditor.text = ""
        committed()
    }

    function cancelEdit() {
        editingIndex = -1
        backend.setEditingAnnotationIndex(-1)
        closeRequested()
    }

    onFontFamilyChanged: emitDraft()
    onFontSizeChanged: emitDraft()
    onBoldChanged: emitDraft()
    onItalicChanged: emitDraft()
    onUnderlineChanged: emitDraft()
    onStrikeoutChanged: emitDraft()
    onTextAlignChanged: emitDraft()
    onBackgroundStyleChanged: emitDraft()
    onTextColorChanged: {
        if (!textHexInput.activeFocus)
            textHexInput.text = colorHexString(textColor)
        emitDraft()
    }
    onAutoBackgroundChanged: emitDraft()
    onBackgroundColorChanged: {
        if (!bgHexInput.activeFocus)
            bgHexInput.text = colorHexString(backgroundColor)
        emitDraft()
    }
    onTextOpacityChanged: emitDraft()
    onLineHeightChanged: emitDraft()
    onLetterSpacingChanged: emitDraft()
    onTextRotationChanged: emitDraft()

    MouseArea {
        anchors.fill: parent
        onWheel: function(wheel) { wheel.accepted = true }
    }

    Flickable {
        id: scrollArea
        anchors.fill: parent
        anchors.margins: 12
        contentWidth: width
        contentHeight: col.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: col
            width: parent.width
            spacing: 8

            // Header.
            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1

                    Text {
                        Layout.fillWidth: true
                        text: panel.editingIndex >= 0 ? qsTr("Edit Text") : qsTr("Add Text")
                        color: "#f4f4f6"
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }

                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Drag on canvas to move · Ctrl+Enter to place")
                        color: "#8a8a98"
                        font.pixelSize: 10
                        elide: Text.ElideRight
                    }
                }

                ToolButton {
                    Material.roundedScale: Math.min(4, theme.radius)
                    implicitWidth: 28
                    implicitHeight: 28
                    text: "✕"
                    font.pixelSize: 13
                    onClicked: panel.cancelEdit()
                }
            }

            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: "#2a2a32" }

            // Multi-line Thai & English text editor.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 70
                radius: Math.min(4, theme.radius)
                color: "#111116"
                border.color: textEditor.activeFocus ? theme.accent : "#32323e"
                border.width: textEditor.activeFocus ? 1.5 : 1

                Flickable {
                    id: editorFlick
                    anchors.fill: parent
                    anchors.margins: 8
                    contentWidth: width
                    contentHeight: Math.max(height, textEditor.contentHeight)
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds

                    TextEdit {
                        id: textEditor
                        width: editorFlick.width
                        height: Math.max(editorFlick.height, contentHeight)
                        color: "#f4f4f6"
                        selectionColor: theme.accent
                        selectedTextColor: theme.accentForeground
                        font.family: panel.fontFamily
                        font.pixelSize: 14
                        font.bold: panel.bold
                        font.italic: panel.italic
                        wrapMode: TextEdit.Wrap
                        selectByMouse: true
                        onTextChanged: panel.emitDraft()

                        Keys.onReturnPressed: function(event) {
                            if (event.modifiers & Qt.ControlModifier) {
                                panel.commitText()
                                event.accepted = true
                            } else {
                                event.accepted = false
                            }
                        }
                        Keys.onEnterPressed: function(event) {
                            if (event.modifiers & Qt.ControlModifier) {
                                panel.commitText()
                                event.accepted = true
                            } else {
                                event.accepted = false
                            }
                        }
                        Keys.onEscapePressed: function(event) {
                            panel.cancelEdit()
                            event.accepted = true
                        }
                    }

                    Text {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        visible: textEditor.text.length === 0
                        text: qsTr("Type Thai or English text…")
                        color: "#6e6e7c"
                        font.family: panel.fontFamily
                        font.pixelSize: 13
                        wrapMode: Text.WordWrap
                    }
                }
            }

            // Font Picker header button (shows live font & Thai specimen).
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Font")
                        color: "#b4b4c2"
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                    Text {
                        text: {
                            void translator.language
                            const c = Number(panel.thaiFontCount).toLocaleString(Qt.locale(), 'f', 0)
                            return qsTr("%1 Thai fonts").arg(c)
                        }
                        color: "#7e7e8c"
                        font.pixelSize: 10
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 36
                    radius: Math.min(4, theme.radius)
                    color: fontBtnMa.containsMouse ? "#20202a" : "#131319"
                    border.color: panel.fontPickerOpen ? theme.accent : "#32323e"
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 8

                        Text {
                            Layout.fillWidth: true
                            text: panel.fontFamily || backend.defaultThaiFont
                            color: "#f0f0f6"
                            font.family: panel.fontFamily
                            font.pixelSize: 13
                            elide: Text.ElideRight
                        }

                        Text {
                            text: "กขค"
                            color: theme.accent
                            font.family: panel.fontFamily
                            font.pixelSize: 13
                        }

                        Text {
                            text: panel.fontPickerOpen ? "▴" : "▾"
                            color: "#9a9aa8"
                            font.pixelSize: 12
                        }
                    }

                    MouseArea {
                        id: fontBtnMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: panel.fontPickerOpen = !panel.fontPickerOpen
                    }
                }

                // Inline expandable Font Browser with Thai filter & search.
                Rectangle {
                    visible: panel.fontPickerOpen
                    Layout.fillWidth: true
                    Layout.preferredHeight: 224
                    radius: Math.min(4, theme.radius)
                    color: "#111116"
                    border.color: "#32323e"
                    border.width: 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 28
                                radius: Math.min(4, theme.radius)
                                color: "#191922"
                                border.color: fontSearchInput.activeFocus ? theme.accent : "#2e2e38"
                                border.width: 1

                                TextInput {
                                    id: fontSearchInput
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    verticalAlignment: TextInput.AlignVCenter
                                    color: "#f0f0f6"
                                    selectionColor: theme.accent
                                    selectedTextColor: theme.accentForeground
                                    font.pixelSize: 12
                                    clip: true
                                    selectByMouse: true
                                    text: panel.fontSearchText
                                    onTextChanged: panel.fontSearchText = text
                                    Keys.onEscapePressed: function(event) {
                                        panel.fontPickerOpen = false
                                        event.accepted = true
                                    }
                                }

                                Text {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    verticalAlignment: Text.AlignVCenter
                                    visible: fontSearchInput.text.length === 0
                                    text: qsTr("Search font…")
                                    color: "#6e6e7c"
                                    font.pixelSize: 11
                                }
                            }

                            // Thai-only vs All toggle.
                            Rectangle {
                                implicitWidth: thFilterLbl.implicitWidth + 12
                                implicitHeight: 28
                                radius: Math.min(4, theme.radius)
                                color: panel.thaiFontsOnly ? theme.accent : "#1c1c24"
                                border.color: panel.thaiFontsOnly ? theme.accent : "#32323e"
                                border.width: 1

                                Text {
                                    id: thFilterLbl
                                    anchors.centerIn: parent
                                    text: panel.thaiFontsOnly ? qsTr("Thai") : qsTr("All")
                                    color: panel.thaiFontsOnly ? theme.accentForeground : "#c8c8d4"
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: panel.thaiFontsOnly = !panel.thaiFontsOnly
                                }
                            }
                        }

                        ListView {
                            id: fontListView
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            spacing: 2
                            boundsBehavior: Flickable.StopAtBounds
                            model: panel.filteredFonts
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                            delegate: Rectangle {
                                required property var modelData
                                readonly property bool selected: panel.fontFamily === modelData.family
                                width: fontListView.width
                                height: 32
                                radius: Math.min(4, theme.radius)
                                color: selected ? theme.accent : (fMa.containsMouse ? "#22222c" : "transparent")

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    spacing: 6

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.family
                                        color: selected ? theme.accentForeground : "#e8e8f0"
                                        font.family: modelData.family
                                        font.pixelSize: 12
                                        font.weight: selected ? Font.DemiBold : Font.Normal
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        text: modelData.supportsThai ? "กขค" : "Aa"
                                        color: selected ? theme.accentForeground : "#9c9caa"
                                        font.family: modelData.family
                                        font.pixelSize: 12
                                    }

                                    Rectangle {
                                        visible: modelData.supportsThai
                                        implicitWidth: 20
                                        implicitHeight: 15
                                        radius: Math.min(3, theme.radius)
                                        color: selected ? "#33000000" : "#262634"
                                        border.color: selected ? theme.accentForeground : "#3c3c4c"
                                        border.width: 1

                                        Text {
                                            anchors.centerIn: parent
                                            text: "TH"
                                            color: selected ? theme.accentForeground : theme.accent
                                            font.pixelSize: 8
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                MouseArea {
                                    id: fMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        panel.fontFamily = modelData.family
                                        panel.fontPickerOpen = false
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Size slider & presets.
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Size")
                        color: "#b4b4c2"
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }

                    Repeater {
                        model: [
                            { label: "S", size: 24 },
                            { label: "M", size: 42 },
                            { label: "L", size: 68 },
                            { label: "XL", size: 104 }
                        ]

                        Rectangle {
                            required property var modelData
                            readonly property bool active: Math.abs(panel.fontSize - modelData.size) <= 2
                            implicitWidth: 24
                            implicitHeight: 20
                            radius: Math.min(4, theme.radius)
                            color: active ? theme.accent : (szMa.containsMouse ? "#262632" : "#181820")
                            border.color: active ? theme.accent : "#30303c"
                            border.width: 1

                            Text {
                                anchors.centerIn: parent
                                text: modelData.label
                                color: active ? theme.accentForeground : "#c8c8d4"
                                font.pixelSize: 10
                                font.weight: Font.DemiBold
                            }

                            MouseArea {
                                id: szMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: panel.fontSize = modelData.size
                            }
                        }
                    }

                    Text {
                        text: {
                            void translator.language
                            return Number(panel.fontSize).toLocaleString(Qt.locale(), 'f', 0)
                        }
                        color: "#e8e8f0"
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        Layout.leftMargin: 4
                    }
                }

                Slider {
                    Layout.fillWidth: true
                    Material.accent: theme.accent
                    from: 12
                    to: 180
                    stepSize: 2
                    value: panel.fontSize
                    onMoved: panel.fontSize = Math.round(value)
                }
            }

            // Style (B / I / U / S) + Alignment (Left / Center / Right).
            RowLayout {
                Layout.fillWidth: true
                spacing: 4

                Repeater {
                    model: [
                        { id: "bold", label: "B", tip: qsTr("Bold"), active: panel.bold, isBold: true, isItalic: false, isUnder: false, isStrike: false },
                        { id: "italic", label: "I", tip: qsTr("Italic"), active: panel.italic, isBold: false, isItalic: true, isUnder: false, isStrike: false },
                        { id: "underline", label: "U", tip: qsTr("Underline"), active: panel.underline, isBold: false, isItalic: false, isUnder: true, isStrike: false },
                        { id: "strikeout", label: "S", tip: qsTr("Strikeout"), active: panel.strikeout, isBold: false, isItalic: false, isUnder: false, isStrike: true }
                    ]

                    Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: 28
                        radius: Math.min(4, theme.radius)
                        color: modelData.active ? theme.accent : (stMa.containsMouse ? "#262632" : "#14141a")
                        border.color: modelData.active ? theme.accent : "#30303c"
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: modelData.label
                            color: modelData.active ? theme.accentForeground : "#e0e0ea"
                            font.pixelSize: 12
                            font.bold: modelData.isBold
                            font.italic: modelData.isItalic
                            font.underline: modelData.isUnder
                            font.strikeout: modelData.isStrike
                        }

                        ToolTip.visible: stMa.containsMouse
                        ToolTip.text: modelData.tip

                        MouseArea {
                            id: stMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (modelData.id === "bold") panel.bold = !panel.bold
                                else if (modelData.id === "italic") panel.italic = !panel.italic
                                else if (modelData.id === "underline") panel.underline = !panel.underline
                                else if (modelData.id === "strikeout") panel.strikeout = !panel.strikeout
                            }
                        }
                    }
                }

                Rectangle { implicitWidth: 1; implicitHeight: 20; color: "#32323d"; Layout.leftMargin: 2; Layout.rightMargin: 2 }

                Repeater {
                    model: [
                        { id: "left", label: "≡", tip: qsTr("Align Left") },
                        { id: "center", label: "☰", tip: qsTr("Align Center") },
                        { id: "right", label: "≣", tip: qsTr("Align Right") }
                    ]

                    Rectangle {
                        required property var modelData
                        readonly property bool active: panel.textAlign === modelData.id
                        Layout.fillWidth: true
                        implicitHeight: 28
                        radius: Math.min(4, theme.radius)
                        color: active ? theme.accent : (alMa.containsMouse ? "#262632" : "#14141a")
                        border.color: active ? theme.accent : "#30303c"
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: modelData.label
                            color: active ? theme.accentForeground : "#e0e0ea"
                            font.pixelSize: 13
                        }

                        ToolTip.visible: alMa.containsMouse
                        ToolTip.text: modelData.tip

                        MouseArea {
                            id: alMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: panel.textAlign = modelData.id
                        }
                    }
                }
            }

            // Text Style / Backdrop mode.
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 5

                Text {
                    text: qsTr("Style")
                    color: "#b4b4c2"
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    Repeater {
                        model: [
                            { id: "none", label: qsTr("Plain") },
                            { id: "shadow", label: qsTr("Shadow") },
                            { id: "outline", label: qsTr("Outline") },
                            { id: "pill", label: qsTr("Pill") },
                            { id: "box", label: qsTr("Box") }
                        ]

                        Rectangle {
                            required property var modelData
                            readonly property bool active: panel.backgroundStyle === modelData.id
                            Layout.fillWidth: true
                            implicitHeight: 26
                            radius: Math.min(4, theme.radius)
                            color: active ? theme.accent : (bgStMa.containsMouse ? "#262632" : "#14141a")
                            border.color: active ? theme.accent : "#30303c"
                            border.width: 1

                            Text {
                                anchors.centerIn: parent
                                width: parent.width - 4
                                horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideRight
                                text: modelData.label
                                color: active ? theme.accentForeground : "#d4d4de"
                                font.pixelSize: 10
                                font.weight: active ? Font.DemiBold : Font.Normal
                            }

                            MouseArea {
                                id: bgStMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: panel.backgroundStyle = modelData.id
                            }
                        }
                    }
                }
            }

            // Text Color swatches + hex input.
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 5

                RowLayout {
                    Layout.fillWidth: true

                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Text Color")
                        color: "#b4b4c2"
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }

                    Rectangle {
                        implicitWidth: 74
                        implicitHeight: 22
                        radius: Math.min(4, theme.radius)
                        color: "#111116"
                        border.color: textHexInput.activeFocus ? theme.accent : "#30303c"
                        border.width: 1

                        TextInput {
                            id: textHexInput
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            anchors.rightMargin: 6
                            verticalAlignment: TextInput.AlignVCenter
                            color: "#e4e4ee"
                            selectionColor: theme.accent
                            selectedTextColor: theme.accentForeground
                            font.family: "monospace"
                            font.pixelSize: 10
                            selectByMouse: true
                            text: panel.colorHexString(panel.textColor)
                            onEditingFinished: {
                                const trimmed = text.trim()
                                if (/^#[0-9a-fA-F]{6}([0-9a-fA-F]{2})?$/.test(trimmed))
                                    panel.textColor = trimmed
                                else
                                    text = panel.colorHexString(panel.textColor)
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Repeater {
                        model: panel.textSwatches

                        Rectangle {
                            required property string modelData
                            readonly property bool selected: Qt.colorEqual(panel.textColor, modelData)
                            implicitWidth: 22
                            implicitHeight: 22
                            radius: 11
                            color: modelData
                            border.color: selected ? theme.accent : "#5a5a68"
                            border.width: selected ? 2.5 : 1

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: panel.textColor = modelData
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }
                }
            }

            // Background / Outline / Shadow color row.
            ColumnLayout {
                visible: panel.backgroundStyle !== "none"
                Layout.fillWidth: true
                spacing: 5

                RowLayout {
                    Layout.fillWidth: true

                    Text {
                        Layout.fillWidth: true
                        text: panel.backgroundStyle === "outline"
                              ? qsTr("Outline Color")
                              : (panel.backgroundStyle === "shadow" ? qsTr("Shadow Color") : qsTr("Background"))
                        color: "#b4b4c2"
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }

                    Rectangle {
                        visible: !panel.autoBackground
                        implicitWidth: 78
                        implicitHeight: 22
                        radius: Math.min(4, theme.radius)
                        color: "#111116"
                        border.color: bgHexInput.activeFocus ? theme.accent : "#30303c"
                        border.width: 1

                        TextInput {
                            id: bgHexInput
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            anchors.rightMargin: 6
                            verticalAlignment: TextInput.AlignVCenter
                            color: "#e4e4ee"
                            selectionColor: theme.accent
                            selectedTextColor: theme.accentForeground
                            font.family: "monospace"
                            font.pixelSize: 10
                            selectByMouse: true
                            text: panel.colorHexString(panel.backgroundColor)
                            onEditingFinished: {
                                const trimmed = text.trim()
                                if (/^#[0-9a-fA-F]{6}([0-9a-fA-F]{2})?$/.test(trimmed))
                                    panel.backgroundColor = trimmed
                                else
                                    text = panel.colorHexString(panel.backgroundColor)
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Rectangle {
                        implicitWidth: autoBgLbl.implicitWidth + 14
                        implicitHeight: 22
                        radius: Math.min(4, theme.radius)
                        color: panel.autoBackground ? theme.accent : "#181820"
                        border.color: panel.autoBackground ? theme.accent : "#343440"
                        border.width: 1

                        Text {
                            id: autoBgLbl
                            anchors.centerIn: parent
                            text: qsTr("Auto")
                            color: panel.autoBackground ? theme.accentForeground : "#c8c8d4"
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: panel.autoBackground = true
                        }
                    }

                    Repeater {
                        model: panel.bgSwatches

                        Rectangle {
                            required property string modelData
                            readonly property bool selected: !panel.autoBackground && Qt.colorEqual(panel.backgroundColor, modelData)
                            implicitWidth: 20
                            implicitHeight: 20
                            radius: 10
                            color: modelData
                            border.color: selected ? theme.accent : "#5a5a68"
                            border.width: selected ? 2.5 : 1

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    panel.autoBackground = false
                                    panel.backgroundColor = modelData
                                }
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }
                }
            }

            // Collapsible Advanced Typography (Opacity, Line Spacing, Letter Spacing, Rotation).
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 28
                radius: Math.min(4, theme.radius)
                color: advMa.containsMouse ? "#20202a" : "#15151c"
                border.color: "#2c2c38"
                border.width: 1

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10

                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Spacing, Opacity & Rotation")
                        color: "#b4b4c2"
                        font.pixelSize: 11
                        font.weight: Font.Medium
                    }

                    Text {
                        text: panel.advancedOpen ? "▴" : "▾"
                        color: "#8e8e9c"
                        font.pixelSize: 11
                    }
                }

                MouseArea {
                    id: advMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: panel.advancedOpen = !panel.advancedOpen
                }
            }

            ColumnLayout {
                visible: panel.advancedOpen
                Layout.fillWidth: true
                spacing: 6

                // Opacity.
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    RowLayout {
                        Layout.fillWidth: true
                        Text { Layout.fillWidth: true; text: qsTr("Opacity"); color: "#b4b4c2"; font.pixelSize: 11 }
                        Text {
                            text: {
                                void translator.language
                                return qsTr("%1%").arg(Number(Math.round(panel.textOpacity * 100)).toLocaleString(Qt.locale(), 'f', 0))
                            }
                            color: "#9a9aa6"
                            font.pixelSize: 11
                        }
                    }
                    Slider {
                        Layout.fillWidth: true
                        Material.accent: theme.accent
                        from: 0.1; to: 1.0; stepSize: 0.05
                        value: panel.textOpacity
                        onMoved: panel.textOpacity = value
                    }
                }

                // Line spacing.
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    RowLayout {
                        Layout.fillWidth: true
                        Text { Layout.fillWidth: true; text: qsTr("Line Spacing"); color: "#b4b4c2"; font.pixelSize: 11 }
                        Text {
                            text: {
                                void translator.language
                                return Number(panel.lineHeight).toLocaleString(Qt.locale(), 'f', 2) + "×"
                            }
                            color: "#9a9aa6"
                            font.pixelSize: 11
                        }
                    }
                    Slider {
                        Layout.fillWidth: true
                        Material.accent: theme.accent
                        from: 1.0; to: 2.2; stepSize: 0.04
                        value: panel.lineHeight
                        onMoved: panel.lineHeight = value
                    }
                }

                // Letter spacing.
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    RowLayout {
                        Layout.fillWidth: true
                        Text { Layout.fillWidth: true; text: qsTr("Letter Spacing"); color: "#b4b4c2"; font.pixelSize: 11 }
                        Text {
                            text: {
                                void translator.language
                                const v = Number(panel.letterSpacing).toLocaleString(Qt.locale(), 'f', 1)
                                return v + " px"
                            }
                            color: "#9a9aa6"
                            font.pixelSize: 11
                        }
                    }
                    Slider {
                        Layout.fillWidth: true
                        Material.accent: theme.accent
                        from: -2.0; to: 16.0; stepSize: 0.5
                        value: panel.letterSpacing
                        onMoved: panel.letterSpacing = value
                    }
                }

                // Rotation.
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    RowLayout {
                        Layout.fillWidth: true
                        Text { Layout.fillWidth: true; text: qsTr("Rotation"); color: "#b4b4c2"; font.pixelSize: 11 }
                        Text {
                            text: {
                                void translator.language
                                return Number(Math.round(panel.textRotation)).toLocaleString(Qt.locale(), 'f', 0) + "°"
                            }
                            color: panel.textRotation !== 0 ? theme.accent : "#9a9aa6"
                            font.pixelSize: 11
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: panel.textRotation = 0
                            }
                        }
                    }
                    Slider {
                        Layout.fillWidth: true
                        Material.accent: theme.accent
                        from: -180; to: 180; stepSize: 1
                        value: panel.textRotation
                        onMoved: panel.textRotation = Math.round(value)
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: "#2a2a32" }

            // Primary action buttons.
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Button {
                    id: placeBtn
                    Layout.fillWidth: true
                    implicitHeight: 34
                    enabled: textEditor.text.trim().length > 0
                    Material.roundedScale: Math.min(4, theme.radius)
                    text: panel.editingIndex >= 0 ? qsTr("Update Text") : qsTr("Place Text")
                    contentItem: Text {
                        text: placeBtn.text
                        color: placeBtn.enabled ? theme.accentForeground : "#686876"
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        radius: Math.min(4, theme.radius)
                        color: placeBtn.enabled ? theme.accent : "#25252e"
                        opacity: placeBtn.down ? 0.85 : (placeBtn.hovered ? 0.92 : 1.0)
                    }
                    onClicked: panel.commitText()
                }

                Button {
                    id: deleteTextBtn
                    visible: panel.editingIndex >= 0
                    implicitHeight: 34
                    leftPadding: 10
                    rightPadding: 10
                    Material.roundedScale: Math.min(4, theme.radius)
                    text: qsTr("Delete")
                    contentItem: Text {
                        text: deleteTextBtn.text
                        color: "#ff9aa4"
                        font.pixelSize: 12
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        radius: Math.min(4, theme.radius)
                        color: deleteTextBtn.hovered ? "#341c20" : "#221417"
                        border.color: "#5c2a32"
                        border.width: 1
                    }
                    onClicked: panel.deleteEditing()
                }

                Button {
                    id: cancelTextBtn
                    implicitHeight: 34
                    leftPadding: 10
                    rightPadding: 10
                    Material.roundedScale: Math.min(4, theme.radius)
                    text: qsTr("Cancel")
                    contentItem: Text {
                        text: cancelTextBtn.text
                        color: "#d4d4de"
                        font.pixelSize: 12
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        radius: Math.min(4, theme.radius)
                        color: cancelTextBtn.hovered ? "#262632" : "#14141a"
                        border.color: "#30303c"
                        border.width: 1
                    }
                    onClicked: panel.cancelEdit()
                }
            }

            // Quick list of placed text annotations on this page for easy re-editing.
            ColumnLayout {
                visible: backend.textAnnotations.length > 0
                Layout.fillWidth: true
                spacing: 5

                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: "#2a2a32"; Layout.topMargin: 2 }

                Text {
                    text: qsTr("Placed Text")
                    color: "#9a9aa8"
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 5

                    Repeater {
                        model: backend.textAnnotations

                        Rectangle {
                            required property var modelData
                            readonly property bool isEditing: panel.editingIndex === modelData.index
                            implicitWidth: Math.min(panel.width - 36, chipRow.implicitWidth + 14)
                            height: 24
                            radius: Math.min(4, theme.radius)
                            color: isEditing ? theme.accent : (chipMa.containsMouse ? "#262632" : "#15151d")
                            border.color: isEditing ? theme.accent : "#30303c"
                            border.width: 1

                            RowLayout {
                                id: chipRow
                                anchors.centerIn: parent
                                width: parent.width - 10
                                spacing: 5

                                Rectangle {
                                    implicitWidth: 8
                                    implicitHeight: 8
                                    radius: 4
                                    color: modelData.color
                                    border.color: "#55000000"
                                    border.width: 1
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.preview
                                    color: isEditing ? theme.accentForeground : "#e2e2ec"
                                    font.family: modelData.fontFamily
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                            }

                            MouseArea {
                                id: chipMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: panel.loadExisting(modelData.index)
                            }
                        }
                    }
                }
            }
        }
    }
}

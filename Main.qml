import QtQuick
import QtQuick.Window
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import QtMultimedia

Window {
    id: root
    width: 1180
    height: 720
    minimumWidth: 960
    minimumHeight: 600
    visible: true
    title: "Gruppas RP Launcher"
    color: currentThemeBg

    onActiveChanged: {
        if (active && root.backend && root.backend.isLoggedIn) {
            root.backend.refreshAccountSkin();
        }
    }

    Timer {
        id: skinAutoSyncTimer
        interval: 30000
        running: root.backend && root.backend.isLoggedIn
        repeat: true
        onTriggered: {
            if (root.backend && root.backend.isLoggedIn) {
                root.backend.refreshAccountSkin();
            }
        }
    }

    readonly property var backend: (typeof launcherController !== "undefined") ? launcherController : ((typeof launcher !== "undefined") ? launcher : null)

    // Полноэкранный просмотр изображений
    property string previewImageUrl: ""

    // Свойства окна ошибки краша игры
    property bool showCrashModal: false
    property int lastCrashExitCode: 0
    property string lastCrashLogText: ""
    property string lastCrashExplanationText: ""
    property int crashModalTab: 0
    property string crashCopyStatusText: ""
    property bool crashCopyStatusOk: true

    // Звуковые эффекты
    SoundEffect {
        id: sndDelete
        source: Qt.resolvedUrl("deleteinstance.wav")
        volume: 0.8
    }

    SoundEffect {
        id: sndError
        source: Qt.resolvedUrl("error.wav")
        volume: 0.8
    }

    SoundEffect {
        id: sndImport
        source: Qt.resolvedUrl("importmodpack.wav")
        volume: 0.8
    }

    function playDeleteSound() {
        sndDelete.stop();
        sndDelete.play();
    }

    function playErrorSound() {
        sndError.stop();
        sndError.play();
    }

    function playImportSound() {
        sndImport.stop();
        sndImport.play();
    }

    // Авторизация
    function submitLogin() {
        if (loginUserInput.text.trim() === "" || loginPassInput.text.trim() === "") {
            root.playErrorSound();
            root.loginErrorMessage = "Введите игровой ник и пароль!";
            return;
        }
        root.loginErrorMessage = "";
        root.isLoggingIn = true;
        if (root.backend) {
            root.backend.login(loginUserInput.text.trim(), loginPassInput.text.trim());
        }
    }

    property string currentLang: "Русский"
    property int currentTabIndex: 0
    property bool showCreateModal: false
    property bool showSettings: false
    property bool showProfilePopup: false
    property bool isLaunching: false
    property bool isLoggingIn: false
    property string loginErrorMessage: ""
    property string activeTab: "General"
    property bool exportSelectionMode: false
    property var exportSelectedInstance: null

    ListModel {
        id: aiChatModel
        ListElement {
            sender: "assistant"
            message: "Привет! Я встроенный ИИ-помощник Gruppas RP. Могу отвечать на вопросы и управлять лаунчером (менять тему, цвет или выделять память)!"
            hasAction: false
            actionType: ""
            actionParam: ""
            actionDone: true
            actionLabel: ""
        }
    }

    property var selectedInstance: null
    property string instanceSubTab: "Mods" // "Mods", "ResourcePacks", "Modrinth"
    property string modrinthType: "mod"    // "mod" или "resourcepack"
    property var currentContentList: []
    property string filterSearchText: ""

    function reloadContentList() {
        if (!selectedInstance || !root.backend) {
            currentContentList = [];
            return;
        }
        if (instanceSubTab === "Mods") {
            currentContentList = root.backend.getMods(selectedInstance.name);
        } else if (instanceSubTab === "ResourcePacks") {
            currentContentList = root.backend.getResourcePacks(selectedInstance.name);
        } else if (instanceSubTab === "Modrinth") {
            root.backend.searchModrinth(
                root.filterSearchText,
                root.modrinthType,
                selectedInstance.version || "1.21.1",
                selectedInstance.loader || "NeoForge"
            );
        }
    }

    function filteredLocalItems() {
        var q = root.filterSearchText.trim().toLowerCase();
        if (q === "") return root.currentContentList;
        var out = [];
        for (var i = 0; i < root.currentContentList.length; ++i) {
            var item = root.currentContentList[i];
            var fname = (item.fileName || "").toLowerCase();
            var title = (item.title || "").toLowerCase();
            if (fname.indexOf(q) !== -1 || title.indexOf(q) !== -1) {
                out.push(item);
            }
        }
        return out;
    }

    readonly property color accentColor: (root.backend && root.backend.accentColor !== "") ? root.backend.accentColor : "#6827B0"
    property color accentLight: Qt.lighter(accentColor, 1.35)
    readonly property string currentTheme: (root.backend && root.backend.themeMode !== "") ? root.backend.themeMode : "Dark"

    readonly property bool isLightTheme: currentTheme === "Light"

    property color currentThemeBg: currentTheme === "OLED" ? "#000000" : (isLightTheme ? "#F4F6F9" : "#0F1115")
    property color panelBg: currentTheme === "OLED" ? "#08090C" : (isLightTheme ? "#FFFFFF" : "#14171E")
    property color cardBg: currentTheme === "OLED" ? "#101216" : (isLightTheme ? "#EAEFF5" : "#181C24")
    property color innerInputBg: isLightTheme ? "#F8F9FA" : "#212631"
    property color borderColor: isLightTheme ? "#D1D8E0" : "#282D37"

    property color textColor: isLightTheme ? "#1E272E" : "#FFFFFF"
    property color subTextColor: isLightTheme ? "#57606F" : "#747D8C"

    readonly property var translations: {
        "Русский": {
            "welcome": "С возвращением",
            "bannerTitle": "GRUPPAS VISUAL & LAUNCHER",
            "bannerSubtitle": "Все версии Minecraft от 1.12.2 до 26.4, встроенная Java и клиент Gruppas Visual в одном месте",
            "quickPlay": "Быстрый запуск",
            "allocated": "Выделено: ",
            "play": "ИГРАТЬ",
            "instances": "Мои сборки и модпаки",
            "createInstance": "+ Создать сборку",
            "importOgm": "Импорт .OGM",
            "newInstance": "Новая сборка",
            "instanceName": "Название сборки",
            "version": "Версия Minecraft",
            "loader": "Загрузчик модов",
            "create": "Создать",
            "settings": "Настройки",
            "tabGeneral": "Основные",
            "tabAppearance": "Внешний вид",
            "tabJava": "Диспетчер Java",
            "tabAbout": "О лаунчере"
        }
    }

    function tr(key) {
        return (translations[currentLang] && translations[currentLang][key]) ? translations[currentLang][key] : key;
    }

    component NavButton: Rectangle {
        id: btnRoot
        property string iconText: ""
        property int targetIndex: 0
        property bool isActive: root.currentTabIndex === targetIndex
        property bool showBadge: false

        width: 44; height: 44; radius: 10
        color: isActive ? root.accentColor : (mouseNav.containsMouse ? (root.isLightTheme ? "#E4E7EB" : "#252A34") : "transparent")
        Behavior on color { ColorAnimation { duration: 120 } }

        Text {
            anchors.centerIn: parent
            text: btnRoot.iconText
            color: btnRoot.isActive ? "#FFFFFF" : (mouseNav.containsMouse ? root.accentColor : root.subTextColor)
            font.pixelSize: 20
        }

        Rectangle {
            visible: btnRoot.showBadge
            width: 8; height: 8; radius: 4
            color: "#00BCF9"
            anchors.top: parent.top; anchors.topMargin: 6
            anchors.right: parent.right; anchors.rightMargin: 6
        }

        MouseArea {
            id: mouseNav; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
            onClicked: {
                root.showProfilePopup = false;
                root.exportSelectionMode = false;
                root.exportSelectedInstance = null;
                root.currentTabIndex = btnRoot.targetIndex;
            }
        }
    }

    component SkSwitch: Switch {
        id: control
        indicator: Rectangle {
            implicitWidth: 42; implicitHeight: 22; x: control.leftPadding; anchors.verticalCenter: parent.verticalCenter
            radius: 11; color: control.checked ? root.accentColor : (root.isLightTheme ? "#CED6E0" : "#252A34")
            border.color: control.checked ? root.accentLight : root.borderColor; border.width: 1
            Rectangle {
                x: control.checked ? parent.width - width - 2 : 2; anchors.verticalCenter: parent.verticalCenter
                width: 18; height: 18; radius: 9; color: "#FFFFFF"
                Behavior on x { NumberAnimation { duration: 120 } }
            }
        }
    }

    component SettingRow: Item {
        property string title: ""; property string subtitle: ""; property bool isChecked: false
        width: parent.width; height: 48
        Column {
            anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter; spacing: 3
            Text { text: title; color: root.textColor; font.pixelSize: 14 }
            Text { text: subtitle; color: root.subTextColor; font.pixelSize: 11 }
        }
        SkSwitch { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; checked: isChecked }
    }

    component SkinHeadAvatar: Canvas {
        id: headCanvas
        property string skinSource: ""
        property real cornerRadius: 7
        property string loadedUri: ""
        readonly property bool ready: skinSource !== "" && loadedUri === skinSource && headProbe.status === Image.Ready
        antialiasing: false

        onSkinSourceChanged: {
            loadedUri = "";
            if (skinSource !== "") {
                if (isImageLoaded(skinSource)) {
                    loadedUri = skinSource;
                    requestPaint();
                } else {
                    loadImage(skinSource);
                }
            } else {
                requestPaint();
            }
        }
        onImageLoaded: {
            if (skinSource !== "" && isImageLoaded(skinSource)) {
                loadedUri = skinSource;
            }
            requestPaint();
        }
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        Component.onCompleted: {
            if (skinSource !== "") {
                if (isImageLoaded(skinSource)) {
                    loadedUri = skinSource;
                    requestPaint();
                } else {
                    loadImage(skinSource);
                }
            }
        }

        Image {
            id: headProbe
            width: 1; height: 1
            opacity: 0
            cache: false
            source: headCanvas.skinSource
            asynchronous: true
            onStatusChanged: {
                if (status === Image.Ready && headCanvas.skinSource !== "") {
                    if (headCanvas.isImageLoaded(headCanvas.skinSource)) {
                        headCanvas.loadedUri = headCanvas.skinSource;
                    } else {
                        headCanvas.loadImage(headCanvas.skinSource);
                    }
                    headCanvas.requestPaint();
                }
            }
        }

        onPaint: {
            var ctx = getContext("2d");
            var W = width;
            var H = height;
            if (W <= 0 || H <= 0) return;
            ctx.clearRect(0, 0, W, H);
            if (skinSource === "" || !isImageLoaded(skinSource)) return;

            var sw = (headProbe.status === Image.Ready && headProbe.implicitWidth > 0) ? headProbe.implicitWidth : 64;
            var sh = (headProbe.status === Image.Ready && headProbe.implicitHeight > 0) ? headProbe.implicitHeight : 64;
            var sx = sw / 64.0;
            var sy = (sh >= sw) ? (sh / 64.0) : (sh / 32.0);
            var r = Math.min(cornerRadius, W * 0.5, H * 0.5);

            ctx.save();
            ctx.beginPath();
            ctx.moveTo(r, 0);
            ctx.lineTo(W - r, 0);
            ctx.quadraticCurveTo(W, 0, W, r);
            ctx.lineTo(W, H - r);
            ctx.quadraticCurveTo(W, H, W - r, H);
            ctx.lineTo(r, H);
            ctx.quadraticCurveTo(0, H, 0, H - r);
            ctx.lineTo(0, r);
            ctx.quadraticCurveTo(0, 0, r, 0);
            ctx.closePath();
            ctx.clip();

            ctx.imageSmoothingEnabled = false;
            // Лицо (8,8,8,8) + 2й слой шлем/волосы (40,8,8,8)
            ctx.drawImage(skinSource, 8 * sx, 8 * sy, 8 * sx, 8 * sy, 0, 0, W, H);
            ctx.drawImage(skinSource, 40 * sx, 8 * sy, 8 * sx, 8 * sy, 0, 0, W, H);
            ctx.restore();
        }
    }

    Row {
        anchors.fill: parent

        // Боковая панель
        Rectangle {
            width: 68; height: parent.height; color: root.panelBg
            border.color: root.borderColor; border.width: 1

            Column {
                anchors.top: parent.top; anchors.topMargin: 16
                anchors.horizontalCenter: parent.horizontalCenter; spacing: 16

                Rectangle {
                    width: 42; height: 42; radius: 8; color: root.innerInputBg
                    border.color: root.borderColor; border.width: 1

                    SkinHeadAvatar {
                        id: sideHeadAvatar
                        anchors.fill: parent
                        anchors.margins: 1
                        cornerRadius: 7
                        skinSource: (root.backend && root.backend.isLoggedIn) ? root.backend.skinUrl : ""
                        opacity: (root.backend && root.backend.showAvatar && skinSource !== "" && ready) ? 1.0 : 0.0
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: sideHeadAvatar.opacity < 0.5
                        text: (root.backend && root.backend.username && root.backend.username.length > 0) ? root.backend.username[0].toUpperCase() : "?"
                        color: root.textColor; font.bold: true; font.pixelSize: 18
                    }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (root.backend && root.backend.isLoggedIn) {
                                root.showProfilePopup = !root.showProfilePopup;
                                if (root.showProfilePopup) {
                                    root.backend.refreshAccountSkin();
                                }
                            } else {
                                root.loginErrorMessage = "";
                                loginModalDim.visible = true;
                            }
                        }
                    }
                }

                Rectangle { width: 36; height: 1; color: root.borderColor }

                NavButton { iconText: "⊞"; targetIndex: 0 }
                NavButton { iconText: "⌘"; targetIndex: 1 }
                NavButton { iconText: "📰"; targetIndex: 2 }
                NavButton {
                    iconText: "🔄"
                    targetIndex: 3
                    showBadge: !!(root.backend && root.backend.anyUpdateAvailable)
                }
                NavButton { iconText: "🤖"; targetIndex: 4 }
            }

            Rectangle {
                width: 44; height: 44; radius: 10
                color: settingsBtnMouse.containsMouse ? (root.isLightTheme ? "#E4E7EB" : "#252A34") : "transparent"
                anchors.bottom: parent.bottom; anchors.bottomMargin: 20; anchors.horizontalCenter: parent.horizontalCenter

                Text {
                    anchors.centerIn: parent; text: "⚙"
                    color: settingsBtnMouse.containsMouse ? root.accentColor : root.subTextColor; font.pixelSize: 22
                }

                MouseArea {
                    id: settingsBtnMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        root.showProfilePopup = false;
                        root.showSettings = true;
                    }
                }
            }
        }

        StackLayout {
            width: parent.width - 68; height: parent.height
            currentIndex: root.currentTabIndex

            // 0. Главная
            Rectangle {
                color: root.currentThemeBg

                Column {
                    anchors.fill: parent
                    anchors.margins: 36
                    spacing: 22

                    Text {
                        text: root.tr("welcome") + (root.backend && root.backend.username !== "" ? (", " + root.backend.username) : "!")
                        color: root.textColor; font.pixelSize: 28; font.bold: true
                    }

                    // Главный hero-баннер
                    Rectangle {
                        width: parent.width; height: 204; radius: 16
                        color: root.cardBg
                        border.color: root.borderColor
                        border.width: 1
                        clip: true

                        Rectangle {
                            anchors.fill: parent
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0.0; color: Qt.rgba(root.accentColor.r, root.accentColor.g, root.accentColor.b, 0.36) }
                                GradientStop { position: 0.55; color: Qt.rgba(root.accentColor.r, root.accentColor.g, root.accentColor.b, 0.10) }
                                GradientStop { position: 1.0; color: "transparent" }
                            }
                        }

                        // Декоративное свечение справа
                        Rectangle {
                            width: 260; height: 260; radius: 130
                            anchors.right: parent.right; anchors.rightMargin: -50
                            anchors.verticalCenter: parent.verticalCenter
                            color: Qt.rgba(root.accentLight.r, root.accentLight.g, root.accentLight.b, 0.10)
                        }

                        // Левая акцентная полоса
                        Rectangle {
                            width: 4; height: 152; radius: 2
                            anchors.left: parent.left; anchors.leftMargin: 20
                            anchors.verticalCenter: parent.verticalCenter
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: root.accentLight }
                                GradientStop { position: 1.0; color: root.accentColor }
                            }
                        }

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 40
                            anchors.rightMargin: 32
                            anchors.topMargin: 24
                            anchors.bottomMargin: 24
                            spacing: 12

                            RowLayout {
                                spacing: 8
                                Rectangle {
                                    width: verBadgeTxt.implicitWidth + 20; height: 26; radius: 13
                                    color: root.accentColor
                                    Text {
                                        id: verBadgeTxt
                                        anchors.centerIn: parent
                                        text: "LAUNCHER v" + ((root.backend && root.backend.appVersion) ? root.backend.appVersion : "1.3.0")
                                        color: "#FFFFFF"; font.pixelSize: 11; font.bold: true
                                    }
                                }
                                Rectangle {
                                    width: gcBadgeRow.implicitWidth + 20; height: 26; radius: 13
                                    color: root.panelBg
                                    border.color: root.borderColor; border.width: 1
                                    Row {
                                        id: gcBadgeRow
                                        anchors.centerIn: parent; spacing: 6
                                        Rectangle {
                                            width: 7; height: 7; radius: 4; anchors.verticalCenter: parent.verticalCenter
                                            color: (root.backend && root.backend.gruppasManifestLoaded) ? "#2ED573" : "#FFA502"
                                        }
                                        Text {
                                            text: "Gruppas Visual • 1.12.2 – 1.21.4"
                                            color: root.textColor; font.pixelSize: 11
                                        }
                                    }
                                }
                                Rectangle {
                                    width: javaBadgeTxt.implicitWidth + 20; height: 26; radius: 13
                                    color: root.panelBg
                                    border.color: root.borderColor; border.width: 1
                                    Text {
                                        id: javaBadgeTxt
                                        anchors.centerIn: parent
                                        text: "Авто-Java 8–25 • MC 1.12.2 – 26.4"
                                        color: root.subTextColor; font.pixelSize: 11
                                    }
                                }
                            }

                            Text {
                                text: root.tr("bannerTitle")
                                color: root.textColor
                                font.pixelSize: 26; font.bold: true; font.letterSpacing: 1.5
                            }

                            Text {
                                Layout.fillWidth: true
                                text: "Максимальный FPS и оптимизация с Gruppas Visual: кастомный интерфейс, скины и все версии Minecraft от 1.12.2 до 26.4"
                                color: root.isLightTheme ? "#2F3542" : "#DCDDE1"
                                font.pixelSize: 14
                                wrapMode: Text.WordWrap
                            }

                            Item { Layout.fillHeight: true }

                            Row {
                                spacing: 10
                                Rectangle {
                                    width: 152; height: 34; radius: 8
                                    color: heroCreateMouse.containsMouse ? Qt.lighter(root.accentColor, 1.15) : root.accentColor
                                    Text { anchors.centerIn: parent; text: "+ Создать сборку"; color: "#FFFFFF"; font.pixelSize: 12; font.bold: true }
                                    MouseArea {
                                        id: heroCreateMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            root.currentTabIndex = 1;
                                            root.showCreateModal = true;
                                        }
                                    }
                                }
                                Rectangle {
                                    width: 136; height: 34; radius: 8
                                    color: heroImportMouse.containsMouse ? root.innerInputBg : root.panelBg
                                    border.color: root.borderColor; border.width: 1
                                    Text { anchors.centerIn: parent; text: "📦  Импорт .OGM"; color: root.textColor; font.pixelSize: 12; font.bold: true }
                                    MouseArea {
                                        id: heroImportMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            root.currentTabIndex = 1;
                                            ogmFileDialog.open();
                                        }
                                    }
                                }
                                Rectangle {
                                    width: 116; height: 34; radius: 8
                                    color: heroNewsMouse.containsMouse ? root.innerInputBg : root.panelBg
                                    border.color: root.borderColor; border.width: 1
                                    Text { anchors.centerIn: parent; text: "📰  Новости"; color: root.textColor; font.pixelSize: 12; font.bold: true }
                                    MouseArea {
                                        id: heroNewsMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                        onClicked: root.currentTabIndex = 2
                                    }
                                }
                            }
                        }
                    }

                    // Быстрый запуск с выбором сборки
                    Row {
                        id: quickPlayRow
                        spacing: 24; width: parent.width
                        readonly property var instList: (root.backend && root.backend.instancesList) ? root.backend.instancesList : []
                        readonly property int safeIdx: (homeQuickCombo.currentIndex >= 0 && homeQuickCombo.currentIndex < instList.length) ? homeQuickCombo.currentIndex : (instList.length > 0 ? 0 : -1)
                        readonly property var activeInst: (safeIdx >= 0 && safeIdx < instList.length) ? instList[safeIdx] : null
                        readonly property bool isSelectedDownloading: activeInst && root.backend && root.backend.isImporting && root.backend.downloadingInstanceName === activeInst.name

                        ComboBox {
                            id: homeQuickCombo
                            width: 390; height: 86
                            model: quickPlayRow.instList
                            textRole: "name"
                            enabled: quickPlayRow.instList.length > 0

                            onModelChanged: {
                                if (currentIndex < 0 && quickPlayRow.instList.length > 0) currentIndex = 0;
                                else if (currentIndex >= quickPlayRow.instList.length) currentIndex = Math.max(0, quickPlayRow.instList.length - 1);
                            }

                            background: Rectangle {
                                radius: 14
                                color: root.cardBg
                                border.color: (homeQuickCombo.pressed || homeQuickCombo.popup.visible || homeQuickCombo.hovered) ? root.accentColor : root.borderColor
                                border.width: 1
                            }

                            indicator: Text {
                                anchors.right: parent.right
                                anchors.rightMargin: 18
                                anchors.verticalCenter: parent.verticalCenter
                                text: "▾"
                                color: homeQuickCombo.hovered ? root.accentLight : root.subTextColor
                                font.pixelSize: 16
                            }

                            contentItem: Column {
                                leftPadding: 20
                                rightPadding: 38
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 5

                                Text {
                                    width: homeQuickCombo.width - 58
                                    text: quickPlayRow.activeInst ? (quickPlayRow.activeInst.name || "Сборка") : "У вас ещё нет сборок"
                                    color: root.textColor
                                    font.bold: true
                                    font.pixelSize: 16
                                    elide: Text.ElideRight
                                }
                                Text {
                                    width: homeQuickCombo.width - 58
                                    text: quickPlayRow.activeInst
                                          ? ((quickPlayRow.activeInst.loader || "Vanilla") + " " + (quickPlayRow.activeInst.version || "") + " • " + (quickPlayRow.activeInst.clientType || "Minecraft") + " • " + (root.backend ? root.backend.ramMb : 4096) + " MB")
                                          : "Чтобы начать играть, пожалуйста, создайте сборку"
                                    color: root.subTextColor
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }
                            }

                            popup: Popup {
                                y: homeQuickCombo.height + 4
                                width: homeQuickCombo.width
                                height: Math.min(260, contentItem.contentHeight + 10)
                                padding: 5
                                clip: true

                                background: Rectangle {
                                    color: root.panelBg
                                    border.color: root.borderColor
                                    border.width: 1
                                    radius: 10
                                }

                                contentItem: ListView {
                                    clip: true
                                    implicitHeight: contentHeight
                                    model: homeQuickCombo.popup.visible ? homeQuickCombo.delegateModel : null
                                    currentIndex: homeQuickCombo.highlightedIndex
                                    boundsBehavior: Flickable.StopAtBounds
                                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                                }
                            }

                            delegate: ItemDelegate {
                                width: homeQuickCombo.width - 10
                                height: 46
                                highlighted: homeQuickCombo.highlightedIndex === index || homeQuickCombo.currentIndex === index

                                background: Rectangle {
                                    color: highlighted ? (root.isLightTheme ? "#EAEFF5" : "#232732") : "transparent"
                                    radius: 6
                                }

                                contentItem: RowLayout {
                                    spacing: 8
                                    Column {
                                        Layout.fillWidth: true
                                        Layout.leftMargin: 10
                                        spacing: 2
                                        Text {
                                            text: modelData.name || "Сборка"
                                            color: root.textColor
                                            font.pixelSize: 13
                                            font.bold: homeQuickCombo.currentIndex === index
                                            elide: Text.ElideRight
                                        }
                                        Text {
                                            text: (modelData.loader || "Vanilla") + " " + (modelData.version || "") + " • " + (modelData.clientType || "Minecraft")
                                            color: root.subTextColor
                                            font.pixelSize: 11
                                            elide: Text.ElideRight
                                        }
                                    }
                                    Text {
                                        visible: (modelData.clientType || "") === "Gruppas Client"
                                        text: "✨ Gruppas"
                                        color: root.isLightTheme ? root.accentColor : root.accentLight
                                        font.pixelSize: 11
                                        font.bold: true
                                        Layout.rightMargin: 10
                                    }
                                }
                            }
                        }

                        Rectangle {
                            property bool isGameBusy: (root.backend && root.backend.isGameRunning) || root.isLaunching
                            property bool btnDisabled: quickPlayRow.isSelectedDownloading || (quickPlayRow.activeInst && isGameBusy)
                            width: 260; height: 86; radius: 14
                            color: btnDisabled
                                   ? root.panelBg
                                   : (playMouse.pressed ? Qt.darker(root.accentColor, 1.2) : (playMouse.containsMouse ? Qt.lighter(root.accentColor, 1.15) : root.accentColor))
                            border.color: btnDisabled ? root.borderColor : "transparent"
                            border.width: btnDisabled ? 1 : 0
                            opacity: btnDisabled ? 0.65 : 1.0

                            Text {
                                anchors.centerIn: parent
                                text: quickPlayRow.isSelectedDownloading
                                      ? ("Загрузка... " + Math.round(root.backend ? root.backend.importProgress : 0) + "%")
                                      : (!quickPlayRow.activeInst ? "+ Создать сборку" : (parent.isGameBusy ? "Игра уже запущена" : ("▶  " + root.tr("play"))))
                                color: parent.btnDisabled ? root.subTextColor : "#FFFFFF"
                                font.pixelSize: (!quickPlayRow.activeInst || parent.isGameBusy) ? 15 : 19
                                font.bold: true
                                font.letterSpacing: (!quickPlayRow.activeInst || parent.isGameBusy) ? 0.4 : 2
                            }

                            MouseArea {
                                id: playMouse; anchors.fill: parent; hoverEnabled: true
                                enabled: !parent.btnDisabled
                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ForbiddenCursor
                                onClicked: {
                                    if (parent.btnDisabled) return;
                                    if (root.backend && !root.backend.isLoggedIn) {
                                        root.playErrorSound();
                                        root.loginErrorMessage = "Сначала авторизуйтесь в аккаунте!";
                                        loginModalDim.visible = true;
                                        return;
                                    }
                                    if (!quickPlayRow.activeInst) {
                                        root.currentTabIndex = 1;
                                        root.showCreateModal = true;
                                        return;
                                    }
                                    root.isLaunching = true;
                                    if (root.backend) root.backend.launchGame(quickPlayRow.activeInst.name);
                                }
                            }
                        }
                    }

                    // Витрина возможностей Gruppas Visual (оптимизация + визуалы + друзья)
                    RowLayout {
                        width: parent.width
                        spacing: 16

                        // Карточка 1: Оптимизация и FPS
                        Rectangle {
                            Layout.fillWidth: true
                            height: 152; radius: 14
                            color: root.cardBg
                            border.color: promo1Mouse.containsMouse ? root.accentColor : root.borderColor
                            border.width: 1

                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 18; spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "⚡  Максимум FPS"; color: root.textColor; font.pixelSize: 15; font.bold: true; Layout.fillWidth: true }
                                    Rectangle {
                                        height: 22; radius: 6; width: p1Badge.implicitWidth + 14
                                        color: Qt.rgba(0.18, 0.83, 0.45, 0.16); border.color: "#2ED573"; border.width: 1
                                        Text { id: p1Badge; anchors.centerIn: parent; text: "Оптимизация"; color: "#2ED573"; font.pixelSize: 11; font.bold: true }
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true; Layout.fillHeight: true
                                    text: "Встроенная оптимизация рендера, плавный FPS без микрофризов и высокая производительность даже на слабых ПК."
                                    color: root.subTextColor; font.pixelSize: 12; wrapMode: Text.WordWrap
                                }
                                Text {
                                    text: "Выбрать Gruppas Client →"
                                    color: root.accentLight; font.pixelSize: 12; font.bold: true
                                }
                            }
                            MouseArea {
                                id: promo1Mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: { root.currentTabIndex = 1; root.showCreateModal = true; }
                            }
                        }

                        // Карточка 2: Крутые визуалы и HUD
                        Rectangle {
                            Layout.fillWidth: true
                            height: 152; radius: 14
                            color: root.cardBg
                            border.color: promo2Mouse.containsMouse ? root.accentColor : root.borderColor
                            border.width: 1

                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 18; spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "✨  Gruppas Visual"; color: root.textColor; font.pixelSize: 15; font.bold: true; Layout.fillWidth: true }
                                    Rectangle {
                                        height: 22; radius: 6; width: p2Badge.implicitWidth + 14
                                        color: Qt.rgba(root.accentColor.r, root.accentColor.g, root.accentColor.b, 0.22); border.color: root.accentLight; border.width: 1
                                        Text { id: p2Badge; anchors.centerIn: parent; text: "Fabric 1.21.4"; color: root.accentLight; font.pixelSize: 11; font.bold: true }
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true; Layout.fillHeight: true
                                    text: "Кастомный HUD, атмосферное небо, плавный зум, Better Near и стильное меню по Right Shift — красиво и без потери FPS."
                                    color: root.subTextColor; font.pixelSize: 12; wrapMode: Text.WordWrap
                                }
                                Text {
                                    text: "Создать сборку с визуалами →"
                                    color: root.accentLight; font.pixelSize: 12; font.bold: true
                                }
                            }
                            MouseArea {
                                id: promo2Mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: { root.currentTabIndex = 1; root.showCreateModal = true; }
                            }
                        }

                        // Карточка 3: Друзья, чат и скины
                        Rectangle {
                            Layout.fillWidth: true
                            height: 152; radius: 14
                            color: root.cardBg
                            border.color: promo3Mouse.containsMouse ? root.accentColor : root.borderColor
                            border.width: 1

                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 18; spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "🌐  Скины и Друзья"; color: root.textColor; font.pixelSize: 15; font.bold: true; Layout.fillWidth: true }
                                    Rectangle {
                                        height: 22; radius: 6; width: p3Badge.implicitWidth + 14
                                        color: Qt.rgba(0.22, 0.74, 0.97, 0.16); border.color: "#38BDF8"; border.width: 1
                                        Text { id: p3Badge; anchors.centerIn: parent; text: "Без Radmin"; color: "#38BDF8"; font.pixelSize: 11; font.bold: true }
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true; Layout.fillHeight: true
                                    text: "Свои скины и плащи в игре, чат с друзьями и вход в локальный мир друга прямо из визуалов. Всё под рукой."
                                    color: root.subTextColor; font.pixelSize: 12; wrapMode: Text.WordWrap
                                }
                                Text {
                                    text: "Настроить профиль →"
                                    color: root.accentLight; font.pixelSize: 12; font.bold: true
                                }
                            }
                            MouseArea {
                                id: promo3Mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (root.backend && root.backend.isLoggedIn) {
                                        root.showProfilePopup = true;
                                        root.backend.refreshAccountSkin();
                                    } else {
                                        loginModalDim.visible = true;
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // 1. Сборки
            Rectangle {
                color: root.currentThemeBg

                FileDialog {
                    id: ogmFileDialog
                    title: "Выберите модпак Gruppas RP (.ogm)"
                    nameFilters: ["Модпаки Gruppas (*.ogm *.zip)", "Все файлы (*.*)"]
                    onAccepted: {
                        if (root.backend) {
                            var rawPath = String(selectedFile);
                            var localPath = decodeURIComponent(rawPath.replace(/^file:\/{3}/i, ""));
                            if (localPath !== "") {
                                root.backend.importOgmModpack(localPath);
                            }
                        }
                    }
                }

                Column {
                    anchors.fill: parent; anchors.margins: 36; spacing: 24

                    RowLayout {
                        width: parent.width
                        spacing: 10
                        Text {
                            text: root.exportSelectionMode ? "Выбор сборки для экспорта .OGM" : root.tr("instances")
                            color: root.textColor; font.pixelSize: 24; font.bold: true; Layout.alignment: Qt.AlignVCenter
                        }
                        Item { Layout.fillWidth: true }

                        Rectangle {
                            visible: !root.exportSelectionMode
                            width: 150; height: 40; radius: 8
                            color: topExportMouse.containsMouse ? root.innerInputBg : root.panelBg
                            border.color: root.borderColor; border.width: 1
                            opacity: (root.backend && root.backend.instancesList.length > 0) ? 1.0 : 0.55
                            Text { anchors.centerIn: parent; text: "📤  Экспорт .OGM"; color: root.textColor; font.bold: true; font.pixelSize: 13 }
                            MouseArea {
                                id: topExportMouse; anchors.fill: parent; hoverEnabled: true
                                enabled: !!(root.backend && root.backend.instancesList.length > 0)
                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ForbiddenCursor
                                onClicked: {
                                    if (!root.backend || root.backend.instancesList.length === 0) return;
                                    root.exportSelectedInstance = null;
                                    root.exportSelectionMode = true;
                                }
                            }
                        }

                        Rectangle {
                            visible: root.exportSelectionMode
                            width: 120; height: 40; radius: 8
                            color: expCancelMouse.containsMouse ? root.innerInputBg : root.panelBg
                            border.color: root.borderColor; border.width: 1
                            Text { anchors.centerIn: parent; text: "Отмена"; color: root.textColor; font.bold: true; font.pixelSize: 13 }
                            MouseArea {
                                id: expCancelMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    root.exportSelectionMode = false;
                                    root.exportSelectedInstance = null;
                                }
                            }
                        }

                        Rectangle {
                            visible: root.exportSelectionMode
                            width: 196; height: 40; radius: 8
                            color: expConfirmMouse.containsMouse ? Qt.lighter(root.accentColor, 1.12) : root.accentColor
                            opacity: root.exportSelectedInstance ? 1.0 : 0.45
                            Text { anchors.centerIn: parent; text: "✓  Подтвердить выбор"; color: "#FFFFFF"; font.bold: true; font.pixelSize: 13 }
                            MouseArea {
                                id: expConfirmMouse; anchors.fill: parent; hoverEnabled: true
                                enabled: !!root.exportSelectedInstance
                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ForbiddenCursor
                                onClicked: {
                                    if (!root.exportSelectedInstance) return;
                                    root.selectedInstance = root.exportSelectedInstance;
                                    exportOgmDialog.open();
                                }
                            }
                        }

                        Rectangle {
                            visible: !root.exportSelectionMode
                            width: 150; height: 40; radius: 8
                            color: topImportMouse.containsMouse ? root.innerInputBg : root.panelBg
                            border.color: root.borderColor; border.width: 1
                            Text { anchors.centerIn: parent; text: "📦  " + root.tr("importOgm"); color: root.textColor; font.bold: true; font.pixelSize: 13 }
                            MouseArea { id: topImportMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: ogmFileDialog.open() }
                        }

                        Rectangle {
                            visible: !root.exportSelectionMode
                            width: 170; height: 40; radius: 8
                            color: topCreateMouse.containsMouse ? Qt.lighter(root.accentColor, 1.12) : root.accentColor
                            Text { anchors.centerIn: parent; text: root.tr("createInstance"); color: "#FFFFFF"; font.bold: true; font.pixelSize: 13 }
                            MouseArea {
                                id: topCreateMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: root.showCreateModal = true
                            }
                        }
                    }

                    Rectangle {
                        visible: root.exportSelectionMode
                        width: parent.width; height: 42; radius: 10
                        color: Qt.rgba(root.accentColor.r, root.accentColor.g, root.accentColor.b, 0.14)
                        border.color: root.accentColor; border.width: 1
                        RowLayout {
                            anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16; spacing: 10
                            Text { text: "📤"; font.pixelSize: 15 }
                            Text {
                                Layout.fillWidth: true
                                text: root.exportSelectedInstance
                                      ? ("Выбрана сборка: «" + root.exportSelectedInstance.name + "» — нажмите «Подтвердить выбор», чтобы сохранить .OGM")
                                      : "Нажмите на карточку нужной сборки, чтобы поставить галочку для экспорта в .OGM"
                                color: root.textColor; font.pixelSize: 13; elide: Text.ElideRight
                            }
                        }
                    }

                    RowLayout {
                        width: parent.width
                        visible: root.backend && root.backend.importStatusText !== "" && !(root.backend.isImporting && root.backend.downloadingInstanceName !== "")
                        spacing: 12

                        Text {
                            text: root.backend ? root.backend.importStatusText : ""
                            color: root.textColor
                            font.pixelSize: 13
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }

                        ProgressBar {
                            visible: root.backend && root.backend.isImporting
                            value: root.backend ? root.backend.importProgress / 100 : 0
                            Layout.preferredWidth: 180
                        }
                    }

                    Item {
                        width: parent.width; height: parent.height - 90

                        Rectangle {
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 40, 520)
                            height: 220
                            radius: 16
                            color: root.cardBg
                            border.color: root.borderColor
                            border.width: 1
                            visible: (root.backend ? root.backend.instancesList.length : 0) === 0

                            Column {
                                anchors.centerIn: parent
                                width: parent.width - 48
                                spacing: 14

                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: "📦"
                                    font.pixelSize: 34
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: "У вас ещё нет сборок"
                                    color: root.textColor
                                    font.pixelSize: 20
                                    font.bold: true
                                }
                                Text {
                                    width: parent.width
                                    horizontalAlignment: Text.AlignHCenter
                                    wrapMode: Text.WordWrap
                                    text: "Чтобы начать играть, пожалуйста, создайте сборку"
                                    color: root.subTextColor
                                    font.pixelSize: 14
                                }
                                Row {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    spacing: 12
                                    Rectangle {
                                        width: 170; height: 38; radius: 8
                                        color: emptyCreateMouse.containsMouse ? Qt.lighter(root.accentColor, 1.15) : root.accentColor
                                        Text { anchors.centerIn: parent; text: "+ Создать сборку"; color: "#FFFFFF"; font.bold: true; font.pixelSize: 13 }
                                        MouseArea {
                                            id: emptyCreateMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: root.showCreateModal = true
                                        }
                                    }
                                    Rectangle {
                                        width: 150; height: 38; radius: 8
                                        color: emptyImportMouse.containsMouse ? root.innerInputBg : root.panelBg
                                        border.color: root.borderColor; border.width: 1
                                        Text { anchors.centerIn: parent; text: "📦  Импорт .OGM"; color: root.textColor; font.bold: true; font.pixelSize: 13 }
                                        MouseArea {
                                            id: emptyImportMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: ogmFileDialog.open()
                                        }
                                    }
                                }
                            }
                        }

                        GridView {
                            id: instancesGrid
                            anchors.fill: parent
                            clip: true; cellWidth: 265; cellHeight: 200
                            visible: (root.backend ? root.backend.instancesList.length : 0) > 0
                            model: root.backend ? root.backend.instancesList : []
                            delegate: Item {
                                id: cardDelegate
                                width: 250; height: 186
                                property bool isCardDownloading: !!(root.backend && root.backend.isImporting && root.backend.downloadingInstanceName === modelData.name)
                                property bool isClientOutdated: !!(root.backend && root.backend.hasClientUpdate && root.backend.clientUpdateInfo.length > 0 && root.backend.isInstanceClientUpdateAvailable(modelData.name))
                                property bool isExportChecked: !!(root.exportSelectionMode && root.exportSelectedInstance && root.exportSelectedInstance.name === modelData.name)

                                Rectangle {
                                    anchors.fill: parent; radius: 14; color: root.cardBg
                                    border.color: (cardDelegate.isExportChecked || cardDelegate.isCardDownloading) ? root.accentColor : root.borderColor
                                    border.width: cardDelegate.isExportChecked ? 2 : 1

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (root.exportSelectionMode) {
                                            root.exportSelectedInstance = cardDelegate.isExportChecked ? null : modelData;
                                            return;
                                        }
                                        root.selectedInstance = modelData;
                                        root.instanceSubTab = "Mods";
                                        root.filterSearchText = "";
                                        root.reloadContentList();
                                        instanceViewDim.visible = true;
                                    }
                                }

                                Column {
                                    anchors.fill: parent; anchors.margins: 16; spacing: 7

                                    RowLayout {
                                        width: 218
                                        spacing: 6

                                        Rectangle {
                                            visible: root.exportSelectionMode
                                            implicitWidth: 22; implicitHeight: 22; radius: 6
                                            color: cardDelegate.isExportChecked ? root.accentColor : root.innerInputBg
                                            border.color: cardDelegate.isExportChecked ? root.accentLight : root.borderColor
                                            border.width: 1
                                            Text {
                                                anchors.centerIn: parent
                                                visible: cardDelegate.isExportChecked
                                                text: "✓"
                                                color: "#FFFFFF"; font.pixelSize: 13; font.bold: true
                                            }
                                        }

                                        Text { text: modelData.name; color: root.textColor; font.pixelSize: 15; font.bold: true; elide: Text.ElideRight; Layout.fillWidth: true }

                                        Rectangle {
                                            visible: !root.exportSelectionMode
                                            implicitWidth: 26; implicitHeight: 22; radius: 4
                                            color: delMouse.containsMouse ? "#FF4757" : (root.isLightTheme ? "#DCDDE1" : "#282D37")
                                            Text { anchors.centerIn: parent; text: "🗑"; font.pixelSize: 11; color: root.isLightTheme ? "#2F3542" : "#FFFFFF" }
                                            MouseArea {
                                                id: delMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    root.playDeleteSound();
                                                    if (root.backend) root.backend.deleteInstance(modelData.name);
                                                }
                                            }
                                        }

                                        Rectangle {
                                            implicitWidth: 70; implicitHeight: 22; radius: 6
                                            color: Qt.rgba(root.accentColor.r, root.accentColor.g, root.accentColor.b, 0.2)
                                            Text { anchors.centerIn: parent; text: modelData.loader; color: root.accentColor; font.pixelSize: 11; font.bold: true }
                                        }
                                    }

                                    RowLayout {
                                        width: 218
                                        spacing: 6
                                        Text { text: "Версия: " + modelData.version; color: root.subTextColor; font.pixelSize: 13 }
                                        Item { Layout.fillWidth: true }
                                        Text {
                                            visible: cardDelegate.isCardDownloading
                                            text: Math.round(root.backend ? root.backend.importProgress : 0) + "%"
                                            color: root.accentColor
                                            font.pixelSize: 12
                                            font.bold: true
                                        }
                                    }

                                    // Компактный прогресс-бар прямо в карточке сборки, пока идёт загрузка
                                    Item {
                                        width: 218
                                        height: cardDelegate.isCardDownloading ? 22 : 16

                                        Column {
                                            visible: cardDelegate.isCardDownloading
                                            anchors.fill: parent
                                            spacing: 3

                                            Rectangle {
                                                width: 218; height: 6; radius: 3
                                                color: root.innerInputBg
                                                clip: true
                                                Rectangle {
                                                    width: Math.max(8, 218 * Math.min(1, Math.max(0, (root.backend ? root.backend.importProgress : 0) / 100.0)))
                                                    height: parent.height
                                                    radius: 3
                                                    color: root.accentColor
                                                    Behavior on width { NumberAnimation { duration: 150 } }
                                                }
                                            }

                                            Text {
                                                width: 218
                                                text: root.backend ? root.backend.importStatusText : ""
                                                color: root.subTextColor
                                                font.pixelSize: 10
                                                elide: Text.ElideRight
                                            }
                                        }

                                        Text {
                                            visible: !cardDelegate.isCardDownloading
                                            text: "Сыграно: " + (modelData.playTime || "0m")
                                            color: root.subTextColor
                                            font.pixelSize: 12
                                        }
                                    }

                                    Item { width: 1; height: 6 }

                                    RowLayout {
                                        width: 218
                                        spacing: 8

                                        Rectangle {
                                            property bool isGameBusy: (root.backend && root.backend.isGameRunning) || root.isLaunching
                                            property bool cardBtnDisabled: cardDelegate.isCardDownloading || isGameBusy
                                            Layout.fillWidth: true
                                            height: 36; radius: 6
                                            color: cardBtnDisabled
                                                   ? root.panelBg
                                                   : (instPlayMouse.pressed ? Qt.darker(root.accentColor, 1.2) : root.accentColor)
                                            border.color: cardBtnDisabled ? root.borderColor : "transparent"
                                            border.width: cardBtnDisabled ? 1 : 0
                                            opacity: cardBtnDisabled ? 0.65 : 1.0

                                            Text {
                                                anchors.centerIn: parent
                                                text: cardDelegate.isCardDownloading
                                                      ? ("Загрузка... " + Math.round(root.backend ? root.backend.importProgress : 0) + "%")
                                                      : (parent.isGameBusy ? "Игра уже запущена" : "▶  Запуск")
                                                color: parent.cardBtnDisabled ? root.subTextColor : "#FFFFFF"
                                                font.bold: true
                                                font.pixelSize: parent.isGameBusy ? 12 : 13
                                            }
                                            MouseArea {
                                                id: instPlayMouse
                                                anchors.fill: parent
                                                enabled: !parent.cardBtnDisabled
                                                cursorShape: parent.cardBtnDisabled ? Qt.ForbiddenCursor : Qt.PointingHandCursor
                                                onClicked: {
                                                    if (parent.cardBtnDisabled) return;
                                                    if (root.backend && !root.backend.isLoggedIn) {
                                                        root.playErrorSound();
                                                        root.loginErrorMessage = "Сначала авторизуйтесь в аккаунте!";
                                                        loginModalDim.visible = true;
                                                        return;
                                                    }
                                                    root.isLaunching = true;
                                                    if (root.backend) root.backend.launchGame(modelData.name);
                                                }
                                            }
                                        }

                                        Rectangle {
                                            visible: cardDelegate.isClientOutdated && !cardDelegate.isCardDownloading
                                            width: 112; height: 36; radius: 6
                                            color: cardUpdMouse.containsMouse ? "#F39C12" : "#E67E22"

                                            Text {
                                                anchors.centerIn: parent
                                                text: "🔄 Обновить"
                                                color: "#FFFFFF"
                                                font.bold: true
                                                font.pixelSize: 12
                                            }
                                            MouseArea {
                                                id: cardUpdMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                enabled: !(root.backend && (root.backend.isUpdatingClient || root.backend.isImporting))
                                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ForbiddenCursor
                                                onClicked: {
                                                    if (root.backend) root.backend.updateGruppasClient(modelData.name);
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        }
                    }
                }
            }

            // 2. Новости и медиа
            Rectangle {
                color: root.currentThemeBg

                Flickable {
                    id: newsFlick
                    anchors.fill: parent
                    contentWidth: width
                    contentHeight: newsMainCol.implicitHeight + 80
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true

                    ScrollBar.vertical: ScrollBar {
                        policy: ScrollBar.AsNeeded
                        anchors.right: parent.right
                        anchors.rightMargin: 4
                    }

                    Column {
                        id: newsMainCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.margins: 36
                        spacing: 24

                        RowLayout {
                            width: parent.width
                            ColumnLayout {
                                spacing: 4
                                Text { text: "Новости и медиа Gruppas RP"; color: root.textColor; font.pixelSize: 26; font.bold: true }
                                Text { text: "Публикации и важные рекомендации из официального канала"; color: root.subTextColor; font.pixelSize: 13 }
                            }
                            Item { Layout.fillWidth: true }

                            Rectangle {
                                width: 170; height: 38; radius: 8
                                color: root.panelBg; border.color: root.borderColor; border.width: 1
                                Text { anchors.centerIn: parent; text: "t.me/gruppasnews ↗"; color: root.accentColor; font.bold: true; font.pixelSize: 13 }
                                MouseArea {
                                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                    onClicked: Qt.openUrlExternally("https://t.me/gruppasnews")
                                }
                            }
                        }

                        Repeater {
                            model: (root.backend && root.backend.newsList) ? root.backend.newsList : []
                            delegate: Rectangle {
                                width: newsMainCol.width
                                height: cardBoxCol.implicitHeight + 28
                                radius: 14
                                color: root.cardBg
                                border.color: root.borderColor
                                border.width: 1

                                Column {
                                    id: cardBoxCol
                                    anchors.fill: parent
                                    anchors.margins: 16
                                    spacing: 14

                                    Rectangle {
                                        visible: (modelData.imageUrl || "") !== ""
                                        width: parent.width
                                        height: 260
                                        radius: 10
                                        clip: true
                                        color: root.innerInputBg

                                        Image {
                                            anchors.fill: parent
                                            source: modelData.imageUrl || ""
                                            fillMode: Image.PreserveAspectCrop
                                            asynchronous: true
                                        }

                                        Rectangle {
                                            width: 34; height: 34; radius: 6
                                            color: "#A6000000"
                                            anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 10
                                            Text { anchors.centerIn: parent; text: "🔍"; font.pixelSize: 15 }
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: root.previewImageUrl = modelData.imageUrl
                                        }
                                    }

                                    RowLayout {
                                        width: parent.width

                                        Rectangle {
                                            implicitWidth: tagLblTxt.implicitWidth + 14
                                            implicitHeight: 24
                                            radius: 6
                                            color: Qt.rgba(
                                                modelData.tagColor === "#E67E22" ? 0.9 : root.accentColor.r,
                                                modelData.tagColor === "#E67E22" ? 0.49 : root.accentColor.g,
                                                modelData.tagColor === "#E67E22" ? 0.13 : root.accentColor.b,
                                                0.2
                                            )

                                            Text {
                                                id: tagLblTxt
                                                anchors.centerIn: parent
                                                text: modelData.tag || "НОВОСТЬ"
                                                color: modelData.tagColor || root.accentColor
                                                font.pixelSize: 11
                                                font.bold: true
                                            }
                                        }

                                        Text {
                                            text: modelData.title || ""
                                            color: root.textColor
                                            font.pixelSize: 16
                                            font.bold: true
                                            Layout.fillWidth: true
                                            elide: Text.ElideRight
                                        }

                                        Text {
                                            text: modelData.date || ""
                                            color: root.subTextColor
                                            font.pixelSize: 12
                                        }
                                    }

                                    Text {
                                        text: modelData.desc || ""
                                        color: root.subTextColor
                                        font.pixelSize: 14
                                        wrapMode: Text.Wrap
                                        width: parent.width
                                        lineHeight: 1.4
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // 3. Единый Центр обновлений (в стиле Windows Update + Gruppas RP)
            Rectangle {
                id: updatesPageRoot
                color: root.currentThemeBg
                property bool showAvailableSection: true
                property bool showHistorySection: false

                ScrollView {
                    anchors.fill: parent
                    anchors.margins: 32
                    clip: true
                    contentWidth: availableWidth

                    Column {
                        width: parent.width
                        spacing: 18

                        Text {
                            text: "Центр обновления Gruppas"
                            color: root.textColor
                            font.pixelSize: 26
                            font.bold: true
                        }

                        // Верхняя строка статуса + 1 главная кнопка (как в Центре обновления Windows)
                        RowLayout {
                            width: parent.width
                            spacing: 18

                            Rectangle {
                                width: 58; height: 58; radius: 29
                                color: (root.backend && root.backend.isCheckingUpdate)
                                       ? root.innerInputBg
                                       : ((root.backend && root.backend.anyUpdateAvailable)
                                          ? Qt.rgba(root.accentColor.r, root.accentColor.g, root.accentColor.b, 0.22)
                                          : Qt.rgba(0.18, 0.83, 0.45, 0.16))
                                border.color: (root.backend && root.backend.isCheckingUpdate)
                                              ? root.accentLight
                                              : ((root.backend && root.backend.anyUpdateAvailable) ? root.accentColor : "#2ED573")
                                border.width: 2

                                Text {
                                    anchors.centerIn: parent
                                    text: (root.backend && root.backend.isCheckingUpdate) ? "↻" : ((root.backend && root.backend.anyUpdateAvailable) ? "🔄" : "✓")
                                    color: (root.backend && root.backend.anyUpdateAvailable) ? root.accentLight : ((root.backend && root.backend.isCheckingUpdate) ? root.textColor : "#2ED573")
                                    font.pixelSize: 24; font.bold: true
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 4
                                Text {
                                    text: (root.backend && root.backend.isCheckingUpdate)
                                          ? "Поиск обновлений и проверка целостности..."
                                          : ((root.backend && root.backend.anyUpdateAvailable)
                                             ? "Обновления доступны для скачивания"
                                             : "У вас установлена последняя версия")
                                    color: root.textColor; font.pixelSize: 18; font.bold: true
                                }
                                Text {
                                    text: "Последняя проверка: " + ((root.backend && root.backend.lastCheckTime) ? root.backend.lastCheckTime : "Только что")
                                          + "  •  Лаунчер v" + ((root.backend && root.backend.appVersion) ? root.backend.appVersion : "1.3.0")
                                          + "  •  Визуалы v" + ((root.backend && root.backend.gruppasClientVersion) ? root.backend.gruppasClientVersion : "1.0")
                                    color: root.subTextColor; font.pixelSize: 13
                                }
                            }

                            Row {
                                spacing: 8
                                Layout.alignment: Qt.AlignVCenter

                                Rectangle {
                                    visible: !!(root.backend && root.backend.anyUpdateAvailable && !root.backend.isAnyUpdating)
                                    width: 40; height: 40; radius: 8
                                    color: recheckBtnMouse.containsMouse ? root.innerInputBg : root.cardBg
                                    border.color: root.borderColor; border.width: 1
                                    Text { anchors.centerIn: parent; text: "↻"; color: root.textColor; font.pixelSize: 18; font.bold: true }
                                    MouseArea {
                                        id: recheckBtnMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                        onClicked: if (root.backend) root.backend.checkAllUpdates()
                                    }
                                }

                                Rectangle {
                                    width: (root.backend && root.backend.anyUpdateAvailable) ? 210 : 185
                                    height: 40; radius: 8
                                    color: mainUpdMouse.pressed
                                           ? Qt.darker(root.accentColor, 1.2)
                                           : (mainUpdMouse.containsMouse ? Qt.lighter(root.accentColor, 1.12) : root.accentColor)
                                    opacity: (root.backend && (root.backend.isAnyUpdating || root.backend.isCheckingUpdate)) ? 0.65 : 1.0

                                    Text {
                                        anchors.centerIn: parent
                                        text: (root.backend && root.backend.isAnyUpdating)
                                              ? "Установка..."
                                              : ((root.backend && root.backend.anyUpdateAvailable) ? "Скачать и установить всё" : "Проверить обновления")
                                        color: "#FFFFFF"; font.bold: true; font.pixelSize: 13
                                    }

                                    MouseArea {
                                        id: mainUpdMouse; anchors.fill: parent; hoverEnabled: true
                                        enabled: !(root.backend && (root.backend.isAnyUpdating || root.backend.isCheckingUpdate))
                                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ForbiddenCursor
                                        onClicked: {
                                            if (!root.backend) return;
                                            if (root.backend.anyUpdateAvailable) {
                                                root.backend.installAllUpdates();
                                            } else {
                                                root.backend.checkAllUpdates();
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // Единая секция "Доступные обновления" (карточка со списком)
                        Rectangle {
                            width: parent.width
                            radius: 12
                            color: root.cardBg
                            border.color: (root.backend && root.backend.anyUpdateAvailable) ? root.accentColor : root.borderColor
                            border.width: 1
                            implicitHeight: availCol.implicitHeight + 4
                            height: implicitHeight

                            Column {
                                id: availCol
                                width: parent.width

                                // Заголовок сворачиваемой группы
                                Item {
                                    width: parent.width; height: 54
                                    RowLayout {
                                        anchors.fill: parent; anchors.leftMargin: 18; anchors.rightMargin: 18; spacing: 12
                                        Column {
                                            Layout.fillWidth: true; spacing: 2
                                            Text { text: "Доступные обновления"; color: root.textColor; font.pixelSize: 14; font.bold: true }
                                            Text {
                                                text: (root.backend && root.backend.anyUpdateAvailable)
                                                      ? "Обновления лаунчера устанавливаются через updater.exe с правами администратора."
                                                      : "Все модули лаунчера и клиенты Gruppas Visual сверены по SHA-256."
                                                color: root.subTextColor; font.pixelSize: 12
                                            }
                                        }
                                        Text {
                                            text: updatesPageRoot.showAvailableSection ? "⌃" : "⌄"
                                            color: root.subTextColor; font.pixelSize: 16; font.bold: true
                                        }
                                    }
                                    MouseArea {
                                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                        onClicked: updatesPageRoot.showAvailableSection = !updatesPageRoot.showAvailableSection
                                    }
                                }

                                // Карточка 1: Обновление / Исправление Gruppas RP Launcher
                                Column {
                                    visible: updatesPageRoot.showAvailableSection && !!(root.backend && (root.backend.hasUpdate || root.backend.isUpdatingLauncher))
                                    width: parent.width

                                    Rectangle { width: parent.width; height: 1; color: root.borderColor }

                                    Item {
                                        width: parent.width
                                        height: launcherCardLayout.implicitHeight + 28

                                        ColumnLayout {
                                            id: launcherCardLayout
                                            anchors.left: parent.left; anchors.right: parent.right
                                            anchors.top: parent.top; anchors.margins: 18
                                            spacing: 8

                                            RowLayout {
                                                Layout.fillWidth: true; spacing: 12

                                                Rectangle {
                                                    height: 22; radius: 6; width: badgeLbl.implicitWidth + 16
                                                    color: (root.backend && root.backend.launcherUpdateIsHotfix) ? Qt.rgba(0.95, 0.61, 0.07, 0.18) : Qt.rgba(root.accentColor.r, root.accentColor.g, root.accentColor.b, 0.25)
                                                    border.color: (root.backend && root.backend.launcherUpdateIsHotfix) ? "#F39C12" : root.accentLight
                                                    border.width: 1
                                                    Text {
                                                        id: badgeLbl; anchors.centerIn: parent
                                                        text: (root.backend && root.backend.launcherUpdateIsHotfix) ? "Исправление" : "Новая версия"
                                                        color: (root.backend && root.backend.launcherUpdateIsHotfix) ? "#F5B041" : root.accentLight
                                                        font.pixelSize: 11; font.bold: true
                                                    }
                                                }

                                                Text {
                                                    Layout.fillWidth: true
                                                    text: (root.backend && root.backend.launcherUpdateIsHotfix)
                                                          ? ("Доступно исправление Gruppas RP Launcher (v" + root.backend.updateVersion + ")")
                                                          : ("Доступно обновление " + (root.backend ? root.backend.updateVersion : "") + " — Gruppas RP Launcher")
                                                    color: root.textColor; font.pixelSize: 14; font.bold: true; elide: Text.ElideRight
                                                }

                                                Rectangle {
                                                    width: 152; height: 32; radius: 7
                                                    color: lnchInstMouse.containsMouse ? Qt.lighter(root.accentColor, 1.15) : root.cardBg
                                                    border.color: root.accentLight; border.width: 1
                                                    opacity: (root.backend && root.backend.isUpdatingLauncher) ? 0.55 : 1.0
                                                    Text {
                                                        anchors.centerIn: parent
                                                        text: (root.backend && root.backend.isUpdatingLauncher) ? "Загрузка..." : "Скачать и установить"
                                                        color: root.textColor; font.pixelSize: 12; font.bold: true
                                                    }
                                                    MouseArea {
                                                        id: lnchInstMouse; anchors.fill: parent; hoverEnabled: true
                                                        enabled: !(root.backend && root.backend.isUpdatingLauncher)
                                                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ForbiddenCursor
                                                        onClicked: if (root.backend) root.backend.startUpdateProcess()
                                                    }
                                                }
                                            }

                                            Text {
                                                visible: !!(root.backend && root.backend.launcherUpdateSummary !== "")
                                                text: root.backend ? root.backend.launcherUpdateSummary : ""
                                                color: root.subTextColor; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true
                                            }

                                            // Список заменяемых файлов (DLL / EXE / и т.д.)
                                            Flow {
                                                visible: !!(root.backend && root.backend.launcherChangedFiles && root.backend.launcherChangedFiles.length > 0)
                                                Layout.fillWidth: true
                                                spacing: 6
                                                Repeater {
                                                    model: root.backend ? root.backend.launcherChangedFiles : []
                                                    Rectangle {
                                                        height: 22; radius: 5; width: fChipTxt.implicitWidth + 14
                                                        color: root.innerInputBg
                                                        border.color: root.borderColor; border.width: 1
                                                        Text {
                                                            id: fChipTxt; anchors.centerIn: parent
                                                            text: "↻ " + modelData
                                                            color: root.textColor; font.pixelSize: 11; font.family: "Consolas"
                                                        }
                                                    }
                                                }
                                            }

                                            ColumnLayout {
                                                visible: !!(root.backend && root.backend.isUpdatingLauncher)
                                                Layout.fillWidth: true; spacing: 4
                                                Text {
                                                    text: root.backend ? root.backend.updateStatusText : ""
                                                    color: root.accentLight; font.pixelSize: 12
                                                }
                                                ProgressBar {
                                                    Layout.fillWidth: true
                                                    value: root.backend ? (root.backend.updateProgress / 100.0) : 0
                                                }
                                            }
                                        }
                                    }
                                }

                                // Карточка 2: Обновление / Исправление визуалов Gruppas Client
                                Column {
                                    visible: updatesPageRoot.showAvailableSection && !!(root.backend && (root.backend.hasClientUpdate || root.backend.isUpdatingClient))
                                    width: parent.width

                                    Rectangle { width: parent.width; height: 1; color: root.borderColor }

                                    Item {
                                        width: parent.width
                                        height: clientCardLayout.implicitHeight + 28

                                        ColumnLayout {
                                            id: clientCardLayout
                                            anchors.left: parent.left; anchors.right: parent.right
                                            anchors.top: parent.top; anchors.margins: 18
                                            spacing: 8

                                            RowLayout {
                                                Layout.fillWidth: true; spacing: 12

                                                Rectangle {
                                                    height: 22; radius: 6; width: cBadgeLbl.implicitWidth + 16
                                                    color: Qt.rgba(0.95, 0.61, 0.07, 0.18)
                                                    border.color: "#F39C12"; border.width: 1
                                                    Text {
                                                        id: cBadgeLbl; anchors.centerIn: parent
                                                        text: "Исправление клиента"
                                                        color: "#F5B041"; font.pixelSize: 11; font.bold: true
                                                    }
                                                }

                                                Text {
                                                    Layout.fillWidth: true
                                                    text: "Gruppas Visuals (v" + (root.backend ? root.backend.gruppasClientVersion : "1.0") + ") — " + (root.backend ? root.backend.clientUpdateInfo : "")
                                                    color: root.textColor; font.pixelSize: 14; font.bold: true; elide: Text.ElideRight
                                                }

                                                Rectangle {
                                                    width: 152; height: 32; radius: 7
                                                    color: cliInstMouse.containsMouse ? Qt.lighter(root.accentColor, 1.15) : root.cardBg
                                                    border.color: root.accentLight; border.width: 1
                                                    opacity: (root.backend && root.backend.isUpdatingClient) ? 0.55 : 1.0
                                                    Text {
                                                        anchors.centerIn: parent
                                                        text: (root.backend && root.backend.isUpdatingClient) ? "Обновление..." : "Скачать и установить"
                                                        color: root.textColor; font.pixelSize: 12; font.bold: true
                                                    }
                                                    MouseArea {
                                                        id: cliInstMouse; anchors.fill: parent; hoverEnabled: true
                                                        enabled: !(root.backend && root.backend.isUpdatingClient)
                                                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ForbiddenCursor
                                                        onClicked: if (root.backend) root.backend.updateGruppasClient("")
                                                    }
                                                }
                                            }

                                            Flow {
                                                visible: !!(root.backend && root.backend.clientChangedFiles && root.backend.clientChangedFiles.length > 0)
                                                Layout.fillWidth: true; spacing: 6
                                                Repeater {
                                                    model: root.backend ? root.backend.clientChangedFiles : []
                                                    Rectangle {
                                                        height: 22; radius: 5; width: jarChipTxt.implicitWidth + 14
                                                        color: root.innerInputBg; border.color: root.borderColor; border.width: 1
                                                        Text {
                                                            id: jarChipTxt; anchors.centerIn: parent
                                                            text: "↻ " + modelData
                                                            color: root.textColor; font.pixelSize: 11; font.family: "Consolas"
                                                        }
                                                    }
                                                }
                                            }

                                            ColumnLayout {
                                                visible: !!(root.backend && root.backend.isUpdatingClient)
                                                Layout.fillWidth: true; spacing: 4
                                                Text {
                                                    text: root.backend ? root.backend.importStatusText : ""
                                                    color: root.accentLight; font.pixelSize: 12
                                                }
                                                ProgressBar {
                                                    Layout.fillWidth: true
                                                    value: root.backend ? (root.backend.importProgress / 100.0) : 0
                                                }
                                            }
                                        }
                                    }
                                }

                                // Если обновлений нет
                                Item {
                                    visible: updatesPageRoot.showAvailableSection && !(root.backend && (root.backend.hasUpdate || root.backend.hasClientUpdate || root.backend.isUpdatingLauncher || root.backend.isUpdatingClient))
                                    width: parent.width; height: 50
                                    Rectangle { width: parent.width; height: 1; color: root.borderColor }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 18
                                        text: "✓  На данный момент обновлений и исправлений не требуется."
                                        color: "#2ED573"; font.pixelSize: 13
                                    }
                                }
                            }
                        }

                        // Секция "Другие параметры" (как в Windows Update)
                        Text {
                            text: "Другие параметры"
                            color: root.textColor; font.pixelSize: 14; font.bold: true
                        }

                        Rectangle {
                            width: parent.width; radius: 12; color: root.cardBg
                            border.color: root.borderColor; border.width: 1
                            implicitHeight: extraOptCol.implicitHeight
                            height: implicitHeight

                            Column {
                                id: extraOptCol
                                width: parent.width

                                Item {
                                    width: parent.width; height: 56
                                    RowLayout {
                                        anchors.fill: parent; anchors.leftMargin: 18; anchors.rightMargin: 18; spacing: 14
                                        Text { text: "🕒"; font.pixelSize: 18 }
                                        Column {
                                            Layout.fillWidth: true; spacing: 2
                                            Text { text: "Журнал обновлений"; color: root.textColor; font.pixelSize: 14; font.bold: true }
                                            Text {
                                                text: (root.backend && root.backend.updateHistory && root.backend.updateHistory.length > 0)
                                                      ? ("Записей об обновлениях: " + root.backend.updateHistory.length)
                                                      : "История установленных обновлений и исправлений"
                                                color: root.subTextColor; font.pixelSize: 12
                                            }
                                        }
                                        Text {
                                            text: updatesPageRoot.showHistorySection ? "⌃" : "⌄"
                                            color: root.subTextColor; font.pixelSize: 16; font.bold: true
                                        }
                                    }
                                    MouseArea {
                                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                        onClicked: updatesPageRoot.showHistorySection = !updatesPageRoot.showHistorySection
                                    }
                                }

                                Column {
                                    visible: updatesPageRoot.showHistorySection
                                    width: parent.width

                                    Rectangle { width: parent.width; height: 1; color: root.borderColor }

                                    Item {
                                        visible: !(root.backend && root.backend.updateHistory && root.backend.updateHistory.length > 0)
                                        width: parent.width; height: 46
                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 50
                                            text: "Пока нет установленных обновлений."
                                            color: root.subTextColor; font.pixelSize: 12
                                        }
                                    }

                                    Repeater {
                                        model: root.backend ? root.backend.updateHistory : []
                                        Item {
                                            width: parent.width; height: 48
                                            RowLayout {
                                                anchors.fill: parent; anchors.leftMargin: 50; anchors.rightMargin: 18; spacing: 12
                                                Column {
                                                    Layout.fillWidth: true; spacing: 2
                                                    Text { text: modelData.title || ""; color: root.textColor; font.pixelSize: 13; font.bold: true; elide: Text.ElideRight; width: parent.width }
                                                    Text { text: modelData.files || ""; color: root.subTextColor; font.pixelSize: 11; elide: Text.ElideRight; width: parent.width }
                                                }
                                                Text { text: modelData.date || ""; color: root.subTextColor; font.pixelSize: 11 }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // 4. Локальный ИИ-помощник Gruppas
            Rectangle {
                color: root.currentThemeBg

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 36
                    spacing: 16

                    RowLayout {
                        Layout.fillWidth: true

                        ColumnLayout {
                            spacing: 2
                            Text {
                                text: "Локальный ИИ-помощник Gruppas"
                                color: root.textColor
                                font.pixelSize: 22
                                font.bold: true
                            }
                            Text {
                                text: "Модель Qwen 2.5 • Управление настройками и темами"
                                color: root.subTextColor
                                font.pixelSize: 12
                            }
                        }

                        Item { Layout.fillWidth: true }

                        Rectangle {
                            height: 28
                            radius: 14
                            color: "#152B22"
                            border.color: "#2ED573"
                            border.width: 1
                            implicitWidth: statusRow.implicitWidth + 18

                            Row {
                                id: statusRow
                                anchors.centerIn: parent
                                spacing: 6
                                Rectangle {
                                    width: 7; height: 7; radius: 4
                                    color: "#2ED573"
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                Text {
                                    text: (root.backend && root.backend.isAiThinking) ? "Думает..." : "Готов к работе"
                                    color: "#2ED573"
                                    font.pixelSize: 12
                                }
                            }
                        }
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 8

                        Repeater {
                            model: [
                                { label: "Включи тему OLED", cmd: "Включи тему OLED" },
                                { label: "Сделай зеленый цвет", cmd: "Сделай зеленый цвет" },
                                { label: "Выдели 8 ГБ RAM", cmd: "Выдели 8 ГБ RAM" },
                                { label: "Как настроить микрофон?", cmd: "Как настроить микрофон?" }
                            ]

                            delegate: Rectangle {
                                height: 30
                                radius: 8
                                color: root.cardBg
                                border.color: root.borderColor
                                border.width: 1
                                implicitWidth: chipText.implicitWidth + 18

                                Text {
                                    id: chipText
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: root.textColor
                                    font.pixelSize: 12
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        aiChatModel.append({
                                            sender: "user",
                                            message: modelData.cmd,
                                            hasAction: false,
                                            actionType: "",
                                            actionParam: "",
                                            actionDone: true,
                                            actionLabel: ""
                                        });
                                        if (root.backend) root.backend.askAi(modelData.cmd);
                                    }
                                }
                            }
                        }
                    }

                    ListView {
                        id: aiChatList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 10
                        model: aiChatModel

                        delegate: Rectangle {
                            width: aiChatList.width
                            implicitHeight: msgCol.implicitHeight + 24
                            radius: 10
                            color: model.sender === "assistant" ? root.cardBg : root.accentColor
                            border.color: root.borderColor
                            border.width: 1

                            Column {
                                id: msgCol
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 4

                                Text {
                                    text: model.message
                                    color: model.sender === "assistant" ? root.textColor : "#FFFFFF"
                                    wrapMode: Text.WordWrap
                                    width: parent.width - 24
                                    font.pixelSize: 13
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        TextField {
                            id: aiPromptInput
                            Layout.fillWidth: true
                            height: 40
                            placeholderText: "Задайте вопрос или попросите сменить тему/цвет/память..."
                            placeholderTextColor: root.subTextColor
                            color: root.textColor
                            leftPadding: 14
                            background: Rectangle {
                                color: root.innerInputBg
                                border.color: aiPromptInput.activeFocus ? root.accentColor : root.borderColor
                                border.width: 1
                                radius: 8
                            }
                            onAccepted: aiSendBtn.clicked()
                        }

                        Rectangle {
                            id: aiSendBtn
                            width: 100; height: 40; radius: 8
                            color: aiSendMouse.containsMouse ? Qt.lighter(root.cardBg, 1.2) : root.cardBg
                            border.color: root.borderColor
                            border.width: 1

                            signal clicked()
                            onClicked: {
                                var q = aiPromptInput.text.trim();
                                if (q === "") return;
                                aiChatModel.append({
                                    sender: "user",
                                    message: q,
                                    hasAction: false,
                                    actionType: "",
                                    actionParam: "",
                                    actionDone: true,
                                    actionLabel: ""
                                });
                                aiPromptInput.text = "";
                                if (root.backend) root.backend.askAi(q);
                            }

                            Text {
                                anchors.centerIn: parent
                                text: "Спросить"
                                color: root.textColor
                                font.pixelSize: 13
                            }

                            MouseArea {
                                id: aiSendMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: aiSendBtn.clicked()
                            }
                        }
                    }
                }
            }
        }
    }

    FileDialog {
        id: skinFileDialog
        title: "Выберите PNG файл скина (64x64, 64x32 или 128x128)"
        nameFilters: ["PNG изображения (*.png)"]
        onAccepted: {
            if (root.backend) {
                root.backend.uploadSkinFile(String(selectedFile));
            }
        }
    }

    FileDialog {
        id: capeFileDialog
        title: "Выберите PNG файл плаща (64x32 или HD)"
        nameFilters: ["PNG изображения (*.png)"]
        onAccepted: {
            if (root.backend) {
                root.backend.uploadCapeFile(String(selectedFile));
            }
        }
    }

    // Попап профиля Gruppas Account со скином и плащом
    Rectangle {
        id: profilePopup
        x: 76
        y: 16
        width: 382
        height: profilePopupCol.implicitHeight + 24
        radius: 12
        color: root.panelBg
        border.color: root.borderColor
        border.width: 1
        visible: root.showProfilePopup && root.backend && root.backend.isLoggedIn
        z: 95

        ColumnLayout {
            id: profilePopupCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 12
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Rectangle {
                    width: 40; height: 40; radius: 8
                    color: root.innerInputBg
                    border.color: root.borderColor
                    border.width: 1

                    SkinHeadAvatar {
                        id: popupHeadAvatar
                        anchors.fill: parent
                        anchors.margins: 1
                        cornerRadius: 7
                        skinSource: (root.backend && root.backend.isLoggedIn) ? root.backend.skinUrl : ""
                        opacity: (root.backend && root.backend.showAvatar && skinSource !== "" && ready) ? 1.0 : 0.0
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: popupHeadAvatar.opacity < 0.5
                        text: (root.backend && root.backend.username && root.backend.username.length > 0) ? root.backend.username[0].toUpperCase() : "P"
                        color: root.textColor
                        font.bold: true
                        font.pixelSize: 15
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        text: (root.backend && root.backend.username) ? root.backend.username : "Аккаунт"
                        color: root.textColor
                        font.bold: true
                        font.pixelSize: 14
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Text {
                        text: "Gruppas Account • " + (root.backend && root.backend.skinModel === "slim" ? "Алекс (Slim)" : "Стив (Classic)")
                        color: root.accentLight
                        font.pixelSize: 11
                    }
                }

                Rectangle {
                    width: 28; height: 28; radius: 6
                    color: refreshSkinMouse.containsMouse ? root.accentColor : root.innerInputBg
                    border.color: root.borderColor
                    border.width: 1
                    Text {
                        anchors.centerIn: parent
                        text: "↻"
                        color: refreshSkinMouse.containsMouse ? "#FFFFFF" : root.textColor
                        font.pixelSize: 14
                        font.bold: true
                    }
                    MouseArea {
                        id: refreshSkinMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        enabled: root.backend && !root.backend.skinBusy
                        onClicked: if (root.backend) root.backend.refreshAccountSkin()
                    }
                }
            }

            // Панель скина и плаща
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: skinRowContent.implicitHeight + 16
                radius: 8
                color: root.innerInputBg
                border.color: root.borderColor
                border.width: 1

                RowLayout {
                    id: skinRowContent
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 8
                    spacing: 10

                    // Интерактивная 3D-модель скина и плаща
                    Rectangle {
                        Layout.preferredWidth: 118
                        Layout.preferredHeight: 164
                        radius: 8
                        color: root.currentThemeBg
                        border.color: root.borderColor
                        border.width: 1
                        clip: true

                        Skin3DView {
                            id: profileSkin3d
                            anchors.fill: parent
                            anchors.margins: 4
                            anchors.bottomMargin: 18
                            skinSource: (root.backend && root.backend.isLoggedIn) ? root.backend.skinUrl : ""
                            capeSource: (root.backend && root.backend.isLoggedIn && root.backend.hasCape) ? root.backend.capeUrl : ""
                            slimModel: root.backend && root.backend.skinModel === "slim"
                            glowColor: root.accentColor
                            animate: root.showProfilePopup && root.backend && root.backend.isLoggedIn
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 4
                            text: "3D • крути мышкой"
                            color: root.subTextColor
                            font.pixelSize: 9
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        // Переключатель Стив / Алекс
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Rectangle {
                                Layout.fillWidth: true; height: 26; radius: 6
                                color: (root.backend && root.backend.skinModel !== "slim") ? root.accentColor : root.panelBg
                                border.color: (root.backend && root.backend.skinModel !== "slim") ? root.accentColor : root.borderColor
                                border.width: 1
                                Text {
                                    anchors.centerIn: parent
                                    text: "Стив"
                                    color: (root.backend && root.backend.skinModel !== "slim") ? "#FFFFFF" : root.textColor
                                    font.pixelSize: 11; font.bold: true
                                }
                                MouseArea {
                                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                    enabled: root.backend && !root.backend.skinBusy
                                    onClicked: if (root.backend) root.backend.setAccountSkinModel("default")
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true; height: 26; radius: 6
                                color: (root.backend && root.backend.skinModel === "slim") ? root.accentColor : root.panelBg
                                border.color: (root.backend && root.backend.skinModel === "slim") ? root.accentColor : root.borderColor
                                border.width: 1
                                Text {
                                    anchors.centerIn: parent
                                    text: "Алекс"
                                    color: (root.backend && root.backend.skinModel === "slim") ? "#FFFFFF" : root.textColor
                                    font.pixelSize: 11; font.bold: true
                                }
                                MouseArea {
                                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                    enabled: root.backend && !root.backend.skinBusy
                                    onClicked: if (root.backend) root.backend.setAccountSkinModel("slim")
                                }
                            }
                        }

                        // Загрузить скин
                        Rectangle {
                            Layout.fillWidth: true; height: 28; radius: 6
                            color: upSkinMouse.containsMouse ? Qt.lighter(root.accentColor, 1.1) : root.accentColor
                            Text {
                                anchors.centerIn: parent
                                text: "🧥  Загрузить скин (.png)"
                                color: "#FFFFFF"
                                font.pixelSize: 11; font.bold: true
                            }
                            MouseArea {
                                id: upSkinMouse
                                anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                enabled: root.backend && !root.backend.skinBusy
                                onClicked: skinFileDialog.open()
                            }
                        }

                        // Загрузить плащ
                        Rectangle {
                            Layout.fillWidth: true; height: 28; radius: 6
                            color: upCapeMouse.containsMouse ? (root.isLightTheme ? "#E4E7EB" : "#2D3340") : root.panelBg
                            border.color: root.borderColor; border.width: 1
                            Text {
                                anchors.centerIn: parent
                                text: root.backend && root.backend.hasCape ? "🛡  Сменить плащ (.png)" : "🛡  Загрузить плащ (.png)"
                                color: root.textColor
                                font.pixelSize: 11; font.bold: true
                            }
                            MouseArea {
                                id: upCapeMouse
                                anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                enabled: root.backend && !root.backend.skinBusy
                                onClicked: capeFileDialog.open()
                            }
                        }

                        // Удалить плащ
                        Rectangle {
                            Layout.fillWidth: true; height: 26; radius: 6
                            visible: root.backend && root.backend.hasCape
                            color: rmCapeMouse.containsMouse ? "#3A1D24" : root.panelBg
                            border.color: rmCapeMouse.containsMouse ? "#FF4757" : root.borderColor
                            border.width: 1
                            Text {
                                anchors.centerIn: parent
                                text: "Убрать плащ"
                                color: rmCapeMouse.containsMouse ? "#FF6B81" : root.subTextColor
                                font.pixelSize: 11; font.bold: true
                            }
                            MouseArea {
                                id: rmCapeMouse
                                anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                enabled: root.backend && !root.backend.skinBusy
                                onClicked: if (root.backend) root.backend.removeAccountCape()
                            }
                        }
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                visible: root.backend && (root.backend.skinBusy || root.backend.skinStatusText !== "")
                text: (root.backend && root.backend.skinBusy) ? "⏳ Синхронизация скина..." : (root.backend ? root.backend.skinStatusText : "")
                color: (root.backend && root.backend.skinStatusText.indexOf("Ошибка") !== -1) ? "#FF6B81" : root.accentLight
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Rectangle {
                    Layout.fillWidth: true
                    height: 32
                    radius: 6
                    color: cabinetMouse.containsMouse ? (root.isLightTheme ? "#E4E7EB" : "#2D3340") : root.innerInputBg
                    border.color: root.borderColor
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: "🌐  3D в кабинете"
                        color: root.textColor
                        font.pixelSize: 11
                        font.bold: true
                    }

                    MouseArea {
                        id: cabinetMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: Qt.openUrlExternally("https://gruppasrp.pp.ua/account/index.php")
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 110
                    height: 32
                    radius: 6
                    color: logoutMouse.containsMouse ? "#3A1D24" : root.innerInputBg
                    border.color: logoutMouse.containsMouse ? "#FF4757" : root.borderColor
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: "🚪  Выйти"
                        color: logoutMouse.containsMouse ? "#FF6B81" : root.textColor
                        font.pixelSize: 11
                        font.bold: true
                    }

                    MouseArea {
                        id: logoutMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.showProfilePopup = false;
                            if (root.backend) {
                                root.backend.logout();
                            }
                        }
                    }
                }
            }
        }
    }

    // Окно авторизации в стиле Gruppas RP
    Rectangle {
        id: loginModalDim
        anchors.fill: parent
        color: "#A6000000"
        visible: false
        z: 100

        MouseArea {
            anchors.fill: parent
            onClicked: loginModalDim.visible = false
        }

        Rectangle {
            width: 380
            height: Math.max(300, loginCol.implicitHeight + 48)
            radius: 14
            color: root.panelBg
            border.color: root.borderColor
            border.width: 1
            anchors.centerIn: parent

            MouseArea { anchors.fill: parent }

            Column {
                id: loginCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 24
                spacing: 12

                Column {
                    width: parent.width
                    spacing: 4

                    Text {
                        text: "Вход в Gruppas RP"
                        color: root.textColor
                        font.pixelSize: 20
                        font.bold: true
                    }

                    Text {
                        text: "Авторизация через gruppasrp.pp.ua"
                        color: root.subTextColor
                        font.pixelSize: 12
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: Qt.openUrlExternally("https://gruppasrp.pp.ua/account")
                        }
                    }
                }

                Rectangle {
                    width: parent.width
                    height: 36
                    radius: 8
                    color: gidBtnMouse.pressed ? "#2E265B" : (gidBtnMouse.containsMouse ? "#252145" : root.innerInputBg)
                    border.width: 1
                    border.color: root.backend.isGruppasIdWaiting ? "#A855F7" : "#6366F1"

                    Row {
                        anchors.centerIn: parent
                        spacing: 8

                        Rectangle {
                            width: 20
                            height: 20
                            radius: 5
                            anchors.verticalCenter: parent.verticalCenter
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: "#7C3AED" }
                                GradientStop { position: 1.0; color: "#4F46E5" }
                            }
                            Text {
                                anchors.centerIn: parent
                                text: "ID"
                                color: "#FFFFFF"
                                font.pixelSize: 10
                                font.bold: true
                            }
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: root.backend.isGruppasIdWaiting ? "Ожидание браузера... (Отмена)" : "Войти через Gruppas ID"
                            color: root.textColor
                            font.pixelSize: 12.5
                            font.bold: true
                        }
                    }

                    MouseArea {
                        id: gidBtnMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        enabled: !root.isLoggingIn
                        onClicked: root.backend.loginWithGruppasId()
                    }
                }

                Row {
                    width: parent.width
                    spacing: 8
                    Rectangle { width: (parent.width - orTxt.width - 16) / 2; height: 1; color: root.borderColor; anchors.verticalCenter: parent.verticalCenter }
                    Text { id: orTxt; text: "или по нику"; color: root.subTextColor; font.pixelSize: 11 }
                    Rectangle { width: (parent.width - orTxt.width - 16) / 2; height: 1; color: root.borderColor; anchors.verticalCenter: parent.verticalCenter }
                }

                TextField {
                    id: loginUserInput
                    width: parent.width
                    height: 42
                    placeholderText: "Игровой ник"
                    placeholderTextColor: root.subTextColor
                    color: root.textColor
                    font.pixelSize: 13
                    leftPadding: 14
                    rightPadding: 14
                    background: Rectangle {
                        radius: 8
                        color: root.innerInputBg
                        border.color: loginUserInput.activeFocus ? root.accentColor : root.borderColor
                        border.width: 1
                    }
                }

                TextField {
                    id: loginPassInput
                    width: parent.width
                    height: 42
                    placeholderText: "Пароль аккаунта"
                    placeholderTextColor: root.subTextColor
                    color: root.textColor
                    font.pixelSize: 13
                    echoMode: TextInput.Password
                    leftPadding: 14
                    rightPadding: 14
                    background: Rectangle {
                        radius: 8
                        color: root.innerInputBg
                        border.color: loginPassInput.activeFocus ? root.accentColor : root.borderColor
                        border.width: 1
                    }
                    onAccepted: root.submitLogin()
                }

                Text {
                    visible: root.loginErrorMessage !== ""
                    text: root.loginErrorMessage
                    color: "#FF4757"
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                    width: parent.width
                }

                Rectangle {
                    width: parent.width
                    height: 44
                    radius: 8
                    color: root.isLoggingIn
                           ? Qt.darker(root.accentColor, 1.3)
                           : (loginBtnMouse.pressed
                              ? Qt.darker(root.accentColor, 1.2)
                              : (loginBtnMouse.containsMouse ? Qt.lighter(root.accentColor, 1.1) : root.accentColor))

                    Text {
                        anchors.centerIn: parent
                        text: root.isLoggingIn ? "Вход..." : "Войти в аккаунт"
                        color: "#FFFFFF"
                        font.pixelSize: 14
                        font.bold: true
                    }

                    MouseArea {
                        id: loginBtnMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        enabled: !root.isLoggingIn
                        onClicked: root.submitLogin()
                    }
                }
            }
        }
    }

    // Модальное окно Настройки (4 раздела)
    Rectangle {
        id: settingsModalDim
        anchors.fill: parent
        color: "#B8000000"
        visible: root.showSettings
        z: 110

        property int activeSection: 0
        property int selectedRamMb: (root.backend && root.backend.ramMb) ? root.backend.ramMb : 16384

        onVisibleChanged: {
            if (visible && root.backend && root.backend.ramMb) {
                selectedRamMb = root.backend.ramMb;
            }
        }

        MouseArea { anchors.fill: parent }

        Rectangle {
            width: 760
            height: 500
            radius: 14
            color: root.panelBg
            border.color: root.borderColor
            border.width: 1
            anchors.centerIn: parent

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 24
                spacing: 16

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        text: "Настройки"
                        color: root.textColor
                        font.pixelSize: 20
                        font.bold: true
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        text: "✕"
                        color: root.subTextColor
                        font.pixelSize: 18
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.showSettings = false
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 20

                    Column {
                        Layout.preferredWidth: 170
                        Layout.fillHeight: true
                        spacing: 6

                        Repeater {
                            model: ["Основные", "Внешний вид", "Диспетчер Java", "О лаунчере"]
                            delegate: Rectangle {
                                width: 170; height: 36; radius: 8
                                color: settingsModalDim.activeSection === index ? root.accentColor : "transparent"

                                Text {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 12
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData
                                    color: settingsModalDim.activeSection === index ? "#FFFFFF" : root.subTextColor
                                    font.pixelSize: 13
                                    font.bold: settingsModalDim.activeSection === index
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: settingsModalDim.activeSection = index
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 12
                        color: root.cardBg
                        border.color: root.borderColor
                        border.width: 1

                        Column {
                            anchors.fill: parent
                            anchors.margins: 24
                            spacing: 18
                            visible: settingsModalDim.activeSection === 0

                            Text {
                                text: "Основные параметры"
                                color: root.textColor
                                font.pixelSize: 18
                                font.bold: true
                            }

                            SettingRow {
                                title: "Сворачивать при запуске игры"
                                subtitle: "Скрывать лаунчер при активном процессе Minecraft"
                                isChecked: true
                            }

                            SettingRow {
                                title: "Закрывать лаунчер после игры"
                                subtitle: "Освобождать ресурсы после завершения игры"
                                isChecked: false
                            }
                        }

                        Column {
                            anchors.fill: parent
                            anchors.margins: 24
                            spacing: 18
                            visible: settingsModalDim.activeSection === 1

                            Text {
                                text: "Тема оформления"
                                color: root.textColor
                                font.pixelSize: 16
                                font.bold: true
                            }

                            Row {
                                spacing: 10
                                Repeater {
                                    model: ["Dark", "OLED", "Light"]
                                    delegate: Rectangle {
                                        width: 84; height: 34; radius: 8
                                        color: root.currentTheme === modelData ? root.accentColor : root.innerInputBg
                                        border.color: root.borderColor
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: modelData
                                            color: root.currentTheme === modelData ? "#FFFFFF" : root.textColor
                                            font.pixelSize: 13
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                if (root.backend) root.backend.setThemeMode(modelData);
                                            }
                                        }
                                    }
                                }
                            }

                            Text {
                                text: "Акцентный цвет"
                                color: root.textColor
                                font.pixelSize: 16
                                font.bold: true
                            }

                            Row {
                                spacing: 12
                                Repeater {
                                    model: [
                                        { hex: "#6827B0", label: "Фиолетовый" },
                                        { hex: "#2980B9", label: "Синий" },
                                        { hex: "#27AE60", label: "Зелёный" },
                                        { hex: "#E67E22", label: "Оранжевый" },
                                        { hex: "#DC2626", label: "Красный" },
                                        { hex: "#E74C3C", label: "Коралловый" },
                                        { hex: "#EC407A", label: "Розовый" }
                                    ]
                                    delegate: Rectangle {
                                        width: 30; height: 30; radius: 15
                                        color: modelData.hex
                                        border.color: root.accentColor.toString().toLowerCase() === modelData.hex.toLowerCase() ? "#FFFFFF" : "transparent"
                                        border.width: 2
                                        scale: swatchMouse.containsMouse ? 1.12 : 1.0
                                        Behavior on scale { NumberAnimation { duration: 120 } }
                                        ToolTip.visible: swatchMouse.containsMouse
                                        ToolTip.text: modelData.label
                                        MouseArea {
                                            id: swatchMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                if (root.backend) root.backend.setAccentColor(modelData.hex);
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Column {
                            anchors.fill: parent
                            anchors.margins: 24
                            spacing: 18
                            visible: settingsModalDim.activeSection === 2

                            Text {
                                text: "Выделение оперативной памяти"
                                color: root.textColor
                                font.pixelSize: 18
                                font.bold: true
                            }

                            RowLayout {
                                width: parent.width
                                Text {
                                    text: "Оперативная память (RAM):"
                                    color: root.textColor
                                    font.pixelSize: 14
                                }
                                Item { Layout.fillWidth: true }
                                Text {
                                    text: settingsModalDim.selectedRamMb + " MB (" + Math.round(settingsModalDim.selectedRamMb / 1024) + " GB)"
                                    color: root.accentLight
                                    font.pixelSize: 14
                                    font.bold: true
                                }
                            }

                            Slider {
                                width: parent.width
                                from: 1024
                                to: (root.backend && root.backend.totalSystemRamMb) ? root.backend.totalSystemRamMb : 16384
                                stepSize: 512
                                value: settingsModalDim.selectedRamMb
                                onMoved: settingsModalDim.selectedRamMb = Math.round(value)
                            }

                            RowLayout {
                                width: parent.width
                                Text { text: "1024 MB"; color: root.subTextColor; font.pixelSize: 12 }
                                Item { Layout.fillWidth: true }
                                Text {
                                    text: "Всего в ПК: " + ((root.backend && root.backend.totalSystemRamMb) ? root.backend.totalSystemRamMb : 16384) + " MB"
                                    color: root.subTextColor
                                    font.pixelSize: 12
                                }
                            }

                            Rectangle {
                                width: parent.width
                                height: 54
                                radius: 10
                                color: root.cardBg
                                border.color: root.borderColor
                                border.width: 1
                                Text {
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    verticalAlignment: Text.AlignVCenter
                                    wrapMode: Text.WordWrap
                                    text: "Встроенная Java (8 / 17 / 21 / 25) загружается и настраивается автоматически вместе с версией Minecraft — отдельная установка не требуется."
                                    color: root.subTextColor
                                    font.pixelSize: 12
                                }
                            }
                        }

                        Column {
                            anchors.fill: parent
                            anchors.margins: 24
                            spacing: 10
                            visible: settingsModalDim.activeSection === 3

                            Text {
                                text: "Gruppas RP Launcher"
                                color: root.textColor
                                font.pixelSize: 20
                                font.bold: true
                            }
                            Text {
                                text: "Версия: " + ((root.backend && root.backend.appVersion) ? root.backend.appVersion : "1.3.0")
                                color: root.subTextColor
                                font.pixelSize: 14
                            }
                            Text {
                                text: "Архитектура: Qt 6 / C++ / MinGW 64-bit"
                                color: root.subTextColor
                                font.pixelSize: 14
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    Rectangle {
                        width: 110; height: 36; radius: 8
                        color: root.accentColor
                        Text {
                            anchors.centerIn: parent
                            text: "Сохранить"
                            color: "#FFFFFF"
                            font.bold: true
                            font.pixelSize: 13
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (root.backend) {
                                    root.backend.setRamMb(settingsModalDim.selectedRamMb);
                                }
                                root.showSettings = false;
                            }
                        }
                    }
                }
            }
        }
    }

    // Окно создания сборки (NeoForge / Vanilla + выбор версии)
    Rectangle {
        id: createInstanceModal
        anchors.fill: parent
        color: "#A6000000"
        visible: root.showCreateModal
        z: 100

        property string selectedLoader: "Fabric"
        property string selectedClient: "Minecraft"
        readonly property var loaderVersions: (root.backend && root.backend.availableVersions.length > 0)
            ? root.backend.availableVersionsForLoader(selectedLoader)
            : ["1.21.4", "1.21.1", "1.20.1", "1.18.2", "1.16.5", "1.12.2"]
        readonly property string selectedVersion: (newInstVersionCombo.currentIndex >= 0 && newInstVersionCombo.currentIndex < loaderVersions.length)
            ? loaderVersions[newInstVersionCombo.currentIndex]
            : (loaderVersions.length > 0 ? loaderVersions[0] : "")
        readonly property bool gruppasSupported: {
            var _dep = root.backend ? root.backend.gruppasManifestLoaded : false;
            return (root.backend && selectedVersion !== "")
                ? root.backend.isGruppasClientSupported(selectedVersion, selectedLoader)
                : false;
        }

        function pickDefaultVersion() {
            var idx = loaderVersions.indexOf("1.21.4");
            if (idx < 0) idx = loaderVersions.indexOf("1.21.1");
            if (idx < 0) idx = loaderVersions.indexOf("1.20.1");
            if (idx < 0) idx = 0;
            newInstVersionCombo.currentIndex = idx;
        }

        onGruppasSupportedChanged: {
            if (!gruppasSupported && selectedClient === "Gruppas Client") {
                selectedClient = "Minecraft";
            }
        }

        onVisibleChanged: {
            if (visible) {
                selectedLoader = "Fabric";
                selectedClient = "Minecraft";
                pickDefaultVersion();
            }
        }

        MouseArea {
            anchors.fill: parent
            onClicked: root.showCreateModal = false
        }

        Rectangle {
            width: 480
            height: 458
            radius: 16
            color: root.panelBg
            border.color: root.borderColor
            border.width: 1
            anchors.centerIn: parent

            MouseArea { anchors.fill: parent }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 28
                spacing: 16

                RowLayout {
                    Layout.fillWidth: true

                    Text {
                        text: root.tr("newInstance")
                        color: root.textColor
                        font.pixelSize: 20
                        font.bold: true
                    }

                    Item { Layout.fillWidth: true }

                    Text {
                        text: "✕"
                        color: closeCreateMouse.containsMouse ? root.textColor : root.subTextColor
                        font.pixelSize: 16

                        MouseArea {
                            id: closeCreateMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.showCreateModal = false
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Text {
                        text: root.tr("instanceName")
                        color: root.subTextColor
                        font.pixelSize: 12
                    }

                    TextField {
                        id: newInstNameInput
                        Layout.fillWidth: true
                        height: 42
                        placeholderText: "Gruppas Season 1"
                        placeholderTextColor: root.subTextColor
                        color: root.textColor
                        font.pixelSize: 13
                        leftPadding: 14
                        rightPadding: 14
                        background: Rectangle {
                            radius: 8
                            color: root.innerInputBg
                            border.color: newInstNameInput.activeFocus ? root.accentColor : root.borderColor
                            border.width: 1
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Text {
                        text: root.tr("loader")
                        color: root.subTextColor
                        font.pixelSize: 12
                    }

                    Row {
                        spacing: 8

                        Repeater {
                            model: [
                                { name: "Fabric", icon: "🧵", iconColor: "#E8D5B7" },
                                { name: "Forge", icon: "⚒", iconColor: "#60A5FA" },
                                { name: "NeoForge", icon: "⚡", iconColor: "#FF9F43" },
                                { name: "Vanilla", icon: "🧊", iconColor: "#93C5FD" }
                            ]
                            delegate: Rectangle {
                                width: 100
                                height: 38
                                radius: 8
                                color: createInstanceModal.selectedLoader === modelData.name ? root.accentColor : root.innerInputBg
                                border.color: createInstanceModal.selectedLoader === modelData.name ? root.accentLight : root.borderColor
                                border.width: 1

                                Row {
                                    anchors.centerIn: parent
                                    spacing: 5
                                    Text { text: modelData.icon; font.pixelSize: 12; color: modelData.iconColor }
                                    Text {
                                        text: modelData.name
                                        color: createInstanceModal.selectedLoader === modelData.name ? "#FFFFFF" : root.textColor
                                        font.bold: true
                                        font.pixelSize: 12
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        createInstanceModal.selectedLoader = modelData.name;
                                        createInstanceModal.pickDefaultVersion();
                                    }
                                }
                            }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Text {
                        text: "Клиент"
                        color: root.subTextColor
                        font.pixelSize: 12
                    }

                    Row {
                        spacing: 10

                        Rectangle {
                            width: 196
                            height: 38
                            radius: 8
                            color: createInstanceModal.selectedClient === "Minecraft" ? root.accentColor : root.innerInputBg
                            border.color: createInstanceModal.selectedClient === "Minecraft" ? root.accentLight : root.borderColor
                            border.width: 1

                            Text {
                                anchors.centerIn: parent
                                text: "🎮  Minecraft"
                                color: createInstanceModal.selectedClient === "Minecraft" ? "#FFFFFF" : root.textColor
                                font.bold: true
                                font.pixelSize: 13
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: createInstanceModal.selectedClient = "Minecraft"
                            }
                        }

                        Rectangle {
                            width: 218
                            height: 38
                            radius: 8
                            opacity: createInstanceModal.gruppasSupported ? 1.0 : 0.42
                            color: (createInstanceModal.gruppasSupported && createInstanceModal.selectedClient === "Gruppas Client")
                                   ? root.accentColor : root.innerInputBg
                            border.color: (createInstanceModal.gruppasSupported && createInstanceModal.selectedClient === "Gruppas Client")
                                          ? root.accentLight : root.borderColor
                            border.width: 1

                            Text {
                                anchors.centerIn: parent
                                text: createInstanceModal.gruppasSupported ? "✨  Gruppas Client" : "✨  Gruppas Client (недоступно)"
                                color: (createInstanceModal.gruppasSupported && createInstanceModal.selectedClient === "Gruppas Client") ? "#FFFFFF" : root.textColor
                                font.bold: true
                                font.pixelSize: 12
                            }

                            MouseArea {
                                anchors.fill: parent
                                enabled: createInstanceModal.gruppasSupported
                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ForbiddenCursor
                                onClicked: createInstanceModal.selectedClient = "Gruppas Client"
                            }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Text {
                        text: root.tr("version")
                        color: root.subTextColor
                        font.pixelSize: 12
                    }

                    ComboBox {
                        id: newInstVersionCombo
                        Layout.fillWidth: true
                        height: 42
                        model: createInstanceModal.loaderVersions

                        background: Rectangle {
                            radius: 8
                            color: root.innerInputBg
                            border.color: newInstVersionCombo.pressed || newInstVersionCombo.popup.visible ? root.accentColor : root.borderColor
                            border.width: 1
                        }

                        contentItem: Text {
                            leftPadding: 14
                            text: newInstVersionCombo.displayText
                            color: root.textColor
                            font.pixelSize: 13
                            verticalAlignment: Text.AlignVCenter
                        }

                        indicator: Text {
                            anchors.right: parent.right
                            anchors.rightMargin: 14
                            anchors.verticalCenter: parent.verticalCenter
                            text: "⇕"
                            color: root.subTextColor
                            font.pixelSize: 14
                        }

                        popup: Popup {
                            y: newInstVersionCombo.height + 2
                            width: newInstVersionCombo.width
                            height: Math.min(260, contentItem.contentHeight + 8)
                            padding: 4
                            clip: true

                            background: Rectangle {
                                color: root.panelBg
                                border.color: root.borderColor
                                border.width: 1
                                radius: 6
                            }

                            contentItem: ListView {
                                clip: true
                                implicitHeight: contentHeight
                                model: newInstVersionCombo.popup.visible ? newInstVersionCombo.delegateModel : null
                                currentIndex: newInstVersionCombo.highlightedIndex
                                boundsBehavior: Flickable.StopAtBounds
                                ScrollBar.vertical: ScrollBar {
                                    policy: ScrollBar.AsNeeded
                                }
                            }
                        }

                        delegate: ItemDelegate {
                            width: newInstVersionCombo.width - 8
                            height: 34
                            highlighted: newInstVersionCombo.highlightedIndex === index

                            background: Rectangle {
                                color: highlighted ? (root.isLightTheme ? "#EAEFF5" : "#232732") : "transparent"
                                radius: 4
                            }

                            contentItem: RowLayout {
                                spacing: 8
                                Text {
                                    text: modelData
                                    color: root.textColor
                                    font.pixelSize: 13
                                    leftPadding: 10
                                    verticalAlignment: Text.AlignVCenter
                                }
                                Item { Layout.fillWidth: true }
                                Text {
                                    visible: root.backend ? root.backend.isGruppasClientSupported(modelData, createInstanceModal.selectedLoader) : false
                                    text: "✨ Gruppas"
                                    color: root.isLightTheme ? root.accentColor : root.accentLight
                                    font.pixelSize: 11
                                    font.bold: true
                                    rightPadding: 12
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Rectangle {
                        Layout.fillWidth: true
                        height: 40
                        radius: 8
                        color: cancelCreateMouse.containsMouse ? Qt.lighter(root.innerInputBg, 1.15) : root.innerInputBg
                        border.color: root.borderColor
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: "Отмена"
                            color: root.textColor
                            font.bold: true
                            font.pixelSize: 13
                        }

                        MouseArea {
                            id: cancelCreateMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.showCreateModal = false
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 40
                        radius: 8
                        color: confirmCreateMouse.containsMouse ? Qt.lighter(root.accentColor, 1.12) : root.accentColor

                        Text {
                            anchors.centerIn: parent
                            text: root.tr("create")
                            color: "#FFFFFF"
                            font.bold: true
                            font.pixelSize: 13
                        }

                        MouseArea {
                            id: confirmCreateMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                var instName = newInstNameInput.text.trim();
                                if (instName === "") instName = "Gruppas " + (newInstVersionCombo.currentText || "1.21.4");
                                var instVer = newInstVersionCombo.currentText || "1.21.4";
                                var instLoader = createInstanceModal.selectedLoader;
                                var instClient = createInstanceModal.gruppasSupported ? createInstanceModal.selectedClient : "Minecraft";
                                if (root.backend) {
                                    root.backend.createAndDownloadInstance(instName, instVer, instLoader, instClient);
                                }
                                newInstNameInput.text = "";
                                root.showCreateModal = false;
                            }
                        }
                    }
                }
            }
        }
    }

    // Экран управления сборкой (Моды, Ресурс-паки, Каталог Modrinth)
    Rectangle {
        id: instanceViewDim
        anchors.fill: parent
        color: root.currentThemeBg
        visible: false
        z: 90

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 28
            spacing: 18

            Rectangle {
                Layout.fillWidth: true
                height: 112
                radius: 14
                color: root.cardBg
                border.color: root.borderColor
                border.width: 1

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 16

                    Rectangle {
                        width: 42; height: 42; radius: 10
                        color: backInstMouse.containsMouse ? root.innerInputBg : "transparent"
                        border.color: root.borderColor
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: "←"
                            color: root.textColor
                            font.pixelSize: 18
                        }

                        MouseArea {
                            id: backInstMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: instanceViewDim.visible = false
                        }
                    }

                    Rectangle {
                        width: 54; height: 54; radius: 12
                        color: Qt.rgba(root.accentColor.r, root.accentColor.g, root.accentColor.b, 0.22)
                        border.color: root.accentColor
                        border.width: 1
                        Text {
                            anchors.centerIn: parent
                            text: "🧊"
                            font.pixelSize: 24
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        Rectangle {
                            height: 20
                            radius: 5
                            color: Qt.rgba(root.accentColor.r, root.accentColor.g, root.accentColor.b, 0.25)
                            implicitWidth: loaderBadgeTxt.implicitWidth + 12

                            Text {
                                id: loaderBadgeTxt
                                anchors.centerIn: parent
                                text: (root.selectedInstance ? (root.selectedInstance.loader || "NeoForge") : "NeoForge") +
                                      " • MC " + (root.selectedInstance ? (root.selectedInstance.version || "1.21.1") : "1.21.1")
                                color: root.accentLight
                                font.pixelSize: 11
                                font.bold: true
                            }
                        }

                        Text {
                            text: root.selectedInstance ? root.selectedInstance.name : "Сборка"
                            color: root.textColor
                            font.pixelSize: 22
                            font.bold: true
                        }

                        Row {
                            spacing: 16
                            Text {
                                text: "СТАТУС: Готова к запуску"
                                color: "#2ED573"
                                font.pixelSize: 11
                                font.bold: true
                            }
                            Text {
                                text: "ВРЕМЯ: " + (root.selectedInstance && root.selectedInstance.playTime ? root.selectedInstance.playTime : "0m")
                                color: root.subTextColor
                                font.pixelSize: 11
                            }
                        }
                    }

                    FileDialog {
                        id: exportOgmDialog
                        title: "Экспортировать сборку в .ogm"
                        fileMode: FileDialog.SaveFile
                        nameFilters: ["Модпак Gruppas (*.ogm)"]
                        onAccepted: {
                            root.exportSelectionMode = false;
                            root.exportSelectedInstance = null;
                            if (root.backend && root.selectedInstance) {
                                var rawPath = String(selectedFile);
                                var localPath = decodeURIComponent(rawPath.replace(/^file:\/{3}/i, ""));
                                if (localPath !== "") {
                                    root.backend.exportOgmModpack(root.selectedInstance.name, localPath);
                                }
                            }
                        }
                    }

                    Rectangle {
                        width: 136; height: 40; radius: 8
                        color: exportOgmMouse.containsMouse ? root.innerInputBg : root.panelBg
                        border.color: root.borderColor
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: "📦  Экспорт .ogm"
                            color: root.textColor
                            font.pixelSize: 13
                        }

                        MouseArea {
                            id: exportOgmMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: exportOgmDialog.open()
                        }
                    }

                    Rectangle {
                        width: 132; height: 40; radius: 8
                        color: folderBtnMouse.containsMouse ? root.innerInputBg : root.panelBg
                        border.color: root.borderColor
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: "📁  Папка сборки"
                            color: root.textColor
                            font.pixelSize: 13
                        }

                        MouseArea {
                            id: folderBtnMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (root.backend && root.selectedInstance) {
                                    root.backend.openInstanceFolder(root.selectedInstance.name);
                                }
                            }
                        }
                    }

                    Rectangle {
                        property bool isGameBusy: (root.backend && root.backend.isGameRunning) || root.isLaunching
                        width: isGameBusy ? 168 : 118; height: 40; radius: 8
                        color: isGameBusy
                               ? root.panelBg
                               : (instDetailPlayMouse.containsMouse ? Qt.lighter(root.accentColor, 1.12) : root.accentColor)
                        border.color: isGameBusy ? root.borderColor : "transparent"
                        border.width: isGameBusy ? 1 : 0
                        opacity: isGameBusy ? 0.65 : 1.0

                        Text {
                            anchors.centerIn: parent
                            text: parent.isGameBusy ? "Игра уже запущена" : "▶  Играть"
                            color: parent.isGameBusy ? root.subTextColor : "#FFFFFF"
                            font.bold: true
                            font.pixelSize: parent.isGameBusy ? 12 : 14
                        }

                        MouseArea {
                            id: instDetailPlayMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: !parent.isGameBusy
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ForbiddenCursor
                            onClicked: {
                                if (parent.isGameBusy) return;
                                if (root.backend && !root.backend.isLoggedIn) {
                                    root.playErrorSound();
                                    root.loginErrorMessage = "Сначала авторизуйтесь в аккаунте!";
                                    loginModalDim.visible = true;
                                    return;
                                }
                                if (root.backend && root.selectedInstance) {
                                    root.isLaunching = true;
                                    root.backend.launchGame(root.selectedInstance.name);
                                }
                            }
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Rectangle {
                    height: 36; radius: 8
                    implicitWidth: modsTabRow.implicitWidth + 24
                    color: root.instanceSubTab === "Mods" ? root.accentColor : root.cardBg
                    border.color: root.borderColor; border.width: 1

                    Row {
                        id: modsTabRow
                        anchors.centerIn: parent
                        spacing: 8

                        Text {
                            text: "🧩 Моды"
                            color: root.instanceSubTab === "Mods" ? "#FFFFFF" : root.textColor
                            font.pixelSize: 13
                            font.bold: root.instanceSubTab === "Mods"
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        Rectangle {
                            width: 20; height: 20; radius: 10
                            color: root.instanceSubTab === "Mods" ? "#FFFFFF" : root.innerInputBg
                            anchors.verticalCenter: parent.verticalCenter

                            Text {
                                anchors.centerIn: parent
                                text: root.instanceSubTab === "Mods" ? root.currentContentList.length : "0"
                                color: root.instanceSubTab === "Mods" ? root.accentColor : root.subTextColor
                                font.pixelSize: 11
                                font.bold: true
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.instanceSubTab = "Mods";
                            root.reloadContentList();
                        }
                    }
                }

                Rectangle {
                    height: 36; radius: 8
                    implicitWidth: rpTabTxt.implicitWidth + 24
                    color: root.instanceSubTab === "ResourcePacks" ? root.accentColor : root.cardBg
                    border.color: root.borderColor; border.width: 1

                    Text {
                        id: rpTabTxt
                        anchors.centerIn: parent
                        text: "🎨 Ресурс-паки"
                        color: root.instanceSubTab === "ResourcePacks" ? "#FFFFFF" : root.textColor
                        font.pixelSize: 13; font.bold: root.instanceSubTab === "ResourcePacks"
                    }

                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.instanceSubTab = "ResourcePacks";
                            root.reloadContentList();
                        }
                    }
                }

                Rectangle {
                    height: 36; radius: 8
                    implicitWidth: mrTabTxt.implicitWidth + 24
                    color: root.instanceSubTab === "Modrinth" ? root.accentColor : root.cardBg
                    border.color: root.borderColor; border.width: 1

                    Text {
                        id: mrTabTxt
                        anchors.centerIn: parent
                        text: "🌐 Каталог Modrinth"
                        color: root.instanceSubTab === "Modrinth" ? "#FFFFFF" : root.textColor
                        font.pixelSize: 13; font.bold: root.instanceSubTab === "Modrinth"
                    }

                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.instanceSubTab = "Modrinth";
                            root.reloadContentList();
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                TextField {
                    id: fileSearchInput
                    width: 260; height: 36
                    placeholderText: root.instanceSubTab === "Modrinth" ? "Поиск на Modrinth..." : "Поиск файлов..."
                    placeholderTextColor: root.subTextColor
                    color: root.textColor
                    font.pixelSize: 13
                    leftPadding: 32
                    background: Rectangle {
                        radius: 8
                        color: root.innerInputBg
                        border.color: fileSearchInput.activeFocus ? root.accentColor : root.borderColor
                        border.width: 1
                    }
                    Text {
                        text: "🔍"
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        color: root.subTextColor
                        font.pixelSize: 12
                    }
                    onTextChanged: {
                        root.filterSearchText = text;
                        if (root.instanceSubTab === "Modrinth" && root.backend && root.selectedInstance) {
                            root.backend.searchModrinth(
                                text,
                                root.modrinthType,
                                root.selectedInstance.version || "1.21.1",
                                root.selectedInstance.loader || "NeoForge"
                            );
                        }
                    }
                }
            }

            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 8
                visible: root.instanceSubTab !== "Modrinth"
                model: root.filteredLocalItems()

                delegate: Rectangle {
                    width: parent ? parent.width : 600
                    height: 58
                    radius: 10
                    color: root.cardBg
                    border.color: root.borderColor
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        Text {
                            text: "⚙"
                            color: root.subTextColor
                            font.pixelSize: 18
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Text {
                                text: modelData.title || modelData.fileName || ""
                                color: root.textColor
                                font.bold: true
                                font.pixelSize: 14
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            Text {
                                text: modelData.fileName || ""
                                color: root.subTextColor
                                font.pixelSize: 11
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        Text {
                            text: modelData.sizeText || ""
                            color: root.subTextColor
                            font.pixelSize: 12
                        }

                        SkSwitch {
                            checked: modelData.enabled !== false
                            onToggled: {
                                if (!root.backend || !root.selectedInstance) return;
                                if (root.instanceSubTab === "Mods") {
                                    root.backend.toggleMod(root.selectedInstance.name, modelData.fileName, checked);
                                } else {
                                    root.backend.toggleResourcePack(root.selectedInstance.name, modelData.fileName, checked);
                                }
                                root.reloadContentList();
                            }
                        }

                        Rectangle {
                            width: 32; height: 32; radius: 6
                            color: itemDelMouse.containsMouse ? "#FF4757" : "transparent"

                            Text {
                                anchors.centerIn: parent
                                text: "🗑"
                                color: itemDelMouse.containsMouse ? "#FFFFFF" : root.subTextColor
                                font.pixelSize: 14
                            }

                            MouseArea {
                                id: itemDelMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (!root.backend || !root.selectedInstance) return;
                                    root.playDeleteSound();
                                    if (root.instanceSubTab === "Mods") {
                                        root.backend.deleteMod(root.selectedInstance.name, modelData.fileName);
                                    } else {
                                        root.backend.deleteResourcePack(root.selectedInstance.name, modelData.fileName);
                                    }
                                    root.reloadContentList();
                                }
                            }
                        }
                    }
                }
            }

            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 8
                visible: root.instanceSubTab === "Modrinth"
                model: (root.backend && root.backend.modrinthResults) ? root.backend.modrinthResults : []

                delegate: Rectangle {
                    width: parent ? parent.width : 600
                    height: 68
                    radius: 10
                    color: root.cardBg
                    border.color: root.borderColor
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3

                            Text {
                                text: modelData.title || ""
                                color: root.textColor
                                font.bold: true
                                font.pixelSize: 14
                            }

                            Text {
                                text: modelData.description || ""
                                color: root.subTextColor
                                font.pixelSize: 12
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        Rectangle {
                            width: 110; height: 34; radius: 8
                            color: root.accentColor

                            Text {
                                anchors.centerIn: parent
                                text: "Установить"
                                color: "#FFFFFF"
                                font.bold: true
                                font.pixelSize: 12
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (!root.backend || !root.selectedInstance) return;
                                    root.backend.installModrinthProject(
                                        root.selectedInstance.name,
                                        modelData.project_id || "",
                                        root.modrinthType,
                                        root.selectedInstance.version || "1.21.1",
                                        root.selectedInstance.loader || "NeoForge"
                                    );
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Окно ошибки запуска / краша игры
    Rectangle {
        id: crashModalDim
        anchors.fill: parent
        color: "#B8000000"
        visible: root.showCrashModal
        z: 130

        MouseArea { anchors.fill: parent }

        Rectangle {
            width: Math.min(640, root.width - 60)
            height: Math.min(460, root.height - 60)
            radius: 14
            color: root.panelBg
            border.color: "#FF4757"
            border.width: 1
            anchors.centerIn: parent

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 22
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        text: "⚠ Ошибка запуска / работы игры"
                        color: "#FF6B81"
                        font.pixelSize: 18
                        font.bold: true
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        text: "Код: " + root.lastCrashExitCode
                        color: root.subTextColor
                        font.pixelSize: 13
                    }
                }

                // Переключатель вкладок: понятная причина / полный лог
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        height: 32
                        width: tabExplainText.implicitWidth + 24
                        radius: 8
                        color: root.crashModalTab === 0 ? root.accentColor : root.innerInputBg
                        border.color: root.crashModalTab === 0 ? root.accentColor : root.borderColor
                        border.width: 1
                        Text {
                            id: tabExplainText
                            anchors.centerIn: parent
                            text: "Причина ошибки"
                            color: root.crashModalTab === 0 ? "#FFFFFF" : root.textColor
                            font.pixelSize: 12
                            font.bold: root.crashModalTab === 0
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.crashModalTab = 0
                        }
                    }

                    Rectangle {
                        height: 32
                        width: tabLogText.implicitWidth + 24
                        radius: 8
                        color: root.crashModalTab === 1 ? root.accentColor : root.innerInputBg
                        border.color: root.crashModalTab === 1 ? root.accentColor : root.borderColor
                        border.width: 1
                        Text {
                            id: tabLogText
                            anchors.centerIn: parent
                            text: "Полный лог"
                            color: root.crashModalTab === 1 ? "#FFFFFF" : root.textColor
                            font.pixelSize: 12
                            font.bold: root.crashModalTab === 1
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.crashModalTab = 1
                        }
                    }

                    Item { Layout.fillWidth: true }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 8
                    color: root.innerInputBg
                    border.color: root.borderColor
                    border.width: 1

                    ScrollView {
                        anchors.fill: parent
                        anchors.margins: 10
                        clip: true

                        TextArea {
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextArea.Wrap
                            text: root.crashModalTab === 0 ? root.lastCrashExplanationText : root.lastCrashLogText
                            color: root.textColor
                            font.family: root.crashModalTab === 0 ? "" : "Consolas"
                            font.pixelSize: root.crashModalTab === 0 ? 13 : 12
                            background: null
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Text {
                        visible: root.crashCopyStatusText !== ""
                        text: root.crashCopyStatusText
                        color: root.crashCopyStatusOk ? "#2ECC71" : "#FF6B81"
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Item {
                        visible: root.crashCopyStatusText === ""
                        Layout.fillWidth: true
                    }

                    Rectangle {
                        height: 36
                        width: copyLogBtnText.implicitWidth + 28
                        radius: 8
                        color: copyLogMouse.containsMouse ? Qt.lighter(root.innerInputBg, 1.15) : root.innerInputBg
                        border.color: root.borderColor
                        border.width: 1
                        Text {
                            id: copyLogBtnText
                            anchors.centerIn: parent
                            text: "Скопировать весь лог"
                            color: root.textColor
                            font.bold: true
                            font.pixelSize: 13
                        }
                        MouseArea {
                            id: copyLogMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (root.backend) {
                                    var res = root.backend.copyFullCrashLog();
                                    root.crashCopyStatusOk = !!res.ok;
                                    root.crashCopyStatusText = res.message ? res.message : "";
                                }
                            }
                        }
                    }

                    Rectangle {
                        width: 110; height: 36; radius: 8
                        color: closeCrashMouse.containsMouse ? Qt.lighter(root.accentColor, 1.1) : root.accentColor
                        Text {
                            anchors.centerIn: parent
                            text: "Закрыть"
                            color: "#FFFFFF"
                            font.bold: true
                            font.pixelSize: 13
                        }
                        MouseArea {
                            id: closeCrashMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.showCrashModal = false
                        }
                    }
                }
            }
        }
    }

    // Полноэкранный просмотр изображений из новостей
    Rectangle {
        anchors.fill: parent
        color: "#D9000000"
        visible: root.previewImageUrl !== ""
        z: 120

        Image {
            anchors.fill: parent
            anchors.margins: 40
            source: root.previewImageUrl
            fillMode: Image.PreserveAspectFit
        }

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: root.previewImageUrl = ""
        }
    }

    // --- СВЯЗЬ С БЭКЕНДОМ И ОКНО ОШИБКИ ИМПОРТА ---
    Connections {
        target: root.backend
        enabled: root.backend !== null

        function onImportErrorOccurred(errorMessage) {
            root.playErrorSound();
            errorDialogText.text = errorMessage;
            errorPopup.open();
        }

        function onImportStatusTextChanged() {
            if (root.backend && !root.backend.isImporting && root.backend.importStatusText.indexOf("успешно") !== -1) {
                root.playImportSound();
            }
        }

        function onLoginSuccess() {
            root.isLoggingIn = false;
            root.loginErrorMessage = "";
            loginModalDim.visible = false;
        }

        function onLoginFailed(reason) {
            root.isLoggingIn = false;
            root.playErrorSound();
            root.loginErrorMessage = reason;
        }

        function onSkinAuthRequired(userName) {
            root.showProfilePopup = false;
            loginUserInput.text = userName;
            loginPassInput.text = "";
            root.loginErrorMessage = "Подтвердите пароль аккаунта для изменения скина или плаща";
            loginModalDim.visible = true;
        }

        function onGameStarted() {
            root.isLaunching = false;
        }

        function onGameFinished() {
            root.isLaunching = false;
        }

        function onGameCrash(exitCode, errorLog) {
            root.isLaunching = false;
            root.playErrorSound();
            root.lastCrashExitCode = exitCode;
            root.crashModalTab = 0;
            root.crashCopyStatusText = "";
            root.lastCrashExplanationText = root.backend ? root.backend.analyzeCrashError(exitCode, errorLog) : errorLog;
            var viewLog = root.backend ? root.backend.getFullCrashLogForView() : "";
            root.lastCrashLogText = (viewLog && viewLog.length > 0) ? viewLog : errorLog;
            root.showCrashModal = true;
        }

        function onAiResponseReceived(reply, actionType, actionParam) {
            if (actionType === "theme" && actionParam !== "" && root.backend) {
                root.backend.setThemeMode(actionParam);
            } else if (actionType === "accent" && actionParam !== "" && root.backend) {
                root.backend.setAccentColor(actionParam);
            }

            aiChatModel.append({
                sender: "assistant",
                message: reply,
                hasAction: actionType !== "",
                actionType: actionType,
                actionParam: actionParam,
                actionDone: true,
                actionLabel: ""
            });
        }
    }

    Popup {
        id: errorPopup
        width: 450
        height: 220
        anchors.centerIn: parent
        modal: true
        focus: true
        background: Rectangle {
            color: "#1e1e1e"
            border.color: root.accentColor
            border.width: 2
            radius: 8
        }

        contentItem: Column {
            spacing: 15
            padding: 20

            Text {
                text: "Ошибка импорта модпака"
                color: "#ff5555"
                font.bold: true
                font.pixelSize: 18
            }

            Text {
                id: errorDialogText
                color: "#ffffff"
                wrapMode: Text.WordWrap
                width: parent.width - 40
                font.pixelSize: 14
            }

            Button {
                text: "Закрыть"
                onClicked: errorPopup.close()
            }
        }
    }
}
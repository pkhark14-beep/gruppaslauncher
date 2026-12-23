import QtQuick

Item {
    id: viewRoot
    property string skinSource: ""
    property string capeSource: ""
    property bool slimModel: false
    property bool animate: true
    property color glowColor: "#6827B0"

    property real yaw: -0.46
    property real pitch: 0.20
    property real walkPhase: 0.0
    property bool dragging: false
    property string _loadedSkin: ""
    property string _loadedCape: ""

    onSkinSourceChanged: syncImages()
    onCapeSourceChanged: syncImages()
    onSlimModelChanged: canvas3d.requestPaint()

    function syncImages() {
        if (skinSource !== "" && skinSource !== _loadedSkin) {
            if (canvas3d.isImageLoaded(skinSource)) {
                _loadedSkin = skinSource;
                skinSharp.requestPaint();
            } else {
                canvas3d.loadImage(skinSource);
                skinSharp.loadImage(skinSource);
            }
        }
        if (capeSource !== "" && capeSource !== _loadedCape) {
            if (canvas3d.isImageLoaded(capeSource)) {
                _loadedCape = capeSource;
                capeSharp.requestPaint();
            } else {
                canvas3d.loadImage(capeSource);
                capeSharp.loadImage(capeSource);
            }
        } else if (capeSource === "") {
            _loadedCape = "";
            canvas3d.requestPaint();
        }
    }

    function resetPose() {
        yaw = -0.46;
        pitch = 0.20;
        canvas3d.requestPaint();
    }

    // Мягкое фоновое свечение за персонажем
    Rectangle {
        width: Math.min(parent.width, parent.height) * 0.85
        height: width
        radius: width / 2
        anchors.centerIn: parent
        color: "transparent"
        opacity: 0.24
        gradient: Gradient {
            GradientStop { position: 0.0; color: viewRoot.glowColor }
            GradientStop { position: 1.0; color: "transparent" }
        }
    }

    // Оффскрин-буфер 8x для идеально чётких пикселей без размытия при наклоне граней
    Canvas {
        id: skinSharp
        width: 512
        height: 512
        visible: false
        property bool ready: false
        onImageLoaded: {
            ready = false;
            requestPaint();
        }
        onPaint: {
            if (viewRoot.skinSource === "" || !isImageLoaded(viewRoot.skinSource)) return;
            var sw = skinProbe.implicitWidth > 0 ? skinProbe.implicitWidth : 64;
            var sh = skinProbe.implicitHeight > 0 ? skinProbe.implicitHeight : 64;
            var ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            ctx.imageSmoothingEnabled = false;
            ctx.drawImage(viewRoot.skinSource, 0, 0, sw, sh, 0, 0, 512, 512);
            ready = true;
            canvas3d.requestPaint();
        }
    }

    Canvas {
        id: capeSharp
        width: 512
        height: 256
        visible: false
        property bool ready: false
        onImageLoaded: {
            ready = false;
            requestPaint();
        }
        onPaint: {
            if (viewRoot.capeSource === "" || !isImageLoaded(viewRoot.capeSource)) return;
            var cw = capeProbe.implicitWidth > 0 ? capeProbe.implicitWidth : 64;
            var ch = capeProbe.implicitHeight > 0 ? capeProbe.implicitHeight : 32;
            var ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            ctx.imageSmoothingEnabled = false;
            ctx.drawImage(viewRoot.capeSource, 0, 0, cw, ch, 0, 0, 512, 256);
            ready = true;
            canvas3d.requestPaint();
        }
    }

    Canvas {
        id: canvas3d
        anchors.fill: parent
        antialiasing: false

        Component.onCompleted: viewRoot.syncImages()

        onImageLoaded: {
            if (viewRoot.skinSource !== "" && canvas3d.isImageLoaded(viewRoot.skinSource)) {
                viewRoot._loadedSkin = viewRoot.skinSource;
                skinSharp.requestPaint();
            }
            if (viewRoot.capeSource !== "" && canvas3d.isImageLoaded(viewRoot.capeSource)) {
                viewRoot._loadedCape = viewRoot.capeSource;
                capeSharp.requestPaint();
            }
            requestPaint();
        }

        onPaint: {
            var ctx = getContext("2d");
            var W = width;
            var H = height;
            if (W <= 2 || H <= 2) return;

            ctx.clearRect(0, 0, W, H);
            ctx.imageSmoothingEnabled = false;

            var skinReady = (viewRoot.skinSource !== "" && isImageLoaded(viewRoot.skinSource));
            if (!skinReady) return;

            var skinW = (skinProbe.status === Image.Ready && skinProbe.implicitWidth > 0) ? skinProbe.implicitWidth : 64;
            var skinH = (skinProbe.status === Image.Ready && skinProbe.implicitHeight > 0) ? skinProbe.implicitHeight : 64;
            var isModern = (skinH >= skinW);

            // Текстура либо из 8x-буфера (512x512 -> 8px на тексель), либо исходник
            var useSharpSkin = skinSharp.ready;
            var skinTex = useSharpSkin ? skinSharp : viewRoot.skinSource;
            var sx = useSharpSkin ? (512.0 / 64.0) : (skinW / 64.0);
            var sy = useSharpSkin ? (isModern ? (512.0 / 64.0) : (512.0 / 32.0)) : (isModern ? (skinH / 64.0) : (skinH / 32.0));

            var capeReady = (viewRoot.capeSource !== "" && isImageLoaded(viewRoot.capeSource) && capeProbe.status === Image.Ready && capeProbe.implicitWidth > 0);
            var useSharpCape = capeReady && capeSharp.ready;
            var capeTex = useSharpCape ? capeSharp : viewRoot.capeSource;
            var csX = useSharpCape ? (512.0 / 64.0) : (capeReady ? (capeProbe.implicitWidth / 64.0) : 1.0);
            var csY = useSharpCape ? (256.0 / 32.0) : (capeReady ? (capeProbe.implicitHeight / 32.0) : 1.0);

            var scale = Math.min(W / 24.0, H / 38.0);
            var cxScreen = W * 0.5;
            var cyScreen = H * 0.50;

            // Тень под ногами
            ctx.save();
            ctx.fillStyle = "rgba(0, 0, 0, 0.36)";
            ctx.beginPath();
            ctx.ellipse(cxScreen - 6.8 * scale, cyScreen + 15.6 * scale, 13.6 * scale, 3.0 * scale);
            ctx.fill();
            ctx.restore();

            var armW = viewRoot.slimModel ? 3 : 4;
            var swing = viewRoot.animate ? Math.sin(viewRoot.walkPhase) * 0.34 : 0.0;
            var breathe = viewRoot.animate ? Math.sin(viewRoot.walkPhase * 0.5) * 0.14 : 0.0;

            var cyYaw = Math.cos(viewRoot.yaw);
            var syYaw = Math.sin(viewRoot.yaw);
            var cpPitch = Math.cos(viewRoot.pitch);
            var spPitch = Math.sin(viewRoot.pitch);

            function xformPt(lx, ly, lz, pivot, rotX, center) {
                var x0 = lx;
                var y0 = ly;
                var z0 = lz;
                if (rotX !== 0.0) {
                    var c = Math.cos(rotX);
                    var s = Math.sin(rotX);
                    var ry = y0 - pivot[1];
                    var rz = z0 - pivot[2];
                    y0 = pivot[1] + ry * c - rz * s;
                    z0 = pivot[2] + ry * s + rz * c;
                }
                var wx = center[0] + x0;
                var wy = center[1] + y0 + breathe;
                var wz = center[2] + z0;

                var x1 = wx * cyYaw + wz * syYaw;
                var z1 = -wx * syYaw + wz * cyYaw;
                var y2 = wy * cpPitch - z1 * spPitch;
                var z2 = wy * spPitch + z1 * cpPitch;
                return {
                    x: cxScreen + x1 * scale,
                    y: cyScreen - y2 * scale,
                    z: z2
                };
            }

            var faces = [];

            function pushBox(bw, bh, bd, uw, uh, ud, center, pivot, rotX, imgObj, u, v, us, vs, isCape, zBias, flipSides) {
                var hx = bw * 0.5;
                var hy = bh * 0.5;
                var hz = bd * 0.5;

                // Целочисленные UV-координаты в сетке 64x64 (или 64x32)
                var uvFront  = [u + ud,           v + ud, uw, uh];
                var uvBack   = [u + ud + uw + ud, v + ud, uw, uh];
                var uvRight  = [u,                v + ud, ud, uh];
                var uvLeft   = [u + ud + uw,      v + ud, ud, uh];
                var uvTop    = [u + ud,           v,      uw, ud];
                var uvBottom = [u + ud + uw,      v,      uw, ud];

                if (isCape) {
                    uvBack   = [u + ud,           v + ud, uw, uh];
                    uvFront  = [u + ud + uw + ud, v + ud, uw, uh];
                }

                var defs = [
                    { p0: [-hx,  hy,  hz], pU: [ hx,  hy,  hz], pV: [-hx, -hy,  hz], uv: uvFront,  shade: 0.98 },
                    { p0: [ hx,  hy, -hz], pU: [-hx,  hy, -hz], pV: [ hx, -hy, -hz], uv: uvBack,   shade: 0.80 },
                    { p0: [-hx,  hy, -hz], pU: [-hx,  hy,  hz], pV: [-hx, -hy, -hz], uv: flipSides ? uvLeft : uvRight, shade: 0.84 },
                    { p0: [ hx,  hy,  hz], pU: [ hx,  hy, -hz], pV: [ hx, -hy,  hz], uv: flipSides ? uvRight : uvLeft, shade: 0.88 },
                    { p0: [-hx,  hy, -hz], pU: [ hx,  hy, -hz], pV: [-hx,  hy,  hz], uv: uvTop,    shade: 1.00 },
                    { p0: [-hx, -hy,  hz], pU: [ hx, -hy,  hz], pV: [-hx, -hy, -hz], uv: uvBottom, shade: 0.66 }
                ];

                for (var i = 0; i < defs.length; ++i) {
                    var df = defs[i];
                    var s0 = xformPt(df.p0[0], df.p0[1], df.p0[2], pivot, rotX, center);
                    var sU = xformPt(df.pU[0], df.pU[1], df.pU[2], pivot, rotX, center);
                    var sV = xformPt(df.pV[0], df.pV[1], df.pV[2], pivot, rotX, center);

                    var cross = (sU.x - s0.x) * (sV.y - s0.y) - (sU.y - s0.y) * (sV.x - s0.x);
                    if (cross <= 0.001) continue;

                    var sOppZ = sU.z + sV.z - s0.z;
                    var avgZ = (s0.z + sU.z + sV.z + sOppZ) * 0.25 + zBias;

                    faces.push({
                        img: imgObj,
                        s0: s0, sU: sU, sV: sV,
                        sx: df.uv[0] * us,
                        sy: df.uv[1] * vs,
                        sw: df.uv[2] * us,
                        sh: df.uv[3] * vs,
                        z: avgZ,
                        shade: df.shade,
                        flipX: flipSides === true && (i === 0 || i === 1 || i === 4 || i === 5)
                    });
                }
            }

            // Голова + Шлем (2й слой)
            pushBox(8, 8, 8,     8, 8, 8, [0, 12, 0], [0, -4, 0], 0, skinTex, 0, 0, sx, sy, false, 0.0, false);
            pushBox(8.8, 8.8, 8.8, 8, 8, 8, [0, 12, 0], [0, -4, 0], 0, skinTex, 32, 0, sx, sy, false, 0.12, false);

            // Торс + Куртка
            pushBox(8, 12, 4,    8, 12, 4, [0, 2, 0], [0, 0, 0], 0, skinTex, 16, 16, sx, sy, false, 0.0, false);
            if (isModern) {
                pushBox(8.5, 12.5, 4.5, 8, 12, 4, [0, 2, 0], [0, 0, 0], 0, skinTex, 16, 32, sx, sy, false, 0.12, false);
            }

            // Правая рука (-X)
            var rArmX = -(4.0 + armW * 0.5);
            pushBox(armW, 12, 4, armW, 12, 4, [rArmX, 2, 0], [0, 4, 0], -swing, skinTex, 40, 16, sx, sy, false, 0.0, false);
            if (isModern) {
                pushBox(armW + 0.5, 12.5, 4.5, armW, 12, 4, [rArmX, 2, 0], [0, 4, 0], -swing, skinTex, 40, 32, sx, sy, false, 0.12, false);
            }

            // Левая рука (+X)
            var lArmX = 4.0 + armW * 0.5;
            if (isModern) {
                pushBox(armW, 12, 4, armW, 12, 4, [lArmX, 2, 0], [0, 4, 0], swing, skinTex, 32, 48, sx, sy, false, 0.0, false);
                pushBox(armW + 0.5, 12.5, 4.5, armW, 12, 4, [lArmX, 2, 0], [0, 4, 0], swing, skinTex, 48, 48, sx, sy, false, 0.12, false);
            } else {
                pushBox(armW, 12, 4, armW, 12, 4, [lArmX, 2, 0], [0, 4, 0], swing, skinTex, 40, 16, sx, sy, false, 0.0, true);
            }

            // Правая нога (-X)
            pushBox(4, 12, 4, 4, 12, 4, [-2, -10, 0], [0, 6, 0], swing * 0.9, skinTex, 0, 16, sx, sy, false, 0.0, false);
            if (isModern) {
                pushBox(4.5, 12.5, 4.5, 4, 12, 4, [-2, -10, 0], [0, 6, 0], swing * 0.9, skinTex, 0, 32, sx, sy, false, 0.12, false);
            }

            // Левая нога (+X)
            if (isModern) {
                pushBox(4, 12, 4, 4, 12, 4, [2, -10, 0], [0, 6, 0], -swing * 0.9, skinTex, 16, 48, sx, sy, false, 0.0, false);
                pushBox(4.5, 12.5, 4.5, 4, 12, 4, [2, -10, 0], [0, 6, 0], -swing * 0.9, skinTex, 0, 48, sx, sy, false, 0.12, false);
            } else {
                pushBox(4, 12, 4, 4, 12, 4, [2, -10, 0], [0, 6, 0], -swing * 0.9, skinTex, 0, 16, sx, sy, false, 0.0, true);
            }

            // 3D Плащ
            if (capeReady) {
                var capeTilt = 0.16 + Math.abs(swing) * 0.18;
                pushBox(10, 16, 1, 10, 16, 1, [0, 0, -2.5], [0, 7.5, 0.5], capeTilt, capeTex, 0, 0, csX, csY, true, 0.04, false);
            }

            faces.sort(function(a, b) { return a.z - b.z; });

            for (var k = 0; k < faces.length; ++k) {
                var fc = faces[k];
                var tw = fc.sw;
                var th = fc.sh;
                if (tw <= 0 || th <= 0) continue;

                ctx.save();
                ctx.imageSmoothingEnabled = false;
                var a = (fc.sU.x - fc.s0.x) / tw;
                var b = (fc.sU.y - fc.s0.y) / tw;
                var c = (fc.sV.x - fc.s0.x) / th;
                var d = (fc.sV.y - fc.s0.y) / th;
                var e = fc.s0.x;
                var f = fc.s0.y;
                if (fc.flipX) {
                    ctx.transform(-a, -b, c, d, fc.sU.x, fc.sU.y);
                } else {
                    ctx.transform(a, b, c, d, e, f);
                }

                // Небольшой запас убирает микрощели на стыках граней
                var pad = useSharpSkin ? 0.6 : 0.12;
                ctx.drawImage(fc.img, fc.sx, fc.sy, fc.sw, fc.sh, -pad, -pad, tw + pad * 2, th + pad * 2);

                if (fc.shade < 0.99) {
                    ctx.fillStyle = "rgba(0, 0, 0, " + ((1.0 - fc.shade) * 0.36).toFixed(3) + ")";
                    ctx.fillRect(-pad, -pad, tw + pad * 2, th + pad * 2);
                }
                ctx.restore();
            }
        }
    }

    Image {
        id: skinProbe
        width: 1; height: 1
        opacity: 0
        source: viewRoot.skinSource
        asynchronous: true
        onStatusChanged: if (status === Image.Ready) { skinSharp.requestPaint(); canvas3d.requestPaint(); }
    }

    Image {
        id: capeProbe
        width: 1; height: 1
        opacity: 0
        source: viewRoot.capeSource
        asynchronous: true
        onStatusChanged: if (status === Image.Ready) { capeSharp.requestPaint(); canvas3d.requestPaint(); }
    }

    Timer {
        interval: 33
        running: viewRoot.visible && viewRoot.animate && !viewRoot.dragging && viewRoot._loadedSkin !== ""
        repeat: true
        onTriggered: {
            viewRoot.walkPhase += 0.09;
            if (!dragArea.pressed) {
                viewRoot.yaw += 0.008;
            }
            canvas3d.requestPaint();
        }
    }

    MouseArea {
        id: dragArea
        anchors.fill: parent
        cursorShape: Qt.OpenHandCursor
        property real lastX: 0
        property real lastY: 0

        onPressed: function(mouse) {
            lastX = mouse.x;
            lastY = mouse.y;
            viewRoot.dragging = true;
            cursorShape = Qt.ClosedHandCursor;
        }
        onPositionChanged: function(mouse) {
            if (!pressed) return;
            var dx = mouse.x - lastX;
            var dy = mouse.y - lastY;
            lastX = mouse.x;
            lastY = mouse.y;
            viewRoot.yaw += dx * 0.018;
            viewRoot.pitch = Math.max(-0.85, Math.min(0.85, viewRoot.pitch + dy * 0.014));
            canvas3d.requestPaint();
        }
        onReleased: {
            viewRoot.dragging = false;
            cursorShape = Qt.OpenHandCursor;
        }
        onDoubleClicked: viewRoot.resetPose()
    }
}

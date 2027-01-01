// SPDX-License-Identifier: LicenseRef-MITNC-1.1
// 玲狐 · 综合 Plasma 小组件：性能面板 + 玲狐小姐（超大号）
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.plasmoid
import org.kde.plasma.components as PC
import org.kde.plasma.plasma5support as P5Support

PlasmoidItem {
    id: root

    property var sensors: ({})
    property string mode: "--"
    property string style: "--"
    property string readError: ""
    property string writeError: ""
    property bool pending: false
    property bool assistantBusy: false
    property string assistantReply: ""
    property string assistantError: ""
    property string assistantPending: ""
    property var assistantHistory: []
    // 自有深空色板（与 qt-app/tokens.h 一致；不跟 KDE 主题走）
    Kirigami.Theme.backgroundColor: "#090B13"
    Kirigami.Theme.textColor: "#F4F5FF"
    Kirigami.Theme.highlightColor: "#FFC400"
    Kirigami.Theme.highlightedTextColor: "#15121C"
    Kirigami.Theme.negativeTextColor: "#FF879A"
    readonly property string query: "llctl state.get"

    function valid(v) { return typeof v === "number" && isFinite(v) && v >= 0; }
    function gb(v) { return valid(v) ? (v / 1073741824).toFixed(1) : "—"; }
    function pairText(u, t) { return valid(u) && valid(t) && t > 0 ? gb(u) + " / " + gb(t) + " GiB" : "—"; }
    function ratio(u, t) { return valid(u) && valid(t) && t > 0 ? Math.max(0, Math.min(1, u / t)) : 0; }
    function friendlyError(e) {
        if (!e) return "";
        if (/connect|Connection refused|No such file|timed out|not running/i.test(e)) return "服务离线：未连上 linghud";
        return e;
    }
    function reading(v, unit, digits = 1) { return valid(v) ? v.toFixed(digits) + unit : "—"; }

    function freqText(v) {
        if (!valid(v)) return "—";
        return v >= 1000 ? (v / 1000).toFixed(2) + " GHz" : v.toFixed(0) + " MHz";
    }
    function signed(v) { return typeof v === "number" && isFinite(v); }
    function elecRows() {
        const s = sensors || {};
        const rows = [];
        function add(name, v, a) {
            if (valid(v) || signed(a)) rows.push({
                name: name,
                volt: valid(v) ? v.toFixed(2) + " V" : "—",
                amp: signed(a) ? a.toFixed(2) + " A" : "—"
            });
        }
        add("GPU", s.gpu_voltage_v, s.gpu_current_a);
        add("CPU", s.cpu_voltage_v, s.cpu_current_a);
        add("电池", s.battery_voltage_v, s.battery_current_a);
        return rows;
    }
    function elecHas() { return elecRows().length > 0; }
    function elecText() {
        return elecRows().map(function (r) { return r.name + " " + r.volt + " · " + r.amp; }).join("　　");
    }
    function memHasGtt() {
        const s = sensors || {};
        return valid(s.mem_used_bytes) && s.mem_used_bytes > 0 && valid(s.gtt_used_bytes) && s.gtt_used_bytes > 0;
    }
    function capText(v) {
        if (!valid(v)) return "—";
        if (v === 0) return "0.0 GiB";
        if (v < 1048576) return "<1 MiB";
        if (v < 1073741824) return Math.round(v / 1048576) + " MiB";
        return (v / 1073741824).toFixed(1) + " GiB";
    }
    function zramOff() {
        const s = sensors || {};
        if (s.zram_enabled === false) return true;
        if (s.zram_enabled === true && s.zram_total_bytes === 0 && !(s.zram_orig_bytes > 0)) return true;
        return false;
    }
    function zramOn() { return sensors && sensors.zram_enabled === true && !zramOff(); }
    function zramInMem() {
        const s = sensors || {};
        return zramOn() && valid(s.zram_mem_bytes) && s.zram_mem_bytes > 0
            && valid(s.mem_used_bytes) && s.mem_used_bytes > 0;
    }
    function zramUnknown() {
        return sensors && sensors.cpu_temp_c !== undefined && typeof sensors.zram_enabled !== "boolean";
    }
    function zramHasBar() {
        const s = sensors || {};
        return zramOn() && valid(s.zram_total_bytes) && s.zram_total_bytes > 0 && valid(s.zram_orig_bytes);
    }
    function zramPairText() {
        const s = sensors || {};
        if (valid(s.zram_total_bytes) && s.zram_total_bytes > 0 && valid(s.zram_orig_bytes))
            return capText(s.zram_orig_bytes) + " / " + capText(s.zram_total_bytes);
        return valid(s.zram_orig_bytes) ? capText(s.zram_orig_bytes) : "—";
    }
    function zramRatioText() {
        const s = sensors || {};
        return (valid(s.zram_orig_bytes) && valid(s.zram_compr_bytes) && s.zram_compr_bytes > 0)
            ? (s.zram_orig_bytes / s.zram_compr_bytes).toFixed(1) + "×" : "—";
    }
    function zramDetailText() {
        const s = sensors || {};
        return "实际占用 " + capText(s.zram_mem_bytes) + "　压缩比 " + zramRatioText();
    }


    P5Support.DataSource {
        id: exec
        engine: "executable"
        connectedSources: []
        onNewData: function (source, data) {
            disconnectSource(source);
            if (source.indexOf("v1/chat/completions") >= 0) {
                root.assistantBusy = false;
                let reply = "";
                let aerr = "";
                try {
                    const aj = JSON.parse(data.stdout || "{}");
                    reply = (((aj.choices || [])[0] || {}).message || {}).content || "";
                    reply = reply.replace(/<think>[\s\S]*?<\/think>\s*/g, "").trim();
                    if (!reply) {
                        reply = ((((aj.choices || [])[0] || {}).message || {}).reasoning_content || "")
                            .replace(/<think>[\s\S]*?<\/think>\s*/g, "").trim();
                    }
                    if (!reply) aerr = ((aj.error || {}).message) || data.stderr || "未收到回复";
                } catch (e) {
                    aerr = "无法解析回复";
                }
                root.assistantReply = reply;
                root.assistantError = aerr;
                if (reply) {
                    root.assistantHistory = root.assistantHistory.concat([
                        { role: "user", content: root.assistantPending },
                        { role: "assistant", content: reply }
                    ]).slice(-8);
                }
                root.assistantPending = "";
                return;
            }
            const read = source === root.query;
            let error = "";
            try {
                const r = JSON.parse(data.stdout || "{}");
                if (!r.ok || !r.result || (read && !r.result.sensors)) {
                    error = r.error || data.stderr || "未收到有效响应";
                } else if (read) {
                    root.sensors = r.result.sensors;
                    root.mode = r.result.mode;
                    root.style = r.result.style;
                }
            } catch (e) {
                error = "无法解析响应";
            }
            if (read) {
                root.readError = friendlyError(error);
                if (error) {
                    root.sensors = ({});
                    root.mode = root.style = "--";
                }
            } else {
                root.pending = false;
                root.writeError = friendlyError(error);
                exec.run(root.query);
            }
        }
        function run(cmd) { connectSource(cmd); }
    }

    function askAssistant(text) {
        const t = (text || "").trim();
        if (!t || root.assistantBusy) return;
        const sys = "你是「玲狐小姐」，开源项目 Linghu（玲狐）的本地 AI 助手（社区项目，非玲珑官方）。用简洁可靠的中文回答；不确定就说不确定。";
        const payload = JSON.stringify({
            model: "linghu-assistant",
            messages: [{ role: "system", content: sys }].concat(root.assistantHistory).concat([{ role: "user", content: t }]),
            temperature: 0.7, max_tokens: 384, stream: false
        }).replace(/'/g, "'\\''");
        root.assistantBusy = true;
        root.assistantPending = t;
        root.assistantReply = "";
        root.assistantError = "";
        exec.run("curl -sS -m 120 -H 'Content-Type: application/json' -d '" + payload + "' http://127.0.0.1:8080/v1/chat/completions");
    }

    Timer {
        interval: 2000
        running: true
        repeat: true
        triggeredOnStart: true
        onTriggered: exec.run(root.query)
    }

    toolTipMainText: "玲狐"
    toolTipSubText: readError || ("CPU " + reading(sensors.cpu_temp_c, " ℃") + " · GPU " + reading(sensors.gpu_temp_c, " ℃"))
    compactRepresentation: PC.Label {
        text: root.reading(root.sensors.cpu_temp_c, "°C", 0)
        font.bold: true
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        Accessible.name: root.toolTipSubText
        MouseArea {
            anchors.fill: parent
            onClicked: root.expanded = !root.expanded
        }
    }

    component LoadTile: Rectangle {
        id: tile
        required property string title
        required property var load
        required property var temperature
        required property var frequency
        Layout.fillWidth: true
        implicitHeight: content.implicitHeight + 2 * Kirigami.Units.largeSpacing
        radius: Kirigami.Units.smallSpacing * 2
        color: "#1C2235"
        ColumnLayout {
            id: content
            anchors.fill: parent
            anchors.margins: Kirigami.Units.largeSpacing
            spacing: Kirigami.Units.smallSpacing
            RowLayout {
                Layout.fillWidth: true
                PC.Label { text: tile.title; font.bold: true; Layout.fillWidth: true }
                PC.Label { text: root.reading(tile.load, "%", 0) }
            }
            Kirigami.Heading { level: 2; text: root.reading(tile.temperature, " °C", 0) }
            PC.Label { text: root.freqText(tile.frequency); opacity: 0.85 }
            PC.ProgressBar {
                Layout.fillWidth: true
                Layout.preferredHeight: 4
                Accessible.name: tile.title + " 利用率"
                to: 100
                value: root.valid(tile.load) ? tile.load : 0
                enabled: root.valid(tile.load)
            }
        }
    }

    component Choices: RowLayout {
        id: row
        required property string field
        required property var options
        Layout.fillWidth: true
        enabled: !root.pending && !root.readError && root.mode !== "--"
        Repeater {
            model: row.options
            PC.Button {
                required property var modelData
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: modelData.label
                checked: root[row.field] === modelData.key
                onClicked: {
                    root.pending = true;
                    const params = {};
                    params[row.field] = modelData.key;
                    exec.run("llctl " + row.field + ".set '" + JSON.stringify(params) + "'");
                }
            }
        }
    }

    fullRepresentation: RowLayout {
        Layout.minimumWidth: 34 * Kirigami.Units.gridUnit
        Layout.minimumHeight: implicitHeight
        spacing: Kirigami.Units.largeSpacing
        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: Kirigami.Units.largeSpacing
            RowLayout {
                Layout.fillWidth: true
                Kirigami.Heading { level: 2; text: "主机性能"; Layout.fillWidth: true }
                PC.Button {
                    text: "电气详情 " + (elecPanel.visible ? "▴" : "▾")
                    visible: root.elecHas()
                    flat: true
                    onClicked: elecPanel.visible = !elecPanel.visible
                }
            }
            RowLayout {
                Layout.fillWidth: true
                LoadTile { title: "CPU"; load: root.sensors.cpu_usage_pct; temperature: root.sensors.cpu_temp_c; frequency: root.sensors.cpu_freq_mhz }
                LoadTile { title: "GPU"; load: root.sensors.gpu_usage_pct; temperature: root.sensors.gpu_temp_c; frequency: root.sensors.gpu_freq_mhz }
            }
            RowLayout {
                PC.Label { text: "功耗 · CPU 封装  " + root.reading(root.sensors.cpu_power_w, " W"); Layout.fillWidth: true }
                PC.Label { text: "GPU  " + root.reading(root.sensors.gpu_power_w, " W") }
            }
            RowLayout {
                PC.Label { text: "风扇  " + root.reading(root.sensors.fan_rpm, " RPM", 0); Layout.fillWidth: true }
            }
            Rectangle {
                id: elecPanel
                visible: false
                Layout.fillWidth: true
                Layout.preferredHeight: elecCol.implicitHeight + 2 * Kirigami.Units.smallSpacing
                radius: Kirigami.Units.smallSpacing * 2
                color: "#1C2235"
                ColumnLayout {
                    id: elecCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: Kirigami.Units.smallSpacing
                    spacing: 2
                    Repeater {
                        model: root.elecRows()
                        RowLayout {
                            Layout.fillWidth: true
                            PC.Label { text: modelData.name; Layout.preferredWidth: 44 }
                            PC.Label { text: modelData.volt; Layout.fillWidth: true; horizontalAlignment: Text.AlignRight }
                            PC.Label { text: modelData.amp; Layout.preferredWidth: 76; horizontalAlignment: Text.AlignRight }
                        }
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                PC.Label {
                    Layout.fillWidth: true
                    text: "内存  " + root.pairText(root.sensors.mem_used_bytes, root.sensors.mem_total_bytes)
                          + (root.valid(root.sensors.gtt_used_bytes) && root.valid(root.sensors.gtt_total_bytes)
                             ? " · GTT  " + root.pairText(root.sensors.gtt_used_bytes, root.sensors.gtt_total_bytes) : "")
                }
                Rectangle {
                    Layout.fillWidth: true; Layout.preferredHeight: 10; radius: 5; color: "#2A3350"
                    Rectangle {
                        height: parent.height; radius: 5; color: "#65DFFF"
                        width: parent.width * root.ratio(root.sensors.mem_used_bytes, root.sensors.mem_total_bytes)
                    }
                    Rectangle {
                        // GTT 内嵌矮条：分母是「内存已用」（GTT 是已用内存里的那一块）
                        visible: root.memHasGtt()
                        anchors.verticalCenter: parent.verticalCenter
                        height: Math.max(2, parent.height - 4); radius: height / 2
                        color: "#B998FF"
                        width: parent.width * root.ratio(root.sensors.mem_used_bytes, root.sensors.mem_total_bytes)
                               * root.ratio(root.sensors.gtt_used_bytes, root.sensors.mem_used_bytes)
                    }
                    Rectangle {
                        // zram 压缩后的物理占用：从「内存已用」右端向左填（分母也是 mem_used）
                        visible: root.zramInMem()
                        x: Math.max(0, parent.width * root.ratio(root.sensors.mem_used_bytes, root.sensors.mem_total_bytes) - width)
                        width: parent.width * root.ratio(root.sensors.mem_used_bytes, root.sensors.mem_total_bytes)
                               * root.ratio(root.sensors.zram_mem_bytes, root.sensors.mem_used_bytes)
                        height: parent.height; radius: 5; color: "#65E2AD"
                    }
                }
            }
            ColumnLayout {
                visible: root.zramOn()
                Layout.fillWidth: true
                spacing: 2
                PC.Label {
                    Layout.fillWidth: true
                    text: "zram · 原始  " + root.zramPairText()
                }
                Rectangle {
                    visible: root.zramHasBar()
                    Layout.fillWidth: true; Layout.preferredHeight: 8; radius: 4; color: "#2A3350"
                    Rectangle {
                        height: parent.height; radius: 4; color: "#65E2AD"
                        width: parent.width * root.ratio(root.sensors.zram_orig_bytes, root.sensors.zram_total_bytes)
                    }
                }
                PC.Label {
                    Layout.fillWidth: true
                    opacity: 0.85
                    text: root.zramDetailText()
                }
            }
            PC.Label {
                visible: root.zramOff()
                Layout.fillWidth: true
                opacity: 0.75
                text: "未启用 zram"
            }
            PC.Label {
                visible: root.zramUnknown()
                Layout.fillWidth: true
                opacity: 0.75
                text: "zram 状态未知"
            }
            Kirigami.Heading { level: 3; text: "性能模式" }
            Choices {
                field: "mode"
                options: [{key: "system", label: "系统"}, {key: "smart", label: "智能"}, {key: "manual", label: "专家"}]
            }
            RowLayout {
                Layout.fillWidth: true
                PC.Label { text: "智能模式偏好"; Layout.fillWidth: true }
                PC.ComboBox {
                    Layout.preferredWidth: 132
                    enabled: !root.pending && !root.readError && root.mode !== "--"
                    model: ["高性能", "长续航", "低噪音"]
                    currentIndex: Math.max(0, ["performance", "battery", "quiet"].indexOf(root.style))
                    onActivated: function (index) {
                        const key = ["performance", "battery", "quiet"][index];
                        if (!key) return;
                        root.pending = true;
                        exec.run("llctl style.set '" + JSON.stringify({style: key}) + "'");
                    }
                }
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: Kirigami.Units.largeSpacing
            Kirigami.Heading { level: 3; text: "玲狐小姐" }
            RowLayout {
                Layout.fillWidth: true
                PC.TextField {
                    id: assistantInput
                    Layout.fillWidth: true
                    placeholderText: "问玲狐小姐…"
                    onAccepted: root.askAssistant(text)
                }
                PC.Button {
                    text: root.assistantBusy ? "思考中…" : "发送"
                    enabled: !root.assistantBusy
                    onClicked: root.askAssistant(assistantInput.text)
                }
                PC.Button {
                    text: "清空"
                    onClicked: { root.assistantHistory = []; root.assistantReply = ""; root.assistantError = ""; }
                }
            }
            PC.Label {
                Layout.fillWidth: true
                text: root.assistantError || root.assistantReply
                visible: text.length > 0
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: root.assistantError ? "#FF879A" : "#F4F5FF"
            }
            PC.Label {
                Layout.fillWidth: true
                text: root.readError || root.writeError
                visible: text.length > 0
                color: "#FF879A"
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            Item { Layout.fillHeight: true }
        }
    }
}

// SPDX-License-Identifier: LicenseRef-MITNC-1.1
// 玲狐小姐 Plasma 小组件：经 linghu assistant 的 OpenAI 兼容端点（127.0.0.1:8080）对话
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.plasmoid
import org.kde.plasma.components as PC
import org.kde.plasma.plasma5support as P5Support

PlasmoidItem {
    id: root
    property bool assistantBusy: false
    property string assistantReply: ""
    property string assistantError: ""
    property string assistantPending: ""
    property var assistantHistory: []
    Kirigami.Theme.backgroundColor: "#090B13"
    Kirigami.Theme.textColor: "#F4F5FF"
    Kirigami.Theme.highlightColor: "#FFC400"
    Kirigami.Theme.highlightedTextColor: "#15121C"
    Kirigami.Theme.negativeTextColor: "#FF879A"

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


    toolTipMainText: "玲狐小姐"
    toolTipSubText: root.assistantError || (root.assistantBusy ? "思考中…" : "本地 AI 助手")
    compactRepresentation: PC.Label {
        text: root.assistantBusy ? "…" : "玲狐"
        font.bold: true
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        Accessible.name: root.toolTipMainText
        MouseArea {
            anchors.fill: parent
            onClicked: root.expanded = !root.expanded
        }
    }

    fullRepresentation: ColumnLayout {
        Layout.minimumWidth: 18 * Kirigami.Units.gridUnit
        Layout.minimumHeight: implicitHeight
        spacing: Kirigami.Units.largeSpacing
        Kirigami.Heading { level: 2; text: "玲狐小姐" }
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
        Item { Layout.fillHeight: true }
    }
}

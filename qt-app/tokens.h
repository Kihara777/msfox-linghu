#pragma once
// 玲狐 Linghu 设计 token —— 深空底 / 光环边 / 金色动作
// 单一来源：docs/design/ui-review-v1.md。QPalette、QSS、QPainter 都从这里取色，不读系统主题色。
#include <QColor>
#include <QPalette>
#include <QString>

namespace Tok {

// 背景层
inline constexpr const char *Bg0 = "#090B13";
inline constexpr const char *Bg1 = "#121625";
inline constexpr const char *Bg2 = "#1C2235";
inline constexpr const char *SurfaceHover = "#272E45";
inline constexpr const char *SurfaceSelected = "#292443";
// 边
inline constexpr const char *BorderSubtle = "#313953";
inline constexpr const char *BorderControl = "#7784A4";
// 文字
inline constexpr const char *TextPrimary = "#F4F5FF";
inline constexpr const char *TextSecondary = "#C5CCE1";
inline constexpr const char *TextMuted = "#A0ABC6";
// 品牌与强调
inline constexpr const char *Gold = "#FFC400";
inline constexpr const char *GoldHover = "#FFD34D";
inline constexpr const char *GoldPressed = "#E5AA00";
inline constexpr const char *OnBright = "#15121C";
inline constexpr const char *Violet = "#B998FF";
inline constexpr const char *Cyan = "#65DFFF";
// 状态
inline constexpr const char *Success = "#65E2AD";
inline constexpr const char *Warning = "#FFAB69";
inline constexpr const char *Error = "#FF879A";
inline constexpr const char *Info = "#8FBCFF";
// 焦点与仪表
inline constexpr const char *FocusRing = "#95ECFF";
inline constexpr const char *MeterTrack = "#626B84";

inline QColor qc(const char *hex) { return QColor(QString::fromLatin1(hex)); }
inline QString qs(const char *hex) { return QString::fromLatin1(hex); }

// 应用级调色板：Qt 自带控件（菜单/滚动条/下拉/提示框）全部走这套固定色，不随桌面主题变化。
inline QPalette palette()
{
    QPalette p;
    p.setColor(QPalette::Window, qc(Bg0));
    p.setColor(QPalette::WindowText, qc(TextPrimary));
    p.setColor(QPalette::Base, qc(Bg1));
    p.setColor(QPalette::AlternateBase, qc(Bg2));
    p.setColor(QPalette::Text, qc(TextPrimary));
    p.setColor(QPalette::Button, qc(Bg2));
    p.setColor(QPalette::ButtonText, qc(TextPrimary));
    p.setColor(QPalette::BrightText, qc(GoldHover));
    p.setColor(QPalette::Highlight, qc(Gold));
    p.setColor(QPalette::HighlightedText, qc(OnBright));
    p.setColor(QPalette::ToolTipBase, qc(Bg2));
    p.setColor(QPalette::ToolTipText, qc(TextPrimary));
    p.setColor(QPalette::Link, qc(Cyan));
    p.setColor(QPalette::LinkVisited, qc(Violet));
    p.setColor(QPalette::PlaceholderText, qc(TextMuted));
    p.setColor(QPalette::Mid, qc(BorderSubtle));
    p.setColor(QPalette::Dark, qc(Bg0));
    p.setColor(QPalette::Midlight, qc(BorderControl));
    p.setColor(QPalette::Light, qc(BorderControl));
    p.setColor(QPalette::Disabled, QPalette::Text, qc(TextMuted));
    p.setColor(QPalette::Disabled, QPalette::WindowText, qc(TextMuted));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, qc(TextMuted));
    p.setColor(QPalette::Disabled, QPalette::Base, qc(Bg1));
    p.setColor(QPalette::Disabled, QPalette::Button, qc(Bg1));
    p.setColor(QPalette::Disabled, QPalette::Highlight, qc(BorderSubtle));
    return p;
}

// 全局 QSS：导航、模式卡、选择钮、会话输入卡。
inline QString globalQss()
{
    const QString bs = qs(BorderSubtle), bc = qs(BorderControl), tp = qs(TextPrimary);
    const QString ts = qs(TextSecondary), tm = qs(TextMuted);
    const QString sh = qs(SurfaceHover), ss = qs(SurfaceSelected), vi = qs(Violet);
    const QString bg1 = qs(Bg1), bg2 = qs(Bg2), fr = qs(FocusRing);
    const QString gd = qs(Gold), gh = qs(GoldHover), gp = qs(GoldPressed), ob = qs(OnBright);
    QString q;
    q += QStringLiteral("QListWidget#nav { border: none; padding: 8px; background: transparent; }");
    q += QStringLiteral("QListWidget#nav::item { padding: 12px 8px; border-radius: 8px; color: ") + ts + QStringLiteral("; }");
    q += QStringLiteral("QListWidget#nav::item:hover { background: ") + sh + QStringLiteral("; }");
    q += QStringLiteral("QListWidget#nav::item:selected { background: ") + ss + QStringLiteral("; color: ") + tp + QStringLiteral("; border-left: 3px solid ") + vi + QStringLiteral("; }");
    q += QStringLiteral("QPushButton { background: ") + bg2 + QStringLiteral("; color: ") + tp + QStringLiteral("; border: 1px solid ") + bc + QStringLiteral("; border-radius: 8px; padding: 4px 12px; }");
    q += QStringLiteral("QPushButton:hover { background: ") + sh + QStringLiteral("; }");
    q += QStringLiteral("QPushButton:pressed { background: ") + ss + QStringLiteral("; }");
    q += QStringLiteral("QPushButton:disabled { background: ") + bg1 + QStringLiteral("; color: ") + tm + QStringLiteral("; border-color: ") + bs + QStringLiteral("; }");
    q += QStringLiteral("QPushButton:focus { border-color: ") + fr + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#card { background: ") + bg1 + QStringLiteral("; border: 1px solid ") + bs + QStringLiteral("; border-radius: 12px; color: ") + tp + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#card:hover { border-color: ") + bc + QStringLiteral("; background: ") + sh + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#card:checked { border-color: ") + vi + QStringLiteral("; background-color: ") + ss + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#card QLabel { color: ") + tp + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#card:checked QLabel#big { font-weight: 700; }");
    q += QStringLiteral("QPushButton#card:focus { border-color: ") + fr + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#choice { border: 2px solid ") + bs + QStringLiteral("; border-radius: 10px; font-weight: 600; color: ") + tp + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#choice:hover { border-color: ") + bc + QStringLiteral("; background: ") + sh + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#choice:checked { border-color: ") + vi + QStringLiteral("; background-color: ") + ss + QStringLiteral("; font-weight: 700; }");
    q += QStringLiteral("QPushButton#choice:focus { border-color: ") + fr + QStringLiteral("; }");
    q += QStringLiteral("QLabel#title { font-size: 18pt; font-weight: 600; }");
    q += QStringLiteral("QLabel#sub { font-size: 13pt; font-weight: 600; padding-top: 8px; }");
    q += QStringLiteral("QLabel#big { font-size: 15pt; font-weight: 600; }");
    q += QStringLiteral("QLabel#dim { color: ") + ts + QStringLiteral("; }");
    q += QStringLiteral("QFrame#assistInputCard { background: ") + bg1 + QStringLiteral("; border: 1px solid ") + bs + QStringLiteral("; border-radius: 12px; }");
    q += QStringLiteral("QPlainTextEdit#assistInput { background: transparent; border: none; color: ") + tp + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#assistSend { background: ") + gd + QStringLiteral("; color: ") + ob + QStringLiteral("; font-weight: 600; border: none; border-radius: 8px; padding: 0 18px; }");
    q += QStringLiteral("QPushButton#assistSend:hover { background: ") + gh + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#assistSend:pressed { background: ") + gp + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#assistSend:disabled { background: ") + bg2 + QStringLiteral("; color: ") + tm + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#assistSend:focus { border: 2px solid ") + fr + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#primary { background: ") + gd + QStringLiteral("; color: ") + ob + QStringLiteral("; font-weight: 600; border: 2px solid transparent; border-radius: 8px; padding: 0 16px; }");
    q += QStringLiteral("QPushButton#primary:hover { background: ") + gh + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#primary:pressed { background: ") + gp + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#primary:disabled { background: ") + bg2 + QStringLiteral("; color: ") + tm + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#primary:focus { border-color: ") + fr + QStringLiteral("; }");
    q += QStringLiteral("QProgressBar#meter { background: ") + qs(MeterTrack) + QStringLiteral("; border: none; border-radius: 4px; max-height: 8px; }");
    q += QStringLiteral("QProgressBar#meter::chunk { background: ") + qs(Cyan) + QStringLiteral("; border-radius: 4px; }");
    q += QStringLiteral("QPushButton#danger { color: ") + qs(Error) + QStringLiteral("; border: 1px solid ") + qs(Error) + QStringLiteral("; background: transparent; border-radius: 8px; padding: 0 12px; }");
    q += QStringLiteral("QPushButton#danger:hover { background: ") + sh + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#danger:focus { border: 2px solid ") + fr + QStringLiteral("; }");
    q += QStringLiteral("QLineEdit, QComboBox, QSpinBox, QDateTimeEdit { background: ") + bg2 + QStringLiteral("; color: ") + tp + QStringLiteral("; border: 2px solid ") + bc + QStringLiteral("; border-radius: 8px; padding: 4px 8px; }");
    q += QStringLiteral("QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDateTimeEdit:focus { border-color: ") + fr + QStringLiteral("; }");
    q += QStringLiteral("QComboBox QAbstractItemView { background: ") + bg2 + QStringLiteral("; color: ") + tp + QStringLiteral("; selection-background-color: ") + ss + QStringLiteral("; selection-color: ") + tp + QStringLiteral("; border: 1px solid ") + bs + QStringLiteral("; }");
    q += QStringLiteral("QPlainTextEdit { background: ") + bg2 + QStringLiteral("; color: ") + tp + QStringLiteral("; border: 2px solid ") + bc + QStringLiteral("; border-radius: 8px; }");
    q += QStringLiteral("QPlainTextEdit:focus { border-color: ") + fr + QStringLiteral("; }");
    q += QStringLiteral("QPlainTextEdit#assistInput { background: transparent; border: none; color: ") + tp + QStringLiteral("; }");
    q += QStringLiteral("QPlainTextEdit#assistInput:focus { border: 2px solid ") + fr + QStringLiteral("; border-radius: 8px; }");
    q += QStringLiteral("QCheckBox::indicator, QRadioButton::indicator { width: 18px; height: 18px; border: 2px solid ") + bc + QStringLiteral("; background: ") + bg2 + QStringLiteral("; }");
    q += QStringLiteral("QCheckBox::indicator { border-radius: 4px; }");
    q += QStringLiteral("QRadioButton::indicator { border-radius: 10px; }");
    q += QStringLiteral("QCheckBox::indicator:checked { background: ") + gd + QStringLiteral("; border-color: ") + gd + QStringLiteral("; }");
    q += QStringLiteral("QRadioButton::indicator:checked { background: ") + gd + QStringLiteral("; border-color: ") + gd + QStringLiteral("; }");
    q += QStringLiteral("QCheckBox::indicator:disabled, QRadioButton::indicator:disabled { border-color: ") + bs + QStringLiteral("; background: ") + bg1 + QStringLiteral("; }");
    q += QStringLiteral("QScrollBar:vertical { background: ") + bg2 + QStringLiteral("; width: 12px; margin: 0; border: none; }");
    q += QStringLiteral("QScrollBar::handle:vertical { background: ") + bc + QStringLiteral("; min-height: 24px; border-radius: 6px; }");
    q += QStringLiteral("QScrollBar::handle:vertical:hover { background: ") + tp + QStringLiteral("; }");
    q += QStringLiteral("QScrollBar:horizontal { background: ") + bg2 + QStringLiteral("; height: 12px; margin: 0; border: none; }");
    q += QStringLiteral("QScrollBar::handle:horizontal { background: ") + bc + QStringLiteral("; min-width: 24px; border-radius: 6px; }");
    q += QStringLiteral("QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }");
    q += QStringLiteral("QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }");
    return q;
}

// 启动闸门三态的样式。
inline QString gateQss()
{
    const QString bg0 = qs(Bg0), tp = qs(TextPrimary), ts = qs(TextSecondary);
    const QString er = qs(Error), gd = qs(Gold), gh = qs(GoldHover), gp = qs(GoldPressed);
    const QString ob = qs(OnBright), bg2 = qs(Bg2);
    QString q;
    q += QStringLiteral("QWidget#startupGate { background-color: ") + bg0 + QStringLiteral("; }");
    q += QStringLiteral("QLabel#gateStatus { color:") + tp + QStringLiteral("; font-size:18px; font-weight:500; background:transparent; }");
    q += QStringLiteral("QLabel#gateStatus[error=\"true\"] { color:") + er + QStringLiteral("; font-weight:600; }");
    q += QStringLiteral("QLabel#gateDesc { color:") + ts + QStringLiteral("; font-size:14px; background:transparent; }");
    q += QStringLiteral("QPushButton#gatePrimary { background-color:") + gd + QStringLiteral("; color:") + ob + QStringLiteral("; font-size:15px; font-weight:600; border:2px solid transparent; border-radius:8px; padding:0 20px; }");
    q += QStringLiteral("QPushButton#gatePrimary:hover { background-color:") + gh + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#gatePrimary:pressed { background-color:") + gp + QStringLiteral("; }");
    q += QStringLiteral("QPushButton#gateSecondary { background:transparent; color:") + ts + QStringLiteral("; font-size:14px; border:1px solid transparent; border-radius:8px; padding:0 12px; }");
    q += QStringLiteral("QPushButton#gateSecondary:hover { color:") + tp + QStringLiteral("; background-color:") + bg2 + QStringLiteral("; }");
    return q;
}

} // namespace Tok

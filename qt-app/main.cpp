// SPDX-License-Identifier: LicenseRef-MITNC-1.1
// 玲狐 (Linghu) — Qt 前端（linghud 客户端；界面布局参考官方 WPF 玲珑管家）。
// 数据与控制全部经 linghud（unix socket / JSON lines），不直接碰硬件。
#include <QApplication>
#include <QThreadPool>
#include <QRunnable>
#include <atomic>
#include "tokens.h"
#include <QDialog>
#include <QFormLayout>
#include <QFontMetrics>
#include <QEventLoop>
#include <QInputDialog>
#include <QFileDialog>
#include <QSaveFile>
#include <QButtonGroup>
#include <QClipboard>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <QGridLayout>
#include <QGraphicsOpacityEffect>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocalSocket>
#include <QMap>
#include <QMenu>
#include <QPair>
#include <QPainter>
#include <QPlainTextEdit>
#include <QMouseEvent>
#include <QCloseEvent>
#include <QUrl>
#include <QDesktopServices>
#include <QNetworkInterface>
#include <QUrlQuery>
#include <vector>
#include <QInputMethodEvent>
#include <QMessageBox>
#include "i18n.h"
#include <QHash>
#include <QLocale>
#include <QAccessible>
#include <QKeyEvent>
#include <QDateTime>
#include <memory>
#include <QImageReader>
#include <QSettings>
#include <QTextDocument>
#include <QTextCursor>
#include <QPainterPath>
#include <QResizeEvent>
#include <pwd.h>
#include <unistd.h>
#include <QPixmap>
#include <QProgressBar>
#include <QRadioButton>
#include <QProcess>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QBoxLayout>
#include <QFontDatabase>
#include <QTcpSocket>
#include <QStyle>
#include <QStandardPaths>
#include <QStringList>
#include <QSystemTrayIcon>
#include "models-catalog.h"
#include "local-models-page.h"
#include <QTextBrowser>
#include <cmath>
#include <functional>
#include <QTimer>
#include <QTabWidget>
#include <QShortcut>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <poll.h>
#include <QVBoxLayout>
#include <QWidget>
#include <QAbstractButton>
#include <QEnterEvent>
#include <QFrame>
#include <QImage>
#include <QSvgRenderer>
#include <QToolButton>
#include <QVector>
#include <functional>

// 启动闸门（GPT 设计师方案）：未安装 / 启动中 / 失败 / 就绪
class GateIndicator : public QWidget
{
public:
    explicit GateIndicator(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedSize(184, 4);
        m_timer = new QTimer(this);
        m_timer->setInterval(30);
        QObject::connect(m_timer, &QTimer::timeout, this, [this] {
            m_phase += 0.03;
            if (m_phase > 2 * M_PI) m_phase -= 2 * M_PI;
            update();
        });
        setAccessibleName(T("正在启动玲狐服务"));
    }
    void start() { m_timer->start(); }
    void stop() { m_timer->stop(); m_phase = 0; update(); }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        const qreal r = height() / 2.0;
        p.setBrush(Tok::qc(Tok::BorderSubtle));
        p.drawRoundedRect(QRectF(0, 0, width(), height()), r, r);
        const qreal bw = width() * 0.32;
        const qreal t = std::sin(m_phase) * 0.5 + 0.5;
        p.setBrush(Tok::qc(Tok::Gold));
        p.drawRoundedRect(QRectF((width() - bw) * t, 0, bw, height()), r, r);
    }
private:
    QTimer *m_timer = nullptr;
    qreal m_phase = 0;
};

class StartupGate : public QWidget
{
public:
    std::function<void()> installCb, helpCb, retryCb, logCb;
    explicit StartupGate(QWidget *parent = nullptr) : QWidget(parent)
    {
        setObjectName(QStringLiteral("startupGate"));
        setStyleSheet(Tok::gateQss());
        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(32, 24, 32, 24);
        root->setSpacing(0);
        root->addStretch(9);
        auto *content = new QWidget(this);
        content->setMaximumWidth(480);
        auto *lay = new QVBoxLayout(content);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(0);
        m_logo = new QLabel(content);
        m_logo->setFixedSize(112, 112);
        m_logo->setAlignment(Qt::AlignCenter);
        m_logo->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
        QString lp = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("linghu/linghu-mark.png"));
        if (lp.isEmpty()) lp = QStringLiteral("/run/current-system/sw/share/linghu/linghu-mark.png");
        QPixmap pm(lp);
        if (!pm.isNull()) m_logo->setPixmap(pm.scaled(112, 112, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        lay->addWidget(m_logo, 0, Qt::AlignHCenter);
        lay->addSpacing(24);
        m_status = new QLabel(content);
        m_status->setObjectName(QStringLiteral("gateStatus"));
        m_status->setAlignment(Qt::AlignCenter);
        m_status->setWordWrap(true);
        m_status->setMinimumHeight(28);
        lay->addWidget(m_status);
        lay->addSpacing(12);
        m_desc = new QLabel(content);
        m_desc->setObjectName(QStringLiteral("gateDesc"));
        m_desc->setAlignment(Qt::AlignCenter);
        m_desc->setWordWrap(true);
        lay->addWidget(m_desc);
        lay->addSpacing(24);
        m_indicator = new GateIndicator(content);
        lay->addWidget(m_indicator, 0, Qt::AlignHCenter);
        lay->addSpacing(24);
        m_primary = new QPushButton(content);
        m_primary->setObjectName(QStringLiteral("gatePrimary"));
        m_primary->setMinimumSize(184, 42);
        m_primary->setCursor(Qt::PointingHandCursor);
        lay->addWidget(m_primary, 0, Qt::AlignHCenter);
        lay->addSpacing(12);
        m_secondary = new QPushButton(content);
        m_secondary->setObjectName(QStringLiteral("gateSecondary"));
        m_secondary->setMinimumHeight(32);
        lay->addWidget(m_secondary, 0, Qt::AlignHCenter);
        root->addWidget(content, 0, Qt::AlignHCenter);
        root->addStretch(11);
        QObject::connect(m_primary, &QPushButton::clicked, this, [this] { if (m_primaryAct) m_primaryAct(); });
        QObject::connect(m_secondary, &QPushButton::clicked, this, [this] { if (m_secondaryAct) m_secondaryAct(); });
    }
    void showChecking()
    {
        m_indicator->stop();
        m_status->setProperty("error", false);
        m_status->style()->unpolish(m_status); m_status->style()->polish(m_status);
        m_status->setText(T("正在检测玲狐服务…"));
        m_desc->hide();
        m_indicator->hide();
        m_primary->hide();
        m_secondary->hide();
    }
    void showMissing()
    {
        m_indicator->stop(); m_indicator->hide();
        m_status->setProperty("error", false);
        m_status->style()->unpolish(m_status); m_status->style()->polish(m_status);
        m_status->setText(T("未检测到玲狐服务，请先安装。"));
        m_desc->hide();
        m_primary->setText(T("安装服务"));
        m_primary->show();
        m_primaryAct = [this] { if (installCb) installCb(); };
        m_secondary->setText(T("查看安装说明"));
        m_secondary->show();
        m_secondaryAct = [this] { if (helpCb) helpCb(); };
    }
    void showStarting(bool slow)
    {
        m_status->setProperty("error", false);
        m_status->style()->unpolish(m_status); m_status->style()->polish(m_status);
        m_status->setText(T("正在启动玲狐服务…"));
        m_desc->setText(T("启动时间比平时稍长，请稍候。"));
        m_desc->setVisible(slow);
        m_primary->hide();
        m_secondary->hide();
        m_indicator->show();
        m_indicator->start();
    }
    void showFailed(const QString &title, const QString &detail)
    {
        m_indicator->stop(); m_indicator->hide();
        m_status->setProperty("error", true);
        m_status->style()->unpolish(m_status); m_status->style()->polish(m_status);
        m_status->setText(title);
        m_desc->setText(detail);
        m_desc->show();
        m_primary->setText(T("重试"));
        m_primary->show();
        m_primaryAct = [this] { if (retryCb) retryCb(); };
        m_secondary->setText(T("查看日志"));
        m_secondary->show();
        m_secondaryAct = [this] { if (logCb) logCb(); };
    }
private:
    QLabel *m_logo = nullptr, *m_status = nullptr, *m_desc = nullptr;
    GateIndicator *m_indicator = nullptr;
    QPushButton *m_primary = nullptr, *m_secondary = nullptr;
    std::function<void()> m_primaryAct, m_secondaryAct;
};

static QString socketPath()
{
    const QByteArray p = qgetenv("LINGHUD_SOCKET");
    return p.isEmpty() ? QStringLiteral("/run/linghud.sock") : QString::fromUtf8(p);
}



// 首页背景（纯系统主题背景，不用壁纸）
class HomeBackdrop : public QWidget
{
public:
    explicit HomeBackdrop(QWidget *parent = nullptr) : QWidget(parent) {}
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), Tok::qc(Tok::Bg0));
    }
};

// 首页入口卡片（自绘，系统调色板）
class HomeEntryButton : public QAbstractButton
{
public:
    HomeEntryButton(const QIcon &ic, const QString &title, const QString &desc, QWidget *parent = nullptr)
        : QAbstractButton(parent), m_desc(desc)
    {
        setIcon(ic);
        setText(title);
        setAccessibleName(title);
        setFocusPolicy(Qt::StrongFocus);
        setToolTip(desc);
        setCursor(Qt::PointingHandCursor);
        setMinimumHeight(84);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override { return QSize(200, 88); }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QColor bg = Tok::qc(Tok::Bg1);
        if (isDown()) bg = Tok::qc(Tok::SurfaceSelected);
        else if (underMouse()) bg = Tok::qc(Tok::SurfaceHover);
        p.setPen(QPen(Tok::qc(Tok::BorderControl), 1));
        p.setBrush(bg);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
        icon().paint(&p, QRect(16, (height() - 24) / 2, 24, 24), Qt::AlignCenter);
        const int tx = 52;
        QFont ft = font();
        ft.setBold(true);
        p.setFont(ft);
        p.setPen(Tok::qc(Tok::TextPrimary));
        const QRect tr(tx, 14, width() - tx - 12, 26);
        p.drawText(tr, Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(text(), Qt::ElideRight, tr.width()));
        QFont fd = font();
        fd.setPointSizeF(qMax(7.0, font().pointSizeF() * 0.9));
        p.setFont(fd);
        QColor dc = Tok::qc(Tok::TextSecondary);
        dc.setAlphaF(0.9);
        p.setPen(dc);
        const QRect dr(tx, 40, width() - tx - 12, 22);
        p.drawText(dr, Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(m_desc, Qt::ElideRight, dr.width()));
        if (hasFocus()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(Tok::qc(Tok::FocusRing), 2));
            p.drawRoundedRect(QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0), 11, 11);
        }
    }
    void enterEvent(QEnterEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }
private:
    QString m_desc;
};

// 首页设备线条图（Gemini Helium SVG，按系统文字色着色）
class DeviceArt : public QWidget
{
public:
    explicit DeviceArt(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMinimumSize(220, 160);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    QByteArray svg;
    void paintEvent(QPaintEvent *) override
    {
        if (svg.isEmpty()) return;
        QSvgRenderer r(svg);
        if (!r.isValid()) return;
        const qreal dpr = devicePixelRatioF();
        QImage img(QSize(qRound(width() * dpr), qRound(height() * dpr)), QImage::Format_ARGB32_Premultiplied);
        img.setDevicePixelRatio(dpr);
        img.fill(Qt::transparent);
        QPainter p(&img);
        r.render(&p, QRectF(0, 0, width(), height()));
        p.setCompositionMode(QPainter::CompositionMode_SourceIn);
        QColor c = Tok::qc(Tok::TextPrimary);
        c.setAlphaF(0.85);
        p.fillRect(QRectF(0, 0, width(), height()), c);
        p.end();
        QPainter pp(this);
        pp.drawImage(0, 0, img);
    }
};

static QJsonObject callDaemon(const QString &method, const QJsonObject &params = {})
{
    QLocalSocket sock;
    sock.connectToServer(socketPath());
    if (!sock.waitForConnected(1500))
        return {{"ok", false}, {"error", "cannot connect: " + sock.errorString()}};
    QJsonObject req{{"id", 1}, {"method", method}};
    for (auto it = params.begin(); it != params.end(); ++it) req.insert(it.key(), it.value());
    sock.write(QJsonDocument(req).toJson(QJsonDocument::Compact) + "\n");
    sock.flush();
    // 等整行再解析：首次可读可能只到半条（2026-12-31 修：旧写法 readLine 遇到半行就解析）
    QByteArray line;
    while (!line.endsWith('\n')) {
        if (!sock.waitForReadyRead(3000)) break;
        line += sock.readAll();
    }
    if (line.trimmed().isEmpty()) return {{"ok", false}, {"error", "linghud timeout"}};
    QJsonDocument d = QJsonDocument::fromJson(line.trimmed());
    if (!d.isObject()) return {{"ok", false}, {"error", "non-JSON reply"}};
    return d.object();
}

// 只把白名单字段交给助手/工具：state.get 的其它字段不进入对话上下文
static QJsonObject deviceStateAllowed(const QJsonObject &res)
{
    static const char *const keys[] = {"mode", "style", "sensors", "fan", "tdp", "policy", "hotspot", "hotkeys"};
    QJsonObject out;
    for (const char *k : keys) {
        const QString key = QString::fromLatin1(k);
        if (res.contains(key)) out.insert(key, res.value(key));
    }
    return out;
}

static QString depFixHint(const QString &id)
{
    if (id == "ryzen_smu")
        return T("`boot.kernelModules = [ \"ryzen_smu\" ]; boot.extraModulePackages = [ config.boot.kernelPackages.ryzen-smu ];`（内核模块未自带）");
    if (id == "ryzenadj")
        return T("`environment.systemPackages = [ pkgs.ryzenadj ];`（或设置 `LINGHU_RYZENADJ=/path/to/ryzenadj`）");
    if (id == "/dev/port")
        return T("`/dev/port` 需要 root 读写 —— 让 linghud 以 root 运行（systemd system service）");
    if (id == "/sys/bus/hid/devices")
        return T("内核需启用 HID 子系统（`CONFIG_HID`），一般默认开启");
    if (id == "hid_multitouch")
        return QStringLiteral("`boot.kernelModules = [ \"hid_multitouch\" ];`");
    if (id == "amdgpu")
        return QStringLiteral("`boot.kernelModules = [ \"amdgpu\" ]; hardware.graphics.enable = true;`");
    if (id == "k10temp")
        return QStringLiteral("`boot.kernelModules = [ \"k10temp\" ];`");
    if (id == "root")
        return T("以 root 运行 linghud（systemd system service），触控板 bind/unbind 需要 root");
    if (id == "nmcli")
        return QStringLiteral("`environment.systemPackages = [ pkgs.networkmanager ]; networking.networkmanager.enable = true;`");
    if (id == "modprobe")
        return T("`environment.systemPackages = [ pkgs.kmod ];`（确保 modprobe 在 PATH 里）");
    if (id == "/dev/input")
        return T("以 root 运行 linghud，或把运行用户加入 input 组");
    if (id == "libc.so.6")
        return T("标准 glibc 即可（NixOS 默认提供）");
    return T("按「说明」字段处理（按 id 搜索对应包/模块）");
}

// ── 声明式组件状态与本地替代探测（2026-12-29） ─────────────────────────────
// NixOS 的 services.linghu 模块生成 /etc/linghu/components.json（schema 1，
// system = "nixos"，components.<id> = bool）。文件读不到（非 NixOS / 未启用
// services.linghu）→ 空对象 → 不显示「声明式禁用」页。
static QJsonObject readDeclaredComponents()
{
    QFile f(QStringLiteral("/etc/linghu/components.json"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return {};
    const QJsonObject o = doc.object();
    if (o.value(QStringLiteral("system")).toString() != QStringLiteral("nixos")) return {};
    return o.value(QStringLiteral("components")).toObject();
}

static bool loopbackPortOpen(quint16 port, int timeoutMs = 400)
{
    QTcpSocket sock;
    sock.connectToHost(QStringLiteral("127.0.0.1"), port);
    const bool ok = sock.waitForConnected(timeoutMs);
    if (ok) sock.abort();
    return ok;
}

// 本地是否有可用的替代运行实例：1 可用、0 不可用、-1 无法判断。
static int localAlternativeState(const QString &component)
{
    if (component == QStringLiteral("assistant")) return loopbackPortOpen(8080) ? 1 : 0;
    if (component == QStringLiteral("comfyui")) return loopbackPortOpen(8188) ? 1 : 0;
    if (component == QStringLiteral("nixosSkills"))
        return QFileInfo::exists(QStringLiteral("/etc/linghu/nixos-skills")) ? 1 : 0;
    if (component == QStringLiteral("sunshine")) {
        const QJsonObject r = callDaemon(QStringLiteral("sunshine.get"));
        if (!r.value(QStringLiteral("ok")).toBool()) return -1;
        return r.value(QStringLiteral("result")).toObject().value(QStringLiteral("running")).toBool() ? 1 : 0;
    }
    if (component == QStringLiteral("btKeyboard")) {
        const QJsonObject r = callDaemon(QStringLiteral("btkeyboard.get"));
        if (!r.value(QStringLiteral("ok")).toBool()) return -1;
        const QString st = r.value(QStringLiteral("result")).toObject().value(QStringLiteral("state")).toString();
        return (st == QStringLiteral("listening") || st == QStringLiteral("connected")) ? 1 : 0;
    }
    return -1;
}

// 声明式关闭（最终求值为 false）且本地无可用替代实例才显示禁用页；
// 探测失败（-1）不算「没有」——保守不显示。
static bool componentDeclarativelyDisabled(const QString &component)
{
    const QJsonObject comps = readDeclaredComponents();
    const QJsonValue v = comps.value(component);
    if (!v.isBool() || v.toBool()) return false;
    return localAlternativeState(component) == 0;
}

static QLabel *mkLabel(const QString &text, const char *cls = nullptr)
{
    auto *l = new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    if (cls) l->setObjectName(cls);
    return l;
}

// 实验特性页（v5）：主机互联（开发中，静态）与 UEFI 固件（开发中，整行禁用按钮）。
class ExperimentalPage : public QWidget
{
public:
    std::function<void(const QString &)> onItem;
    explicit ExperimentalPage(QWidget *parent = nullptr) : QWidget(parent)
    {
        auto *v = new QVBoxLayout(this);
        v->setContentsMargins(32, 24, 32, 24);
        v->setSpacing(16);
        v->addWidget(mkLabel(T("实验特性"), "title"));
        m_groups = new QBoxLayout(QBoxLayout::LeftToRight);
        m_groups->setSpacing(18);
        const QString rowQss = QStringLiteral(
            "QFrame#labRow, QPushButton#labRow { background: %1; border: 1px solid %2; border-radius: 10px; }")
            .arg(Tok::qs(Tok::Bg1), Tok::qs(Tok::BorderSubtle));
        auto mkRow = [&](const QString &name, const QString &state, bool disabled) -> QWidget * {
            QWidget *row;
            const bool clickable = !disabled && name == T("MTP 服务");
            if (disabled) {
                auto *b = new QPushButton;
                b->setEnabled(false);
                b->setAutoDefault(false);
                b->setAccessibleName(T("%1，%2").arg(name, state));
                row = b;
            } else if (clickable) {
                auto *b = new QPushButton;
                b->setAutoDefault(false);
                b->setAccessibleName(T("%1，%2").arg(name, state));
                QObject::connect(b, &QPushButton::clicked, this, [this, name]() { if (onItem) onItem(name); });
                row = b;
            } else {
                row = new QFrame;
            }
            row->setObjectName(QStringLiteral("labRow"));
            row->setStyleSheet(rowQss);
            row->setMinimumHeight(51);
            auto *h = new QHBoxLayout(row);
            h->setContentsMargins(20, 8, 20, 8);
            auto *nl = new QLabel(name);
            nl->setAttribute(Qt::WA_TransparentForMouseEvents);
            nl->setStyleSheet(QStringLiteral("background: transparent; border: none; color: %1; font-weight: 600;").arg(Tok::qs(Tok::TextPrimary)));
            auto *sl = new QLabel(state);
            sl->setAttribute(Qt::WA_TransparentForMouseEvents);
            sl->setStyleSheet(QStringLiteral("background: transparent; border: none; color: %1;").arg(Tok::qs(Tok::TextMuted)));
            h->addWidget(nl);
            h->addStretch(1);
            h->addWidget(sl);
            return row;
        };
        auto mkGroup = [&](const QString &title, const QList<QPair<QString, QString>> &items, bool disabled) -> QWidget * {
            auto *g = new QWidget;
            auto *gl = new QVBoxLayout(g);
            gl->setContentsMargins(0, 0, 0, 0);
            gl->setSpacing(14);
            gl->addWidget(mkLabel(title, "sub"));
            for (const auto &it : items) gl->addWidget(mkRow(it.first, it.second, disabled));
            return g;
        };
        m_groups->addWidget(mkGroup(T("主机互联"), QList<QPair<QString, QString>>{
                                         {T("MTP 服务"), T("开发中")},
                                         {T("DP2UVC 采集盒"), T("开发中")},
                                         {T("有线键盘"), T("开发中")}}, false));
        m_groups->addWidget(mkGroup(T("UEFI 固件"), QList<QPair<QString, QString>>{
                                         {T("暗色模式"), T("开发中")},
                                         {T("自定义 LOGO"), T("开发中")},
                                         {T("UMA 大小"), T("开发中")}}, true));
        v->addLayout(m_groups);
        v->addWidget(mkLabel(T("这些功能尚未开放，不会更改设备或固件设置。"), "dim"));
        v->addStretch(1);
    }
    void resizeEvent(QResizeEvent *e) override
    {
        QWidget::resizeEvent(e);
        if (!m_groups) return;
        const bool narrow = width() < 760;
        const auto dir = narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
        if (m_groups->direction() != dir) {
            m_groups->setDirection(dir);
            m_groups->setSpacing(narrow ? 14 : 18);
        }
    }
private:
    QBoxLayout *m_groups = nullptr;
};

// 聊天前层宿主（v5 滑盖）：前层保持自身宽度只整体右移，由宿主裁切（不压缩内容）。
class AssistHost : public QWidget
{
public:
    explicit AssistHost(QWidget *child, QWidget *parent = nullptr) : QWidget(parent), m_child(child)
    {
        m_child->setParent(this);
        setMinimumSize(0, 0);
    }
    void setSlide(int px)
    {
        if (m_slide == px) return;
        m_slide = px;
        layoutChild();
    }
    int slide() const { return m_slide; }
    QSize sizeHint() const override { return m_child ? m_child->sizeHint() : QWidget::sizeHint(); }
    QSize minimumSizeHint() const override { return m_child ? m_child->minimumSizeHint() : QWidget::minimumSizeHint(); }
protected:
    void resizeEvent(QResizeEvent *e) override
    {
        QWidget::resizeEvent(e);
        layoutChild();
    }
private:
    void layoutChild()
    {
        if (m_child) m_child->setGeometry(m_slide, 0, width(), height());
    }
    QWidget *m_child = nullptr;
    int m_slide = 0;
};

// 即时控制开关：有位移的滑钮（与 p3 待应用草稿的方框区分形状）。
// 继承 QCheckBox 以保持 toggled / setChecked / 无障碍接口不变；绘制自管。
class ToggleSwitch : public QCheckBox
{
public:
    explicit ToggleSwitch(const QString &text, QWidget *parent = nullptr) : QCheckBox(text, parent) {
        setAccessibleName(text);
    }
    QSize sizeHint() const override {
        const QFontMetrics fm = fontMetrics();
        return QSize(2 + 40 + 10 + fm.horizontalAdvance(text()) + 2, qMax(28, fm.height() + 12));
    }
    QSize minimumSizeHint() const override { return sizeHint(); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const int th = 22, tw = 40;
        const QRectF track(2.0, (height() - th) / 2.0, tw, th);
        const bool on = isChecked();
        const bool en = isEnabled();
        QColor trackBg = on ? Tok::qc(Tok::Gold) : Tok::qc(Tok::Bg2);
        QColor trackEdge = on ? Tok::qc(Tok::Gold) : Tok::qc(Tok::BorderControl);
        if (!en) { trackBg = Tok::qc(Tok::Bg1); trackEdge = Tok::qc(Tok::BorderSubtle); }
        p.setPen(QPen(trackEdge, 2));
        p.setBrush(trackBg);
        p.drawRoundedRect(track, th / 2.0, th / 2.0);
        const qreal kr = 7.5;
        const qreal knobX = on ? track.right() - 2 - kr : track.left() + 2 + kr;
        p.setPen(Qt::NoPen);
        p.setBrush(on ? Tok::qc(Tok::OnBright) : Tok::qc(Tok::TextSecondary));
        p.drawEllipse(QPointF(knobX, track.center().y()), kr, kr);
        if (hasFocus()) {
            p.setPen(QPen(Tok::qc(Tok::FocusRing), 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(track.adjusted(-4, -4, 4, 4), th / 2.0 + 4, th / 2.0 + 4);
        }
        QRect textRect(tw + 14, 0, width() - (tw + 14), height());
        p.setPen(en ? Tok::qc(Tok::TextPrimary) : Tok::qc(Tok::TextMuted));
        p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, text());
    }
};

// QComboBox：展开时把下拉宽度撑到能装下最长项（过长会话名/模型名展开可读全）。
class WideCombo : public QComboBox
{
public:
    using QComboBox::QComboBox;
    void showPopup() override {
        if (QAbstractItemView *v = view()) {
            const int w = v->sizeHintForColumn(0) + 32;
            if (w > 0) v->setMinimumWidth(qMin(w, 680));
        }
        QComboBox::showPopup();
        if (view()) {
            QWidget *w = view()->window();
            if (w && w != this) {
                const int want = qMin(view()->sizeHintForColumn(0) + 48, 680);
                if (want > w->width()) w->resize(want, w->height());
            }
        }
    }
};

// Fn 快捷键 OSD：先显示快捷键的简要预览，再渐变为动作结果状态（Wi-Fi 名称/密码、专家模式参数等）。
class FnOsd : public QWidget
{
public:
    explicit FnOsd(QWidget *parent = nullptr) : QWidget(parent)
    {
        setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                       Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setFixedWidth(640);
        auto *lay = new QVBoxLayout(this);
        lay->setContentsMargins(30, 20, 30, 22);
        lay->setSpacing(6);
        m_title = new QLabel(this);
        m_title->setStyleSheet(QStringLiteral("color: %1; font-size: 15pt; font-weight: 700;").arg(Tok::qs(Tok::TextPrimary)));
        m_title->setAlignment(Qt::AlignCenter);
        m_detail = new QLabel(this);
        m_detail->setStyleSheet(QStringLiteral("color: %1; font-size: 11pt;").arg(Tok::qs(Tok::TextSecondary)));
        m_detail->setAlignment(Qt::AlignCenter);
        m_detail->setWordWrap(true);
        m_detail->setTextFormat(Qt::PlainText);
        lay->addWidget(m_title);
        lay->addWidget(m_detail);
        m_eff = new QGraphicsOpacityEffect(this);
        m_eff->setOpacity(0.0);
        setGraphicsEffect(m_eff);
        m_anim = new QPropertyAnimation(m_eff, "opacity", this);
        m_anim->setDuration(180);
        QObject::connect(m_anim, &QPropertyAnimation::finished, this, [this] {
            if (m_done) { auto f = std::move(m_done); m_done = nullptr; f(); }
        });
        m_swing = new QTimer(this);
        m_swing->setSingleShot(true);
        m_hide = new QTimer(this);
        m_hide->setSingleShot(true);
        QObject::connect(m_swing, &QTimer::timeout, this, [this] {
            fadeTo(0.0, [this] {
                m_detail->setText(m_result);
                placeTopCenter();
                fadeTo(1.0);
                m_hide->start(2800);
            });
        });
        QObject::connect(m_hide, &QTimer::timeout, this, [this] { fadeTo(0.0, [this] { hide(); }); });
    }
    void showKey(const QString &title, const QString &preview, const QString &result)
    {
        m_result = result;
        m_title->setText(title);
        m_detail->setText(preview);
        placeTopCenter();
        show();
        fadeTo(1.0);
        m_swing->start(700);
        m_hide->stop();
    }
    void showOnce(const QString &title, const QString &text, int hold_ms = 3500)
    {
        m_swing->stop();
        m_hide->stop();
        m_result.clear();
        m_title->setText(title);
        m_detail->setText(text);
        placeTopCenter();
        show();
        fadeTo(1.0);
        m_hide->start(hold_ms);
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
        p.setPen(QPen(QColor(255, 196, 0, 170), 1.5));
        p.setBrush(QColor(20, 20, 20, 238));
        p.drawRoundedRect(r, 14, 14);
    }
private:
    void placeTopCenter()
    {
        if (layout()) layout()->activate();
        adjustSize();
        const QRect g = QGuiApplication::primaryScreen()->availableGeometry();
        move(g.center().x() - width() / 2, g.top() + 56);
    }
    void fadeTo(double to, std::function<void()> done = nullptr)
    {
        m_anim->stop();
        m_done = std::move(done);
        m_anim->setStartValue(m_eff->opacity());
        m_anim->setEndValue(to);
        m_anim->start();
    }
    QLabel *m_title = nullptr;
    QLabel *m_detail = nullptr;
    QGraphicsOpacityEffect *m_eff = nullptr;
    QPropertyAnimation *m_anim = nullptr;
    QTimer *m_swing = nullptr;
    QTimer *m_hide = nullptr;
    QString m_result;
    std::function<void()> m_done;
};

// 大 OSD（Fn 快捷键 4×3 网格 / L1~L4 自定义键网格）：长显示，高亮当前按键，结果显示在底部
class GridOsd : public QWidget
{
public:
    GridOsd()
    {
        setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                       Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        auto *lay = new QVBoxLayout(this);
        lay->setContentsMargins(26, 18, 26, 20);
        lay->setSpacing(10);
        m_title = new QLabel(this);
        m_title->setStyleSheet(QStringLiteral("color: %1; font-size: 15pt; font-weight: 700;").arg(Tok::qs(Tok::TextPrimary)));
        m_title->setAlignment(Qt::AlignCenter);
        lay->addWidget(m_title);
        m_grid = new QGridLayout;
        m_grid->setSpacing(10);
        lay->addLayout(m_grid);
        m_detail = new QLabel(this);
        m_detail->setStyleSheet(QStringLiteral("color: %1; font-size: 10.5pt;").arg(Tok::qs(Tok::TextSecondary)));
        m_detail->setAlignment(Qt::AlignCenter);
        m_detail->setWordWrap(true);
        lay->addWidget(m_detail);
        m_eff = new QGraphicsOpacityEffect(this);
        m_eff->setOpacity(0.0);
        setGraphicsEffect(m_eff);
        m_anim = new QPropertyAnimation(m_eff, "opacity", this);
        m_anim->setDuration(180);
        QObject::connect(m_anim, &QPropertyAnimation::finished, this, [this] {
            if (m_done) { auto f = std::move(m_done); m_done = nullptr; f(); }
        });
        m_revert = new QTimer(this);
        m_revert->setSingleShot(true);
        QObject::connect(m_revert, &QTimer::timeout, this, [this] { m_detail->setText(m_hint); });
    }
    void open(const QString &title, const QList<QPair<QString, QString>> &items, int cols, const QString &hint)
    {
        m_title->setText(title);
        m_hint = hint;
        while (QLayoutItem *it = m_grid->takeAt(0)) { delete it->widget(); delete it; }
        m_cells.clear();
        for (int i = 0; i < items.size(); i++) {
            auto *cell = new QLabel(this);
            cell->setAlignment(Qt::AlignCenter);
            cell->setTextFormat(Qt::PlainText);
            cell->setText(items[i].first + QStringLiteral("\n") + items[i].second);
            cell->setMinimumSize(130, 56);
            setCellStyle(cell, false);
            m_grid->addWidget(cell, i / cols, i % cols);
            m_cells.insert(items[i].first, cell);
        }
        m_detail->setText(hint);
        place();
        show();
        fadeTo(1.0);
    }
    void closeOsd()
    {
        m_revert->stop();
        fadeTo(0.0, [this] { hide(); });
    }
    void highlight(const QString &key)
    {
        for (auto it = m_cells.begin(); it != m_cells.end(); ++it) setCellStyle(it.value(), it.key() == key);
    }
    void clearHighlight()
    {
        for (auto it = m_cells.begin(); it != m_cells.end(); ++it) setCellStyle(it.value(), false);
    }
    void result(const QString &text)
    {
        m_detail->setText(text);
        m_revert->start(1800);
    }
    bool active() const { return isVisible() && m_eff->opacity() > 0.05; }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
        p.setPen(QPen(QColor(255, 196, 0, 170), 1.5));
        p.setBrush(QColor(20, 20, 20, 238));
        p.drawRoundedRect(r, 14, 14);
    }
private:
    void setCellStyle(QLabel *l, bool hl)
    {
        l->setStyleSheet(hl
            ? QStringLiteral("color:%1; font-size:10.5pt; font-weight:700; border:2px solid %2; border-radius:10px; background-color: %3; padding:6px;")
                  .arg(Tok::qs(Tok::TextPrimary), Tok::qs(Tok::Gold), Tok::qs(Tok::SurfaceSelected))
            : QStringLiteral("color:%1; font-size:10.5pt; border:1px solid %2; border-radius:10px; background-color: %3; padding:6px;")
                  .arg(Tok::qs(Tok::TextSecondary), Tok::qs(Tok::BorderSubtle), Tok::qs(Tok::Bg1)));
    }
    void place()
    {
        if (layout()) layout()->activate();
        adjustSize();
        const QRect g = QGuiApplication::primaryScreen()->availableGeometry();
        move(g.center().x() - width() / 2, g.top() + 80);
    }
    void fadeTo(double to, std::function<void()> done = nullptr)
    {
        m_anim->stop();
        m_done = std::move(done);
        m_anim->setStartValue(m_eff->opacity());
        m_anim->setEndValue(to);
        m_anim->start();
    }
    QLabel *m_title = nullptr;
    QLabel *m_detail = nullptr;
    QGridLayout *m_grid = nullptr;
    QGraphicsOpacityEffect *m_eff = nullptr;
    QPropertyAnimation *m_anim = nullptr;
    QTimer *m_revert = nullptr;
    QMap<QString, QLabel *> m_cells;
    QString m_hint;
    std::function<void()> m_done;
};

// 保留 QProgressBar 的数值与无障碍语义；-1（reset）与实测 0 分开画。
// 内存与 GTT 单槽（Qt 主页）：青 = 内存已用（分母 mem_total），紫 = GTT 占用
// （分母 mem_used —— GTT 是已用内存里的那一块，嵌在青色已用段内，矮条让青色上下仍露出完整长度）。
// 绿 = zram 压缩后的物理占用，从已用段右端向左（仅在 zram 启用且有用量时画）。
class UmaMemoryBar final : public QWidget {
public:
    explicit UmaMemoryBar(QWidget *parent = nullptr) : QWidget(parent) {
        setFixedHeight(12);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    void setData(double memUsed, double memTotal, double gttUsed, double zramMem) {
        m_memUsed = memUsed; m_memTotal = memTotal; m_gttUsed = gttUsed; m_zramMem = zramMem;
        update();
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = rect();
        const qreal rad = r.height() / 2.0;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(Tok::qs(Tok::Bg2)));
        p.drawRoundedRect(r, rad, rad);
        if (m_memTotal <= 0 || m_memUsed < 0) return;
        auto frac = [&](double bytes) { return qBound(0.0, bytes / m_memTotal, 1.0); };
        if (m_memUsed > 0) {
            p.setBrush(QColor(Tok::qs(Tok::Cyan)));
            p.drawRoundedRect(QRectF(r.left(), r.top(), frac(m_memUsed) * r.width(), r.height()), rad, rad);
        }
        if (m_memUsed <= 0) return;
        const double memW = frac(m_memUsed) * r.width();
        if (m_gttUsed > 0) {
            // GTT 占用的分母是「内存已用」：它是已用内存里面的那一块
            const double gttW = memW * qBound(0.0, m_gttUsed / m_memUsed, 1.0);
            const double inset = 2.0;
            const double h = std::max(2.0, r.height() - 2 * inset);
            p.setBrush(QColor(Tok::qs(Tok::Violet)));
            p.drawRoundedRect(QRectF(r.left(), r.top() + inset, gttW, h), h / 2.0, h / 2.0);
        }
        if (m_zramMem > 0) {
            // zram 压缩后的物理占用：从「内存已用」右端向左填（分母也是 mem_used）。
            // 前提：GTT 不会被 zram 压缩，所以两者在上机数据里不重叠；重叠时绿段盖在紫段上。
            const double zW = memW * qBound(0.0, m_zramMem / m_memUsed, 1.0);
            p.setBrush(QColor(QStringLiteral("#65E2AD")));
            p.drawRoundedRect(QRectF(r.left() + memW - zW, r.top(), zW, r.height()), rad, rad);
        }
    }
private:
    double m_memUsed = -1, m_memTotal = -1, m_gttUsed = -1, m_zramMem = -1;
};

class LoadRing final : public QProgressBar {
    QString title;
public:
    explicit LoadRing(const QString &name) : title(name) {
        setAccessibleName(name + T(" 利用率"));
        setRange(0, 1000);
        setMinimumSize(144, 144);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const int d = qMin(width(), height()) - 16;
        QRectF ring((width()-d)/2., (height()-d)/2., d, d);
        QColor track = Tok::qc(Tok::MeterTrack);
        p.setPen(QPen(track, 8));
        p.drawEllipse(ring);
        p.setPen(QPen(Tok::qc(Tok::Cyan), 8, Qt::SolidLine, Qt::RoundCap));
        if (value() > 0) p.drawArc(ring, 90*16, -qRound(5760.*value()/maximum()));
        p.setPen(Tok::qc(Tok::TextPrimary));
        p.drawText(rect().translated(0, -d/8), Qt::AlignCenter, title);
        QFont f = font();
        f.setBold(true);
        f.setPixelSize(d/6);
        p.setFont(f);
        p.drawText(rect().translated(0, d/10), Qt::AlignCenter,
                   value() < 0 ? QStringLiteral("—") : QString::number(value()/10., 'f', 1) + "%");
    }
};

// 只在仪表背板叠一层系统强调色光晕，随桌面换色，不覆盖原生控件。
class Dashboard final : public QWidget {
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QRadialGradient glow(width()*.22, height(), width()*.8);
        QColor accent = Tok::qc(Tok::Cyan);
        accent.setAlphaF(.08);
        glow.setColorAt(0, accent);
        accent.setAlphaF(.01);
        glow.setColorAt(1, accent);
        p.setPen(Qt::NoPen);
        p.setBrush(glow);
        p.drawRoundedRect(rect(), 16, 16);
    }
};

// ================= 非 NixOS 模型管理辅助 =================
static bool isNixOs()
{
    return QFileInfo::exists(QStringLiteral("/etc/NIXOS"));
}

static QString shareFile(const QString &rel)
{
    const QStringList roots = {
        QStringLiteral("/run/current-system/sw/share/linghu"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../share/linghu"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../share/linghu"),
    };
    for (const QString &r : roots) {
        const QString p = r + QLatin1Char('/') + rel;
        if (QFileInfo::exists(p)) return p;
    }
    return QString();
}

static QIcon appIcon(const QString &name)
{
    const QString p = shareFile(QStringLiteral("icons/") + name + QStringLiteral(".svg"));
    if (!p.isEmpty()) {
        QIcon ic(p);
        if (!ic.isNull()) return ic;
    }
    return QIcon();
}

static QString curlBin()
{
    const QString p = QStringLiteral("/run/current-system/sw/bin/curl");
    if (QFileInfo::exists(p)) return p;
    return QStringLiteral("curl");
}

// 模型下载优先用 aria2c（多连接）；找不到时返回空，调用方退回 curl
static QString aria2Bin()
{
    const QStringList cands{
        QStringLiteral("/run/current-system/sw/bin/aria2c"),
        QDir::homePath() + QStringLiteral("/.nix-profile/bin/aria2c"),
        QStandardPaths::findExecutable(QStringLiteral("aria2c")),
    };
    for (const QString &p : cands)
        if (!p.isEmpty() && QFileInfo::exists(p)) return p;
    return QString();
}

static QString linghuModelsDir()
{
    return QDir::homePath() + QStringLiteral("/.local/share/linghu/models");
}

static QString assistantSessionFile()
{
    const QString d = QDir::homePath() + QStringLiteral("/.local/share/linghu/assistant");
    QDir().mkpath(d);
    return d + QStringLiteral("/session.json");
}

static QString assistantSessionsDir()
{
    const QString d = QDir::homePath() + QStringLiteral("/.local/share/linghu/assistant/sessions");
    QDir().mkpath(d);
    return d;
}

static QString assistantSessionTitle(const QJsonArray &h)
{
    for (const QJsonValue &v : h) {
        const QJsonObject o = v.toObject();
        if (o.value(QStringLiteral("role")).toString() == QStringLiteral("user")) {
            const QString c = o.value(QStringLiteral("content")).toString().trimmed().simplified();
            if (!c.isEmpty()) return c.left(60);
        }
    }
    return T("新会话");
}

// 联网工具配置：NixOS 模块写 /etc/linghu/web-search.json（enabled/url）；非 NixOS 可用 LINGHU_WEB_SEARCH_URL。
static QJsonObject webSearchConfig()
{
    QFile f(QStringLiteral("/etc/linghu/web-search.json"));
    if (f.open(QIODevice::ReadOnly)) return QJsonDocument::fromJson(f.readAll()).object();
    const QString env = qEnvironmentVariable("LINGHU_WEB_SEARCH_URL");
    if (!env.isEmpty())
        return QJsonObject{{QStringLiteral("enabled"), true}, {QStringLiteral("url"), env}};
    return QJsonObject();
}

static bool webToolsEnabled()
{
    // 统一判定：NixOS 声明式 components.json 的 webSearch=false 直接否决（工具注册/调用/提示同源）
    const QJsonValue wv = readDeclaredComponents().value(QStringLiteral("webSearch"));
    if (wv.isBool() && !wv.toBool()) return false;
    return webSearchConfig().value(QStringLiteral("enabled")).toBool(false);
}

static QString webSearchBaseUrl()
{
    QString u = webSearchConfig().value(QStringLiteral("url")).toString();
    while (u.endsWith(QLatin1Char('/'))) u.chop(1);
    return u.isEmpty() ? QStringLiteral("http://127.0.0.1:8888") : u;
}

static QString htmlToText(const QString &html)
{
    QString s = html;
    s.remove(QRegularExpression(QStringLiteral("<(script|style)\\b[^>]*>[\\s\\S]*?</\\1>"), QRegularExpression::CaseInsensitiveOption));
    QTextDocument doc;
    doc.setHtml(s);
    QString t = doc.toPlainText();
    t.replace(QRegularExpression(QStringLiteral("[ \\t]+")), QStringLiteral(" "));
    t.replace(QRegularExpression(QStringLiteral("\\n{3,}")), QStringLiteral("\\n\\n"));
    return t.trimmed();
}

static QString webErrJson(const QString &msg)
{
    return QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), msg}}).toJson(QJsonDocument::Compact));
}

static QString webOkJson(const QJsonValue &v)
{
    return QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("result"), v}}).toJson(QJsonDocument::Compact));
}

static QString webSearchResultJson(const QString &query, int limit)
{
    if (!webToolsEnabled()) return webErrJson(T("联网搜索未启用（services.linghu.webSearch 已关闭）。"));
    const QString q = query.trimmed();
    if (q.isEmpty()) return webErrJson(T("query 为空"));
    const int n = qBound(1, limit, 10);
    QUrl u(webSearchBaseUrl() + QStringLiteral("/search"));
    QUrlQuery qq;
    qq.addQueryItem(QStringLiteral("q"), q);
    qq.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    u.setQuery(qq);
    QProcess p;
    p.start(curlBin(), {QStringLiteral("-sS"), QStringLiteral("-m"), QStringLiteral("25"), u.toString(QUrl::FullyEncoded)});
    if (!p.waitForStarted(2000)) return webErrJson(T("无法启动 curl"));
    if (!p.waitForFinished(26000)) { p.kill(); p.waitForFinished(1000); return webErrJson(T("搜索超时")); }
    const QByteArray out = p.readAllStandardOutput();
    const QString err = QString::fromUtf8(p.readAllStandardError()).trimmed();
    if (p.exitCode() != 0)
        return webErrJson(T("搜索失败：") + (err.isEmpty() ? QStringLiteral("curl exit %1").arg(p.exitCode()) : err.left(300)));
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(out, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject())
        return webErrJson(T("搜索失败：SearXNG 未返回 JSON（需在服务配置 search.formats 中加入 json）。"));
    const QJsonArray rs = doc.object().value(QStringLiteral("results")).toArray();
    QJsonArray results;
    for (int i = 0; i < rs.size() && i < n; ++i) {
        const QJsonObject it = rs.at(i).toObject();
        results.append(QJsonObject{{QStringLiteral("title"), it.value(QStringLiteral("title")).toString()},
                                   {QStringLiteral("url"), it.value(QStringLiteral("url")).toString()},
                                   {QStringLiteral("snippet"), it.value(QStringLiteral("content")).toString().left(400)}});
    }
    QJsonArray unresponsive;
    for (const QJsonValue &uv : doc.object().value(QStringLiteral("unresponsive_engines")).toArray()) {
        const QJsonArray ua = uv.toArray();
        if (!ua.isEmpty()) unresponsive.append(ua.at(0).toString());
    }
    return webOkJson(QJsonObject{{QStringLiteral("query"), q},
                                 {QStringLiteral("results"), results},
                                 {QStringLiteral("unresponsive_engines"), unresponsive}});
}

static QString webFetchResultJson(const QString &url, int maxChars)
{
    if (!webToolsEnabled()) return webErrJson(T("联网抓取未启用（services.linghu.webSearch 已关闭）。"));
    const QString u = url.trimmed();
    if (u.isEmpty()) return webErrJson(T("url 为空"));
    if (!u.startsWith(QStringLiteral("http://")) && !u.startsWith(QStringLiteral("https://")))
        return webErrJson(T("只支持 http/https URL"));
    const int n = qBound(500, maxChars, 20000);
    QProcess p;
    p.start(curlBin(), {QStringLiteral("-fsSL"), QStringLiteral("-m"), QStringLiteral("25"),
                        QStringLiteral("--max-filesize"), QStringLiteral("2000000"),
                        QStringLiteral("-A"), QStringLiteral("Mozilla/5.0 (Linghu assistant)"), u});
    if (!p.waitForStarted(2000)) return webErrJson(T("无法启动 curl"));
    if (!p.waitForFinished(26000)) { p.kill(); p.waitForFinished(1000); return webErrJson(T("抓取超时")); }
    const QString err = QString::fromUtf8(p.readAllStandardError()).trimmed();
    if (p.exitCode() != 0)
        return webErrJson(T("抓取失败：") + (err.isEmpty() ? QStringLiteral("curl exit %1").arg(p.exitCode()) : err.left(300)));
    const QString raw = QString::fromUtf8(p.readAllStandardOutput());
    const QString text = htmlToText(raw);
    return webOkJson(QJsonObject{{QStringLiteral("url"), u},
                                 {QStringLiteral("text"), text.left(n)},
                                 {QStringLiteral("truncated"), text.size() > n}});
}

// ================= 玲狐小姐工具调用（P3：对应 NovaPaw 的 file_io / shell / 技能 等） =================
static QJsonArray assistantToolsSchema()
{
    auto fn = [](const QString &name, const QString &desc, const QJsonObject &props, const QJsonArray &required) {
        QJsonObject params{{QStringLiteral("type"), QStringLiteral("object")},
                           {QStringLiteral("properties"), props}};
        if (!required.isEmpty()) params.insert(QStringLiteral("required"), required);
        QJsonObject f{{QStringLiteral("name"), name}, {QStringLiteral("description"), desc}, {QStringLiteral("parameters"), params}};
        return QJsonObject{{QStringLiteral("type"), QStringLiteral("function")}, {QStringLiteral("function"), f}};
    };
    auto str = [](const QString &d) { return QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}, {QStringLiteral("description"), d}}; };
    auto num = [](const QString &d) { return QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}, {QStringLiteral("description"), d}}; };
    QJsonArray out;
    out.append(fn(QStringLiteral("get_current_time"), T("获取当前日期与时间（含时区）。"), QJsonObject{}, QJsonArray{}));
    out.append(fn(QStringLiteral("file_read"), T("读取一个本地文本文件（最多 400 行）。路径可用 ~ 开头或绝对路径；相对路径以 home 为基准。"),
                  QJsonObject{{QStringLiteral("path"), str(T("文件路径"))},
                              {QStringLiteral("offset"), num(T("起始行号（1 起，默认 1）"))},
                              {QStringLiteral("limit"), num(T("最多读取行数（默认 200，最大 400）"))}},
                  QJsonArray{QStringLiteral("path")}));
    out.append(fn(QStringLiteral("file_list"), T("列出一个目录的条目（名称、类型、大小）。默认 home。"),
                  QJsonObject{{QStringLiteral("path"), str(T("目录路径（默认 home）"))}}, QJsonArray{}));
    out.append(fn(QStringLiteral("file_write"), T("把文本写入本地文件（覆盖或新建）。需要用户确认。"),
                  QJsonObject{{QStringLiteral("path"), str(T("文件路径"))},
                              {QStringLiteral("content"), str(T("要写入的文本"))}},
                  QJsonArray{QStringLiteral("path"), QStringLiteral("content")}));
    out.append(fn(QStringLiteral("shell_exec"), T("在本地运行一条 shell 命令并返回输出。需要用户确认。"),
                  QJsonObject{{QStringLiteral("command"), str(T("要执行的命令"))},
                              {QStringLiteral("timeout_ms"), num(T("超时毫秒（默认 10000，最大 30000）"))}},
                  QJsonArray{QStringLiteral("command")}));
    out.append(fn(QStringLiteral("load_skill"), T("加载一个本地技能的 SKILL.md 正文（/etc/linghu/skills、/etc/linghu/nixos-skills、~/.local/share/linghu/skills）。"),
                  QJsonObject{{QStringLiteral("name"), str(T("技能名"))}}, QJsonArray{QStringLiteral("name")}));
    out.append(fn(QStringLiteral("device_state"), T("读取口袋玲珑设备状态快照（linghud state.get：温度/功耗/风扇/模式等）。"), QJsonObject{}, QJsonArray{}));
    out.append(fn(QStringLiteral("memory_note"), T("把一条事实/偏好/待办追加写入长期记忆（~/.local/share/linghu/assistant/MEMORY.md）。"), QJsonObject{{QStringLiteral("text"), str(T("要记住的内容"))}}, QJsonArray{QStringLiteral("text")}));
    out.append(fn(QStringLiteral("memory_search"), T("在长期记忆 MEMORY.md 里按关键词检索（不区分大小写）。"), QJsonObject{{QStringLiteral("query"), str(T("关键词"))}}, QJsonArray{QStringLiteral("query")}));
    QJsonObject taskArr{{QStringLiteral("type"), QStringLiteral("array")},
                        {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                        {QStringLiteral("description"), T("子任务清单（字符串数组）")}};
    QJsonObject boolProp{{QStringLiteral("type"), QStringLiteral("boolean")}, {QStringLiteral("description"), T("是否标记为完成")}};
    out.append(fn(QStringLiteral("goal_set"), T("建立/重置本次任务的目标与子任务清单（多步任务时调用）。"),
                  QJsonObject{{QStringLiteral("title"), str(T("目标文字"))}, {QStringLiteral("tasks"), taskArr}},
                  QJsonArray{QStringLiteral("title")}));
    out.append(fn(QStringLiteral("goal_update"), T("更新当前目标：改标题/子任务、设置已完成数、或标记完成。"),
                  QJsonObject{{QStringLiteral("title"), str(T("目标文字"))},
                              {QStringLiteral("tasks"), taskArr},
                              {QStringLiteral("completed"), num(T("已完成子任务数"))},
                              {QStringLiteral("done"), boolProp}},
                  QJsonArray{}));
    QJsonObject optArr{{QStringLiteral("type"), QStringLiteral("array")},
                       {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                       {QStringLiteral("description"), T("可选项（可选，最多 6 个）")}};
    out.append(fn(QStringLiteral("ask_user_question"),
                  T("向用户提出一个问题并等待回答。可选提供选项（用户也可自行输入或跳过）。"),
                  QJsonObject{{QStringLiteral("question"), str(T("要问的问题"))}, {QStringLiteral("options"), optArr}},
                  QJsonArray{QStringLiteral("question")}));
    if (webToolsEnabled()) {
        out.append(fn(QStringLiteral("web_search"),
                      T("用本地 SearXNG 元搜索在互联网上搜索（返回标题、URL 与摘要）。"),
                      QJsonObject{{QStringLiteral("query"), str(T("搜索关键词"))},
                                  {QStringLiteral("limit"), num(T("最多返回几条（默认 5，最大 10）"))}},
                      QJsonArray{QStringLiteral("query")}));
        out.append(fn(QStringLiteral("web_fetch"),
                      T("抓取一个网页并提取正文文本（截断）。"),
                      QJsonObject{{QStringLiteral("url"), str(T("网页 URL（http/https）"))},
                                  {QStringLiteral("max_chars"), num(T("最多返回字符数（默认 6000，最大 20000）"))}},
                      QJsonArray{QStringLiteral("url")}));
    }
    return out;
}

static QString expandUserPath(const QString &p)
{
    if (p.isEmpty()) return QDir::homePath();
    QString s = p;
    if (s == QStringLiteral("~")) s = QDir::homePath();
    else if (s.startsWith(QStringLiteral("~/"))) s = QDir::homePath() + s.mid(1);
    if (QDir::isRelativePath(s)) s = QDir::homePath() + QLatin1Char('/') + s;
    return QDir::cleanPath(s);
}

static QString bashBin()
{
    const QString p = QStringLiteral("/run/current-system/sw/bin/bash");
    if (QFileInfo::exists(p)) return p;
    return QStringLiteral("bash");
}

// ================= 玲狐小姐会话页：头像与消息条目（GPT 设计师规范 2026-12-28） =================
enum class AvatarSource { AccountIcon, AccountFile, FaceIcon, Face, Mark, Missing };

struct AvatarResult
{
    QImage image;
    AvatarSource source = AvatarSource::Missing;
};

static QColor mixColor(const QColor &a, const QColor &b, qreal t)
{
    const qreal u = 1.0 - t;
    return QColor::fromRgbF(a.redF() * u + b.redF() * t,
                            a.greenF() * u + b.greenF() * t,
                            a.blueF() * u + b.blueF() * t);
}

// 读一个人像候选文件：按内容识别格式、自动方向、限制体积/尺寸，居中裁方缩到 targetPixels；失败返回 false。
static bool loadAccountPhoto(const QString &path, int targetPixels, QImage *out)
{
    if (targetPixels <= 0 || path.isEmpty()) return false;
    const QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile()) return false;   // 解析符号链接；目录/断链/设备跳过
    if (fi.size() <= 0 || fi.size() > 64LL * 1024 * 1024) return false;
    QImageReader rd(path);
    rd.setAutoTransform(true);
    rd.setDecideFormatFromContent(true);
    const QSize sz = rd.size();
    if (sz.isValid() && (qint64(sz.width()) * qint64(sz.height()) > 100LL * 1024 * 1024)) return false;
    QImage img = rd.read();
    if (img.isNull()) return false;
    if (img.width() > 4096 || img.height() > 4096)
        img = img.scaled(4096, 4096, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    const int side = qMin(img.width(), img.height());
    if (side <= 0) return false;
    QImage sq = img.copy((img.width() - side) / 2, (img.height() - side) / 2, side, side);
    if (sq.width() != targetPixels || sq.height() != targetPixels)
        sq = sq.scaled(targetPixels, targetPixels, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    *out = sq;
    return true;
}

// 解析顺序（首个真正解码成功的胜出）：AccountsService users/<user> Icon= → icons/<user> → ~/.face.icon → ~/.face → 透明字标。
static AvatarResult resolveAvatar(const QString &login, const QString &home, const QString &accountsRoot, int targetPixels)
{
    AvatarResult r;
    auto tryPath = [&](const QString &p) -> bool {
        QImage img;
        if (!loadAccountPhoto(p, targetPixels, &img)) return false;
        r.image = img;
        return true;
    };
    if (!login.isEmpty() && !accountsRoot.isEmpty()) {
        QSettings s(accountsRoot + QStringLiteral("/users/") + login, QSettings::IniFormat);
        s.beginGroup(QStringLiteral("User"));
        const QString icon = s.value(QStringLiteral("Icon")).toString();
        s.endGroup();
        if (icon.startsWith(QLatin1Char('/')) && tryPath(icon)) { r.source = AvatarSource::AccountIcon; return r; }
        if (tryPath(accountsRoot + QStringLiteral("/icons/") + login)) { r.source = AvatarSource::AccountFile; return r; }
    }
    if (!home.isEmpty()) {
        if (tryPath(home + QStringLiteral("/.face.icon"))) { r.source = AvatarSource::FaceIcon; return r; }
        if (tryPath(home + QStringLiteral("/.face"))) { r.source = AvatarSource::Face; return r; }
    }
    r.source = AvatarSource::Mark;
    return r;
}

// 当前真实 UID 的账户（getpwuid_r）；解析失败时才按 $USER 反查并核对同 UID。
static QString currentLogin(QString *homeOut)
{
    const uid_t uid = getuid();
    struct passwd pwd;
    struct passwd *res = nullptr;
    char buf[16384];
    if (getpwuid_r(uid, &pwd, buf, sizeof(buf), &res) == 0 && res != nullptr) {
        if (homeOut) *homeOut = QString::fromLocal8Bit(res->pw_dir);
        return QString::fromLocal8Bit(res->pw_name);
    }
    const QByteArray envUser = qgetenv("USER");
    if (!envUser.isEmpty()) {
        struct passwd *p2 = nullptr;
        if (getpwnam_r(envUser.constData(), &pwd, buf, sizeof(buf), &p2) == 0 && p2 != nullptr && p2->pw_uid == uid) {
            if (homeOut) *homeOut = QString::fromLocal8Bit(p2->pw_dir);
            return QString::fromLocal8Bit(p2->pw_name);
        }
    }
    if (homeOut) homeOut->clear();
    return QString();
}

static QPixmap svgResourcePixmap(const QString &resPath, int logicalSide, qreal dpr)
{
    const int px = qMax(1, int(std::ceil(logicalSide * dpr)));
    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QFile f(resPath);
    if (!f.open(QIODevice::ReadOnly)) return pm;
    QSvgRenderer r(f.readAll());
    if (!r.isValid()) return pm;
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    r.render(&p, QRectF(0, 0, px, px));
    p.end();
    pm.setDevicePixelRatio(dpr);
    return pm;
}

// 助手头像 = 应用 LOGO（深底圆角 linghu-mark-app.svg，原样等比绘制，不再圆切/染色）。
static QPixmap assistantAvatarPixmap(int logicalSide, qreal dpr)
{
    return svgResourcePixmap(shareFile(QStringLiteral("linghu-mark-app.svg")), logicalSide, dpr);
}

// 用户无照片时的 fallback = 无背景版 LOGO（透明底 linghu-mark.svg，同尺寸完整绘制）。
static QPixmap markAvatarPixmap(int logicalSide, qreal dpr)
{
    return svgResourcePixmap(shareFile(QStringLiteral("linghu-mark.svg")), logicalSide, dpr);
}

// 账户照片：等比填满、居中裁方（resolveAvatar 已裁方）、抗锯齿圆形遮罩。
static QPixmap circularPhotoPixmap(const QImage &src, int logicalSide, qreal dpr)
{
    if (src.isNull()) return {};
    const int px = qMax(1, int(std::ceil(logicalSide * dpr)));
    const QImage img = src.scaled(px, px, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath path;
    path.addEllipse(QRectF(0, 0, px, px));
    p.setClipPath(path);
    p.drawImage(0, 0, img);
    p.end();
    pm.setDevicePixelRatio(dpr);
    return pm;
}

// 消息气泡：自绘圆角 12 + 1px 边框（助手 = Base 叠 Text 6%、边 Mid；我 = Base 叠 Highlight 12%、边 Highlight 35%）。
class ChatBubble : public QWidget
{
public:
    explicit ChatBubble(bool mine, QWidget *parent = nullptr) : QWidget(parent), m_mine(mine)
    {
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QColor fill, edge;
        if (m_mine) {
            fill = Tok::qc(Tok::SurfaceSelected);
            edge = Tok::qc(Tok::Violet);
        } else {
            fill = Tok::qc(Tok::Bg2);
            edge = Tok::qc(Tok::BorderSubtle);
        }
        p.setPen(QPen(edge, 1));
        p.setBrush(fill);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 12, 12);
    }
private:
    bool m_mine = false;
};

// 消息条目：头像槽 36×36 + 署名 + 气泡；助手在左、我在右（镜像）。头像与气泡首行对齐。
class ChatMessageRow : public QWidget
{
public:
    ChatMessageRow(bool mine, const QString &who, const QString &text, const QPixmap &avatar, QWidget *parent = nullptr)
        : QWidget(parent), m_mine(mine)
    {
        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(10);
        avatarLabel = new QLabel;
        avatarLabel->setFixedSize(36, 36);
        avatarLabel->setAlignment(Qt::AlignCenter);
        if (!avatar.isNull()) avatarLabel->setPixmap(avatar);
        else avatarLabel->setText(mine ? T("我") : T("玲"));
        avatarLabel->setAccessibleName(mine ? T("我的头像") : T("玲狐小姐头像"));
        nameLabel = new QLabel(who);
        QFont nf = nameLabel->font();
        nf.setBold(true);
        nameLabel->setFont(nf);
        auto *col = new QVBoxLayout;
        col->setContentsMargins(0, 0, 0, 0);
        col->setSpacing(4);
        bubble = new ChatBubble(mine);
        auto *bl = new QVBoxLayout(bubble);
        bl->setContentsMargins(14, 10, 14, 10);
        bl->setSpacing(6);
        thinkToggle = new QPushButton(T("思考过程 ▸"));
        thinkToggle->setFlat(true);
        thinkToggle->setStyleSheet(QStringLiteral("text-align: left; color: %1; border: none; background: transparent;").arg(Tok::qs(Tok::TextMuted)));
        thinkToggle->setVisible(false);
        thinkLabel = new QLabel;
        thinkLabel->setTextFormat(Qt::PlainText);
        thinkLabel->setWordWrap(true);
        thinkLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        thinkLabel->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::TextMuted)));
        thinkLabel->setVisible(false);
        QObject::connect(thinkToggle, &QPushButton::clicked, [this]() {
            const bool show = !thinkLabel->isVisible();
            thinkLabel->setVisible(show);
            thinkToggle->setText(show ? T("思考过程 ▾") : T("思考过程 ▸"));
            thinkToggle->setAccessibleName(show ? T("收起思考过程") : T("展开思考过程"));
        });
        bl->addWidget(thinkToggle, 0, Qt::AlignLeft);
        bl->addWidget(thinkLabel);
        textLabel = new QLabel;
        textLabel->setTextFormat(Qt::PlainText);
        textLabel->setWordWrap(true);
        textLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        textLabel->setText(text);
        bl->addWidget(textLabel);
        metaLabel = new QLabel;
        metaLabel->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::TextMuted)));
        metaLabel->setVisible(false);
        auto *avatarCol = new QVBoxLayout;
        avatarCol->setContentsMargins(0, 0, 0, 0);
        avatarCol->setSpacing(0);
        avatarCol->addSpacing(nameLabel->sizeHint().height() + 4);
        avatarCol->addWidget(avatarLabel);
        avatarCol->addStretch(1);
        if (mine) {
            col->addWidget(nameLabel, 0, Qt::AlignRight);
            col->addWidget(bubble, 0, Qt::AlignRight);
            col->addWidget(metaLabel, 0, Qt::AlignRight);
            row->addStretch(1);
            row->addLayout(col);
            row->addLayout(avatarCol);
        } else {
            col->addWidget(nameLabel, 0, Qt::AlignLeft);
            col->addWidget(bubble, 0, Qt::AlignLeft);
            col->addWidget(metaLabel, 0, Qt::AlignLeft);
            row->addLayout(avatarCol);
            row->addLayout(col);
            row->addStretch(1);
        }
    }
    void setText(const QString &t) { textLabel->setText(t); }
    void appendText(const QString &t) { if (!t.isEmpty()) textLabel->setText(textLabel->text() + t); }
    void setThink(const QString &t) {
        thinkLabel->setText(t);
        if (!t.isEmpty()) {
            thinkToggle->setVisible(true);
            thinkLabel->setVisible(true);
            thinkToggle->setText(T("思考过程 ▾"));
        }
    }
    void appendThink(const QString &t) {
        if (t.isEmpty()) return;
        thinkLabel->setText(thinkLabel->text() + t);
        if (!thinkToggle->isVisible()) {
            thinkToggle->setVisible(true);
            thinkLabel->setVisible(true);
            thinkToggle->setText(T("思考过程 ▾"));
            thinkToggle->setAccessibleName(T("收起思考过程"));
        }
    }
    // 完成时自动收起思考过程为一行摘要（仍可点开）。
    void finishThink() {
        if (thinkLabel->text().trimmed().isEmpty()) return;
        thinkLabel->setVisible(false);
        thinkToggle->setVisible(true);
        thinkToggle->setText(T("思考过程 ▸"));
        thinkToggle->setAccessibleName(T("展开思考过程"));
    }
    void setMeta(const QString &t) { metaLabel->setText(t); metaLabel->setVisible(!t.isEmpty()); }
    void setMaxTextWidth(int w) { textLabel->setMaximumWidth(qMax(120, w)); }
    QLabel *avatarLabel = nullptr;
    QLabel *nameLabel = nullptr;
    QLabel *textLabel = nullptr;
    QLabel *thinkLabel = nullptr;
    QLabel *metaLabel = nullptr;
    QPushButton *thinkToggle = nullptr;
    ChatBubble *bubble = nullptr;
private:
    bool m_mine = false;
};
// 消息滚动区：宽高变化时回调（重排气泡宽度与输入框行数）。
// ================= 工具调用卡片（评审 v1：bg1 细边、名称+状态+参数/结果分段、等宽可复制） =================
class ToolCard : public QFrame
{
public:
    ToolCard(const QString &name, const QString &args, QWidget *parent = nullptr)
        : QFrame(parent)
    {
        setObjectName("toolCard");
        setStyleSheet(QStringLiteral("QFrame#toolCard { background-color: %1; border: 1px solid %2; border-radius: 12px; }").arg(Tok::qs(Tok::Bg1), Tok::qs(Tok::BorderSubtle)));
        auto *v = new QVBoxLayout(this);
        v->setContentsMargins(12, 10, 12, 10);
        v->setSpacing(6);
        auto *h = new QHBoxLayout;
        h->setSpacing(8);
        auto *nm = new QLabel(T("工具 · %1").arg(name));
        QFont nf = nm->font();
        nf.setBold(true);
        nm->setFont(nf);
        nm->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(Tok::qs(Tok::TextPrimary)));
        h->addWidget(nm);
        m_status = new QLabel(T("执行中…"));
        m_status->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(Tok::qs(Tok::Info)));
        h->addWidget(m_status);
        h->addStretch(1);
        m_toggle = new QPushButton(T("收起 ▾"));
        m_toggle->setFlat(true);
        m_toggle->setStyleSheet(QStringLiteral("border: none; background: transparent; color: %1;").arg(Tok::qs(Tok::TextMuted)));
        m_toggle->setVisible(false);
        h->addWidget(m_toggle);
        QObject::connect(m_toggle, &QPushButton::clicked, [this]() {
            const bool show = !m_args->isVisible();
            m_args->setVisible(show);
            m_result->setVisible(show && !m_result->text().isEmpty());
            m_toggle->setText(show ? T("收起 ▾") : T("展开 ▸"));
            m_toggle->setAccessibleName(show ? T("收起工具详情") : T("展开工具详情"));
        });
        v->addLayout(h);
        m_args = new QLabel(T("参数  ") + args);
        m_args->setWordWrap(true);
        m_args->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_args->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent; font-family: monospace;").arg(Tok::qs(Tok::TextSecondary)));
        v->addWidget(m_args);
        m_result = new QLabel;
        m_result->setWordWrap(true);
        m_result->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_result->setVisible(false);
        m_result->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent; font-family: monospace;").arg(Tok::qs(Tok::TextSecondary)));
        v->addWidget(m_result);
    }
    void setResult(const QString &result, const QString &status, const char *statusHex)
    {
        m_status->setText(status);
        m_status->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(Tok::qs(statusHex)));
        const QString shown = result.length() > 64000 ? result.left(64000) + T("\n…（仅显示前 64000 字符）") : result;
        m_result->setText(T("结果  ") + shown);
        m_failed = (status == T("失败") || status == T("已拒绝"));
        m_toggle->setVisible(true);
        // 完成后也不折叠：直接显示参数与结果（手动收起/展开仍可）
        m_args->setVisible(true);
        m_result->setVisible(true);
        m_toggle->setText(T("收起 ▾"));
        m_toggle->setAccessibleName(T("收起工具详情"));
    }
    bool failed() const { return m_failed; }
private:
    QLabel *m_status = nullptr;
    QLabel *m_args = nullptr;
    QLabel *m_result = nullptr;
    QPushButton *m_toggle = nullptr;
    bool m_failed = false;
};

// 过程分组（v4）：多次成功工具调用合并成一行，展开显示各自的工具卡。
class ProcessGroupCard : public QFrame
{
public:
    ProcessGroupCard(int count, bool withThink, QWidget *parent = nullptr) : QFrame(parent)
    {
        setObjectName("toolCard");
        setStyleSheet(QStringLiteral("QFrame#toolCard { background-color: %1; border: 1px solid %2; border-radius: 12px; }").arg(Tok::qs(Tok::Bg1), Tok::qs(Tok::BorderSubtle)));
        auto *v = new QVBoxLayout(this);
        v->setContentsMargins(12, 8, 12, 8);
        v->setSpacing(6);
        auto *h = new QHBoxLayout;
        h->setSpacing(8);
        auto *nm = new QLabel(withThink ? T("思考过程 · %1 次工具调用").arg(count) : T("%1 次工具调用").arg(count));
        QFont nf = nm->font();
        nf.setBold(true);
        nm->setFont(nf);
        nm->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(Tok::qs(Tok::TextPrimary)));
        h->addWidget(nm, 1);
        m_toggle = new QPushButton(T("收起 ▾"));
        m_toggle->setFlat(true);
        m_toggle->setStyleSheet(QStringLiteral("border: none; background: transparent; color: %1;").arg(Tok::qs(Tok::TextMuted)));
        m_toggle->setAccessibleName(T("收起工具过程"));
        h->addWidget(m_toggle);
        v->addLayout(h);
        m_body = new QWidget;
        m_bodyLay = new QVBoxLayout(m_body);
        m_bodyLay->setContentsMargins(0, 0, 0, 0);
        m_bodyLay->setSpacing(6);
        m_body->setVisible(true);   /* 默认展开：执行/完成时都能看到详情 */
        v->addWidget(m_body);
        QObject::connect(m_toggle, &QPushButton::clicked, [this]() {
            const bool show = !m_body->isVisible();
            m_body->setVisible(show);
            m_toggle->setText(show ? T("收起 ▾") : T("展开 ▸"));
            m_toggle->setAccessibleName(show ? T("收起工具过程") : T("展开工具过程"));
        });
    }
    void addChild(QWidget *w) { m_bodyLay->addWidget(w); }
private:
    QWidget *m_body = nullptr;
    QVBoxLayout *m_bodyLay = nullptr;
    QPushButton *m_toggle = nullptr;
};

// 行级 diff 计数（LCS；文件太大时退化为行数差）。
static void lineDiffCounts(const QString &oldText, const QString &newText, int *added, int *removed)
{
    const QStringList a = oldText.isEmpty() ? QStringList() : oldText.split(QLatin1Char('\n'));
    const QStringList b = newText.isEmpty() ? QStringList() : newText.split(QLatin1Char('\n'));
    const int n = a.size(), mm = b.size();
    if (n > 1500 || mm > 1500) { const int d = mm - n; *added = qMax(0, d); *removed = qMax(0, -d); return; }
    std::vector<int> prev(mm + 1, 0), cur(mm + 1, 0);
    for (int i = 1; i <= n; ++i) {
        for (int j = 1; j <= mm; ++j)
            cur[j] = a[i - 1] == b[j - 1] ? prev[j - 1] + 1 : qMax(prev[j], cur[j - 1]);
        prev.swap(cur);
    }
    const int lcs = prev[mm];
    *added = mm - lcs;
    *removed = n - lcs;
}

// 已编辑/生成的文件列表卡片：一段回复内 file_write 的路径与 ±行数。
class FileChangeCard : public QFrame
{
public:
    FileChangeCard(const QJsonArray &files, bool shellUnknown, QWidget *parent = nullptr) : QFrame(parent)
    {
        setObjectName("toolCard");
        setStyleSheet(QStringLiteral("QFrame#toolCard { background-color: %1; border: 1px solid %2; border-radius: 12px; }").arg(Tok::qs(Tok::Bg1), Tok::qs(Tok::BorderSubtle)));
        auto *v = new QVBoxLayout(this);
        v->setContentsMargins(12, 10, 12, 10);
        v->setSpacing(6);
        int totalAdded = 0, totalRemoved = 0;
        for (const QJsonValue &fv : files) {
            const QJsonObject f = fv.toObject();
            totalAdded += f.value(QStringLiteral("added")).toInt();
            totalRemoved += f.value(QStringLiteral("removed")).toInt();
        }
        auto *h = new QHBoxLayout;
        h->setSpacing(8);
        auto *nm = new QLabel(T("已编辑 %1 个文件").arg(files.size()));
        QFont nf = nm->font();
        nf.setBold(true);
        nm->setFont(nf);
        nm->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(Tok::qs(Tok::TextPrimary)));
        h->addWidget(nm);
        auto *sum = new QLabel(QStringLiteral("+%1 −%2").arg(totalAdded).arg(totalRemoved));
        sum->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(Tok::qs(Tok::TextMuted)));
        h->addWidget(sum);
        h->addStretch(1);
        auto *toggle = new QPushButton(T("展开 ▸"));
        toggle->setFlat(true);
        toggle->setStyleSheet(QStringLiteral("border: none; background: transparent; color: %1;").arg(Tok::qs(Tok::TextMuted)));
        h->addWidget(toggle);
        v->addLayout(h);
        auto *body = new QWidget;
        auto *bl = new QVBoxLayout(body);
        bl->setContentsMargins(0, 0, 0, 0);
        bl->setSpacing(4);
        for (const QJsonValue &fv : files) {
            const QJsonObject f = fv.toObject();
            auto *row = new QHBoxLayout;
            auto *path = new QLabel(f.value(QStringLiteral("path")).toString());
            path->setTextInteractionFlags(Qt::TextSelectableByMouse);
            path->setWordWrap(true);
            path->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(Tok::qs(Tok::TextSecondary)));
            row->addWidget(path, 1);
            auto *plus = new QLabel(QStringLiteral("+%1").arg(f.value(QStringLiteral("added")).toInt()));
            plus->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(Tok::qs(Tok::Success)));
            row->addWidget(plus);
            auto *minus = new QLabel(QStringLiteral("−%1").arg(f.value(QStringLiteral("removed")).toInt()));
            minus->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(Tok::qs(Tok::Error)));
            row->addWidget(minus);
            bl->addLayout(row);
        }
        if (shellUnknown) {
            auto *note = new QLabel(T("shell 命令的改动未计入"));
            note->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(Tok::qs(Tok::TextMuted)));
            bl->addWidget(note);
        }
        body->setVisible(false);
        v->addWidget(body);
        QObject::connect(toggle, &QPushButton::clicked, [body, toggle]() {
            const bool show = !body->isVisible();
            body->setVisible(show);
            toggle->setText(show ? T("收起 ▾") : T("展开 ▸"));
        });
    }
};

// 目标条（v4）：一行紧凑条（标题 + 状态/用时/子任务 + 4px 进度），整条可点/可聚焦，详情在弹层。
class GoalCard : public QFrame
{
public:
    explicit GoalCard(QWidget *parent = nullptr) : QFrame(parent)
    {
        setObjectName("toolCard");
        setStyleSheet(QStringLiteral("QFrame#toolCard { background-color: %1; border: 1px solid %2; border-radius: 12px; }").arg(Tok::qs(Tok::Bg1), Tok::qs(Tok::BorderSubtle)));
        setFocusPolicy(Qt::StrongFocus);
        auto *v = new QVBoxLayout(this);
        v->setContentsMargins(12, 8, 12, 8);
        v->setSpacing(4);
        auto *h = new QHBoxLayout;
        h->setSpacing(8);
        auto *tag = new QLabel(T("目标"));
        tag->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(Tok::qs(Tok::TextMuted)));
        h->addWidget(tag);
        m_title = new QLabel;
        QFont tf = m_title->font();
        tf.setBold(true);
        m_title->setFont(tf);
        m_title->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(Tok::qs(Tok::TextPrimary)));
        m_title->setMinimumWidth(0);
        m_title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        h->addWidget(m_title, 1);
        m_right = new QLabel;
        m_right->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(Tok::qs(Tok::TextMuted)));
        h->addWidget(m_right);
        v->addLayout(h);
        m_bar = new QProgressBar;
        m_bar->setTextVisible(false);
        m_bar->setFixedHeight(4);
        m_bar->setStyleSheet(QStringLiteral("QProgressBar { background: %1; border: none; border-radius: 2px; } QProgressBar::chunk { background: %2; border-radius: 2px; }").arg(Tok::qs(Tok::Bg2), Tok::qs(Tok::Cyan)));
        v->addWidget(m_bar);
        m_timer = new QTimer(this);
        m_timer->setInterval(1000);
        QObject::connect(m_timer, &QTimer::timeout, this, [this]() { updateElapsed(); });
        m_timer->start();
        setVisible(false);
    }
    void setGoal(const QJsonObject &g)
    {
        m_goal = g;
        const QString rawTitle = g.value(QStringLiteral("title")).toString();
        const QJsonArray tasks = g.value(QStringLiteral("tasks")).toArray();
        if (g.isEmpty() || (rawTitle.isEmpty() && tasks.isEmpty())) {
            setVisible(false);
            return;
        }
        m_titleFull = rawTitle.isEmpty() ? T("（未命名）") : rawTitle;
        int done = 0;
        for (const QJsonValue &tv : tasks) if (tv.toObject().value(QStringLiteral("done")).toBool()) ++done;
        m_total = tasks.size();
        m_done = done;
        m_finished = g.value(QStringLiteral("done")).toBool();
        m_bar->setRange(0, qMax(1, m_total));
        m_bar->setValue(m_finished ? m_total : done);
        m_bar->setVisible(m_total > 0);
        m_title->setText(m_titleFull);
        updateElapsed();
        setAccessibleName(T("目标：%1，%2，子任务已完成 %3 项，共 %4 项，查看详情")
                              .arg(m_titleFull, m_right->text()).arg(done).arg(m_total));
        setVisible(!m_titleFull.isEmpty());
    }
    void updateTitleText()
    {
        const QString el = m_title->fontMetrics().elidedText(m_titleFull, Qt::ElideRight, qMax(40, m_title->width()));
        if (el != m_title->text()) m_title->setText(el);
    }
    void updateElapsed()
    {
        if (m_goal.isEmpty()) return;
        const qint64 start = qint64(m_goal.value(QStringLiteral("createdAt")).toDouble());
        qint64 end = qint64(m_goal.value(QStringLiteral("doneAt")).toDouble());
        if (end <= 0) end = QDateTime::currentMSecsSinceEpoch();
        const qint64 sec = qMax<qint64>(0, end - start) / 1000;
        const QString dur = sec < 60 ? QStringLiteral("%1s").arg(sec) : QStringLiteral("%1m%2s").arg(sec / 60).arg(sec % 60);
        QString right = (m_finished ? T("已完成") : T("进行中")) + QStringLiteral(" · ") + (m_finished ? T("共用 %1").arg(dur) : T("已用 %1").arg(dur));
        if (m_total > 0) right += QStringLiteral(" · ") + T("子任务 %1/%2 ›").arg(m_done).arg(m_total);
        else right += QStringLiteral(" · ") + T("查看目标 ›");
        m_right->setText(right);
        setAccessibleName(T("目标：%1，%2，子任务已完成 %3 项，共 %4 项，查看详情")
                              .arg(m_titleFull, m_right->text()).arg(m_done).arg(m_total));
    }
    void openDetails()
    {
        if (m_goal.isEmpty()) return;
        QDialog dlg(this);
        dlg.setWindowTitle(T("目标详情"));
        dlg.setMinimumWidth(420);
        auto *dv = new QVBoxLayout(&dlg);
        dv->setContentsMargins(16, 14, 16, 14);
        dv->setSpacing(8);
        auto *ttl = new QLabel(m_titleFull);
        QFont f = ttl->font();
        f.setBold(true);
        ttl->setFont(f);
        ttl->setWordWrap(true);
        ttl->setTextInteractionFlags(Qt::TextSelectableByMouse);
        dv->addWidget(ttl);
        auto *meta = new QLabel(m_right->text());
        meta->setWordWrap(true);
        dv->addWidget(meta);
        const QJsonArray tasks = m_goal.value(QStringLiteral("tasks")).toArray();
        if (!tasks.isEmpty()) {
            auto *sa = new QScrollArea;
            sa->setWidgetResizable(true);
            sa->setFrameShape(QFrame::NoFrame);
            sa->setMaximumHeight(240);
            auto *inner = new QWidget;
            auto *il = new QVBoxLayout(inner);
            il->setContentsMargins(0, 0, 0, 0);
            il->setSpacing(4);
            for (const QJsonValue &tv : tasks) {
                const QJsonObject t = tv.toObject();
                const bool d = t.value(QStringLiteral("done")).toBool();
                auto *row = new QLabel(QStringLiteral("%1 %2").arg(d ? QStringLiteral("✓") : QStringLiteral("○"), t.value(QStringLiteral("title")).toString()));
                row->setWordWrap(true);
                row->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(d ? Tok::TextMuted : Tok::TextSecondary)));
                il->addWidget(row);
            }
            il->addStretch(1);
            sa->setWidget(inner);
            dv->addWidget(sa);
        }
        auto *row = new QHBoxLayout;
        row->addStretch(1);
        auto *close = new QPushButton(T("关闭"));
        close->setAutoDefault(false);
        row->addWidget(close);
        dv->addLayout(row);
        QObject::connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
        dlg.exec();
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton) openDetails();
        QFrame::mouseReleaseEvent(e);
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter || e->key() == Qt::Key_Space) {
            openDetails();
            e->accept();
            return;
        }
        QFrame::keyPressEvent(e);
    }
    void resizeEvent(QResizeEvent *e) override
    {
        QFrame::resizeEvent(e);
        updateTitleText();
    }
    QLabel *m_title = nullptr;
    QLabel *m_right = nullptr;
    QProgressBar *m_bar = nullptr;
    QTimer *m_timer = nullptr;
    QJsonObject m_goal;
    QString m_titleFull;
    int m_total = 0;
    int m_done = 0;
    bool m_finished = false;
};

// 页面栈：高度按当前页的 sizeHint 计算（QStackedWidget 默认取所有页的最大值，
// 短页 p3 无线热点 / p5 虚拟屏幕会跟着长页一起留出长滚动条）。
class PageStack : public QStackedWidget
{
public:
    using QStackedWidget::QStackedWidget;
    QSize sizeHint() const override
    {
        if (QWidget *w = currentWidget()) return w->sizeHint();
        return QStackedWidget::sizeHint();
    }
    QSize minimumSizeHint() const override
    {
        if (QWidget *w = currentWidget()) return w->minimumSizeHint();
        return QStackedWidget::minimumSizeHint();
    }
};

class ChatScroll : public QScrollArea
{
public:
    std::function<void()> onResize;
protected:
    void resizeEvent(QResizeEvent *e) override
    {
        QScrollArea::resizeEvent(e);
        if (onResize) onResize();
    }
};

// 输入编辑器：Shift+Enter（含小键盘）发送，Enter 换行（忽略自动重复）；输入法组字期间不触发发送。
class ChatInput : public QPlainTextEdit
{
public:
    std::function<void()> onSubmit;
    explicit ChatInput(QWidget *parent = nullptr) : QPlainTextEdit(parent) {}
    void inputMethodEvent(QInputMethodEvent *e) override
    {
        m_composing = !e->preeditString().isEmpty();
        QPlainTextEdit::inputMethodEvent(e);
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        const bool enter = e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter;
        if (enter && (e->modifiers() & Qt::ShiftModifier) && !m_composing) {
            if (!e->isAutoRepeat()) { if (onSubmit) onSubmit(); }
            e->accept();
            return;
        }
        QPlainTextEdit::keyPressEvent(e);
    }
private:
    bool m_composing = false;
};

// 提问弹层（v4）：Esc / 关窗统一走 onSkip 入口（由调用方决定直接跳过或进入确认态）。
class AskDialog : public QDialog
{
public:
    std::function<void()> onSkip;
    explicit AskDialog(QWidget *parent = nullptr) : QDialog(parent) {}
    void keyPressEvent(QKeyEvent *e) override
    {
        if (e->key() == Qt::Key_Escape) {
            if (onSkip) onSkip();
            e->accept();
            return;
        }
        QDialog::keyPressEvent(e);
    }
    void closeEvent(QCloseEvent *e) override
    {
        if (onSkip) { onSkip(); e->ignore(); return; }
        QDialog::closeEvent(e);
    }
};

static QHash<QString, QString> g_i18n;

static QString i18nLookup(const QString &key)
{
    if (g_i18n.isEmpty()) return key;
    const auto it = g_i18n.constFind(key);
    return it == g_i18n.constEnd() ? key : it.value();
}

QString T(const char *src)
{
    return i18nLookup(QString::fromUtf8(src));
}

static void loadI18n(const QString &lang)
{
    g_i18n.clear();
    if (lang.isEmpty() || lang == QStringLiteral("zh")) return;
    const QString p = shareFile(QStringLiteral("i18n/") + lang + QStringLiteral(".json"));
    if (p.isEmpty()) return;
    QFile f(p);
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = o.begin(); it != o.end(); ++it)
        if (it.value().isString() && !it.value().toString().isEmpty()) g_i18n.insert(it.key(), it.value().toString());
}

// ── 声明式禁用通用页（2026-12-29，GPT 设计师方案）──────────────────────────
// 一个实例服务所有组件：结构固定，内容通过 DeclaredDisabledSpec 替换。
struct DeclaredDisabledSpec {
    QString componentId;
    QString pageTitle;
    QString iconKey;
    QString statusText;
    QString summary;
    QString optionPath;
    QString applyHint;
    QString note;
    std::function<int()> recheck;   // 1 已恢复 / 0 仍禁用 / -1 无法判断
};

class DeclarativelyDisabledPage : public QWidget
{
public:
    explicit DeclarativelyDisabledPage(QWidget *parent = nullptr) : QWidget(parent)
    {
        auto *lay = new QVBoxLayout(this);
        lay->setContentsMargins(24, 24, 24, 24);
        lay->setSpacing(8);

        auto *head = new QHBoxLayout;
        head->setSpacing(8);
        m_icon = new QLabel;
        m_icon->setFixedSize(24, 24);
        m_icon->setAlignment(Qt::AlignCenter);
        head->addWidget(m_icon, 0, Qt::AlignVCenter);
        m_title = mkLabel(QString(), "title");
        head->addWidget(m_title, 0, Qt::AlignVCenter);
        head->addStretch(1);
        lay->addLayout(head);

        m_status = mkLabel(QString());
        m_status->setWordWrap(true);
        m_status->setStyleSheet(QStringLiteral("font-size:13pt; font-weight:600; color:%1;").arg(Tok::qs(Tok::Info)));
        lay->addWidget(m_status);

        m_summary = mkLabel(QString(), "dim");
        m_summary->setWordWrap(true);
        m_summary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        lay->addWidget(m_summary);
        lay->addSpacing(8);

        auto *card = new QFrame;
        card->setObjectName(QStringLiteral("disabledCard"));
        card->setStyleSheet(QStringLiteral("QFrame#disabledCard { background:%1; border:1px solid %2; border-radius:12px; }").arg(Tok::qs(Tok::Bg1), Tok::qs(Tok::BorderSubtle)));
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(16, 16, 16, 16);
        cl->setSpacing(8);
        cl->addWidget(mkLabel(QStringLiteral("如何重新启用"), "sub"));

        auto *howto = mkLabel(QStringLiteral("在 NixOS 系统配置中，将原有选项改为以下值。如果已经有这项配置，请直接修改，不要重复添加。"), "dim");
        howto->setWordWrap(true);
        howto->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        cl->addWidget(howto);

        m_code = new QPlainTextEdit;
        m_code->setObjectName(QStringLiteral("disabledConfig"));
        m_code->setReadOnly(true);
        m_code->setTabChangesFocus(true);
        m_code->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        m_code->setLineWrapMode(QPlainTextEdit::WidgetWidth);
        m_code->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        m_code->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_code->setAccessibleName(QStringLiteral("NixOS 启用配置，只读"));
        m_code->setFrameShape(QFrame::NoFrame);
        m_code->setStyleSheet(QStringLiteral("QPlainTextEdit#disabledConfig { background:%1; color:%2; border:2px solid %3; border-radius:8px; padding:8px; }").arg(Tok::qs(Tok::Bg2), Tok::qs(Tok::TextPrimary), Tok::qs(Tok::BorderControl)));
        cl->addWidget(m_code);

        m_actions = new QBoxLayout(QBoxLayout::LeftToRight);
        m_actions->setSpacing(8);
        m_copy = new QPushButton(QStringLiteral("复制配置"));
        m_copy->setObjectName(QStringLiteral("primary"));
        m_recheck = new QPushButton(QStringLiteral("重新检测"));
        m_actions->addWidget(m_copy);
        m_actions->addWidget(m_recheck);
        m_actions->addStretch(1);
        cl->addLayout(m_actions);

        m_feedback = mkLabel(QString());
        m_feedback->setWordWrap(true);
        m_feedback->setVisible(false);
        cl->addWidget(m_feedback);

        m_applyHint = mkLabel(QString(), "dim");
        m_applyHint->setWordWrap(true);
        m_applyHint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        cl->addWidget(m_applyHint);

        m_note = mkLabel(QString(), "dim");
        m_note->setWordWrap(true);
        m_note->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_note->setVisible(false);
        cl->addWidget(m_note);

        lay->addWidget(card, 0, Qt::AlignTop);
        lay->addStretch(1);

        connect(m_copy, &QPushButton::clicked, this, [this] {
            QGuiApplication::clipboard()->setText(m_codeText, QClipboard::Clipboard);
            const bool ok = QGuiApplication::clipboard()->text(QClipboard::Clipboard) == m_codeText;
            m_feedback->setVisible(true);
            m_feedback->setStyleSheet(QStringLiteral("color:%1;").arg(Tok::qs(ok ? Tok::Success : Tok::Error)));
            m_feedback->setText(ok ? QStringLiteral("已复制配置，系统设置未更改。") : QStringLiteral("未能复制，请选中上方配置手动复制。"));
        });
        connect(m_recheck, &QPushButton::clicked, this, [this] {
            if (!m_spec.recheck) return;
            m_recheck->setEnabled(false);
            m_feedback->setVisible(true);
            m_feedback->setStyleSheet(QStringLiteral("color:%1;").arg(Tok::qs(Tok::Info)));
            m_feedback->setText(QStringLiteral("正在重新检测…"));
            const int r = m_spec.recheck();
            m_recheck->setEnabled(true);
            if (r == 0) {
                m_feedback->setStyleSheet(QStringLiteral("color:%1;").arg(Tok::qs(Tok::Warning)));
                m_feedback->setText(QStringLiteral("配置仍为关闭，未检测到可用的替代实例。"));
            } else if (r < 0) {
                m_feedback->setStyleSheet(QStringLiteral("color:%1;").arg(Tok::qs(Tok::Warning)));
                m_feedback->setText(QStringLiteral("未能完成检测，暂时无法确认组件状态。"));
            }
        });
    }

    void setSpec(const DeclaredDisabledSpec &spec)
    {
        m_spec = spec;
        m_title->setText(spec.pageTitle);
        const QIcon ic = appIcon(spec.iconKey);
        m_icon->setVisible(!ic.isNull());
        if (!ic.isNull()) m_icon->setPixmap(ic.pixmap(24, 24));
        m_status->setText(spec.statusText);
        m_summary->setText(spec.summary);
        m_codeText = spec.optionPath + QStringLiteral(" = true;");
        m_code->setPlainText(m_codeText);
        m_applyHint->setText(spec.applyHint.isEmpty()
            ? QStringLiteral("保存后，按平时的方式应用系统配置，例如运行 nixos-rebuild switch，再回到这里点「重新检测」。")
            : spec.applyHint);
        m_note->setText(spec.note);
        m_note->setVisible(!spec.note.isEmpty());
        m_recheck->setVisible(static_cast<bool>(spec.recheck));
        m_feedback->setVisible(false);
        m_feedback->clear();
        QTimer::singleShot(0, this, [this] { updateCodeHeight(); });
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        const bool narrow = width() < 680;
        m_actions->setDirection(narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        m_copy->setSizePolicy(narrow ? QSizePolicy::Expanding : QSizePolicy::Fixed, QSizePolicy::Fixed);
        m_recheck->setSizePolicy(narrow ? QSizePolicy::Expanding : QSizePolicy::Fixed, QSizePolicy::Fixed);
        updateCodeHeight();
    }

private:
    void updateCodeHeight()
    {
        const int lineH = m_code->fontMetrics().lineSpacing();
        const int lines = qMax(1, m_code->document()->blockCount());
        m_code->setFixedHeight(qBound(2 * lineH + 16, lines * lineH + 24, 240));
    }

    DeclaredDisabledSpec m_spec;
    QString m_codeText;
    QLabel *m_icon = nullptr;
    QLabel *m_title = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_summary = nullptr;
    QLabel *m_feedback = nullptr;
    QLabel *m_applyHint = nullptr;
    QLabel *m_note = nullptr;
    QPlainTextEdit *m_code = nullptr;
    QPushButton *m_copy = nullptr;
    QPushButton *m_recheck = nullptr;
    QBoxLayout *m_actions = nullptr;
};

// ================= v4l2 监看预览：直接读 v4l2loopback 输出端（/dev/video10） =================
class V4l2Preview
{
public:
    ~V4l2Preview() { close(); }

    bool isOpen() const { return m_fd >= 0; }
    int width() const { return m_w; }
    int height() const { return m_h; }

    bool open(const QString &dev)
    {
        close();
        m_fd = ::open(dev.toUtf8().constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC, 0);
        if (m_fd < 0) return false;
        struct v4l2_format fmt;
        memset(&fmt, 0, sizeof fmt);
        fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        if (ioctl(m_fd, VIDIOC_G_FMT, &fmt) < 0) { close(); return false; }
        m_pixfmt = fmt.fmt.pix.pixelformat;
        if (!supported(m_pixfmt)) {
            fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV;
            fmt.fmt.pix.field = V4L2_FIELD_NONE;
            if (ioctl(m_fd, VIDIOC_S_FMT, &fmt) == 0) m_pixfmt = fmt.fmt.pix.pixelformat;
        }
        m_w = (int)fmt.fmt.pix.width;
        m_h = (int)fmt.fmt.pix.height;
        m_stride = (int)fmt.fmt.pix.bytesperline;
        if (m_w <= 0 || m_h <= 0 || !supported(m_pixfmt)) { close(); return false; }
        struct v4l2_requestbuffers rb;
        memset(&rb, 0, sizeof rb);
        rb.count = 4;
        rb.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        rb.memory = V4L2_MEMORY_MMAP;
        if (ioctl(m_fd, VIDIOC_REQBUFS, &rb) < 0) { close(); return false; }
        for (unsigned i = 0; i < rb.count && i < kMaxBufs; i++) {
            struct v4l2_buffer b;
            memset(&b, 0, sizeof b);
            b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
            b.memory = V4L2_MEMORY_MMAP;
            b.index = i;
            if (ioctl(m_fd, VIDIOC_QUERYBUF, &b) < 0) break;
            void *p = mmap(nullptr, b.length, PROT_READ | PROT_WRITE, MAP_SHARED, m_fd, (off_t)b.m.offset);
            if (p == MAP_FAILED) break;
            m_buf[i].start = p;
            m_buf[i].length = b.length;
            m_nbufs++;
            if (ioctl(m_fd, VIDIOC_QBUF, &b) < 0) break;
        }
        if (m_nbufs == 0) { close(); return false; }
        enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        if (ioctl(m_fd, VIDIOC_STREAMON, &type) < 0) { close(); return false; }
        m_streaming = true;
        return true;
    }

    void close()
    {
        if (m_streaming) {
            enum v4l2_buf_type t = V4L2_BUF_TYPE_VIDEO_CAPTURE;
            ioctl(m_fd, VIDIOC_STREAMOFF, &t);
            m_streaming = false;
        }
        for (int i = 0; i < m_nbufs; i++)
            if (m_buf[i].start) munmap(m_buf[i].start, m_buf[i].length);
        m_nbufs = 0;
        if (m_fd >= 0) ::close(m_fd);
        m_fd = -1;
        m_w = m_h = m_stride = 0;
        m_pixfmt = 0;
    }

    // 取一帧（不阻塞；没有帧就返回空 QImage）
    QImage grab()
    {
        if (m_fd < 0) return QImage();
        struct pollfd p = { m_fd, POLLIN, 0 };
        if (poll(&p, 1, 0) <= 0) return QImage();
        struct v4l2_buffer b;
        memset(&b, 0, sizeof b);
        b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        b.memory = V4L2_MEMORY_MMAP;
        if (ioctl(m_fd, VIDIOC_DQBUF, &b) < 0) return QImage();
        QImage img;
        if (b.index < (unsigned)m_nbufs)
            img = toImage((const unsigned char *)m_buf[b.index].start);
        ioctl(m_fd, VIDIOC_QBUF, &b);
        return img;
    }

private:
    static const int kMaxBufs = 4;
    struct Buf { void *start = nullptr; size_t length = 0; };
    Buf m_buf[kMaxBufs];
    int m_nbufs = 0;
    int m_fd = -1;
    int m_w = 0, m_h = 0, m_stride = 0;
    unsigned int m_pixfmt = 0;
    bool m_streaming = false;

    static bool supported(unsigned int f)
    {
        return f == V4L2_PIX_FMT_YUYV || f == V4L2_PIX_FMT_UYVY ||
               f == V4L2_PIX_FMT_NV12 || f == V4L2_PIX_FMT_NV21 ||
               f == V4L2_PIX_FMT_YUV420;
    }
    static inline unsigned char clamp8(int v)
    {
        return v < 0 ? 0 : (v > 255 ? 255 : (unsigned char)v);
    }
    static inline void yuv2rgb(int y, int u, int v, unsigned char *dst)
    {
        const int c = y - 16, d = u - 128, e = v - 128;
        dst[0] = clamp8((298 * c + 409 * e + 128) >> 8);
        dst[1] = clamp8((298 * c - 100 * d - 208 * e + 128) >> 8);
        dst[2] = clamp8((298 * c + 516 * d + 128) >> 8);
    }
    QImage toImage(const unsigned char *src)
    {
        QImage img(m_w, m_h, QImage::Format_RGB888);
        if (img.isNull()) return QImage();
        const int stride = m_stride > 0 ? m_stride : m_w;
        if (m_pixfmt == V4L2_PIX_FMT_YUYV || m_pixfmt == V4L2_PIX_FMT_UYVY) {
            const bool yuyv = m_pixfmt == V4L2_PIX_FMT_YUYV;
            for (int y = 0; y < m_h; y++) {
                const unsigned char *row = src + (size_t)y * stride;
                unsigned char *dst = img.scanLine(y);
                for (int x = 0; x + 1 < m_w; x += 2) {
                    int y0, u, y1, v;
                    if (yuyv) { y0 = row[0]; u = row[1]; y1 = row[2]; v = row[3]; }
                    else { u = row[0]; y0 = row[1]; v = row[2]; y1 = row[3]; }
                    row += 4;
                    yuv2rgb(y0, u, v, dst + x * 3);
                    yuv2rgb(y1, u, v, dst + (x + 1) * 3);
                }
            }
        } else if (m_pixfmt == V4L2_PIX_FMT_NV12 || m_pixfmt == V4L2_PIX_FMT_NV21) {
            const unsigned char *uvp = src + (size_t)stride * m_h;
            const bool nv12 = m_pixfmt == V4L2_PIX_FMT_NV12;
            for (int y = 0; y < m_h; y++) {
                const unsigned char *row = src + (size_t)y * stride;
                const unsigned char *uv = uvp + (size_t)(y / 2) * stride;
                unsigned char *dst = img.scanLine(y);
                for (int x = 0; x < m_w; x++) {
                    const int yv = row[x];
                    const int u = nv12 ? uv[(x & ~1)] : uv[(x & ~1) + 1];
                    const int v = nv12 ? uv[(x & ~1) + 1] : uv[(x & ~1)];
                    yuv2rgb(yv, u, v, dst + x * 3);
                }
            }
        } else { // V4L2_PIX_FMT_YUV420 (I420): Y 平面 + 两个半尺寸平面
            const unsigned char *up = src + (size_t)stride * m_h;
            const unsigned char *vp = up + (size_t)(stride / 2) * (m_h / 2);
            for (int y = 0; y < m_h; y++) {
                const unsigned char *row = src + (size_t)y * stride;
                const unsigned char *ur = up + (size_t)(y / 2) * (stride / 2);
                const unsigned char *vr = vp + (size_t)(y / 2) * (stride / 2);
                unsigned char *dst = img.scanLine(y);
                for (int x = 0; x < m_w; x++) {
                    const int yv = row[x];
                    const int u = ur[x / 2];
                    const int v = vr[x / 2];
                    yuv2rgb(yv, u, v, dst + x * 3);
                }
            }
        }
        return img;
    }
};

int main(int argc, char **argv)
{
    // --page N：启动时直接打开第 N 个页面（0=性能管理 … 5=设置；便于截图/验证）
    int startPage = 0;
    int winW = 1180, winH = 700;   /* 1280x720 设计标准：默认 1180x700 居中 */
    bool probeMin = false;
    bool probeFocus = false;
    bool probeState = false;
    // --tray：启动后不显示主窗口，只在托盘（登录自启动用，见 NixOS 模块的 xdg/autostart）
    bool startTray = false;
    QString osdDemo;
    bool scrollBottom = false;
    QString assistAsk;
    QString autoDownloadModel;
    bool modelManagerFlag = false;
    QString assistModelArg;
    int toolApprovalMode = 0;
    int assistContextBudget = 0;   /* 0 = 不写死预算：按模型窗口（assistCtxLimit）的 3/4；命令行可显式覆盖 */
    QString langArg;
    int lmTab = -1;
    bool lmAutotest = false;
    bool sessionManagerFlag = false;
    bool statsDetailFlag = false;
    bool hostlinkDialogFlag = false;
    QString importSessionPath;
    bool webSelftest = false;
    QString catalogDump;
    for (int i = 1; i < argc; ++i) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        if (a == "--page" && i + 1 < argc) startPage = QString::fromLocal8Bit(argv[++i]).toInt();
        else if (a.startsWith("--page=")) startPage = a.mid(7).toInt();
        else if (a == "--probe-min") probeMin = true;
        else if (a == "--probe-focus") probeFocus = true;
        else if (a == "--probe-state") probeState = true;
        else if (a == "--tray") startTray = true;
        else if (a == "--osd-demo" && i + 1 < argc) osdDemo = QString::fromLocal8Bit(argv[++i]);
        else if (a == "--size" && i + 1 < argc) {
            const QStringList wh = QString::fromLocal8Bit(argv[++i]).split(QLatin1Char('x'));
            if (wh.size() == 2) { winW = qMax(360, wh.at(0).toInt()); winH = qMax(300, wh.at(1).toInt()); }
        }
        else if (a == "--scroll-bottom") scrollBottom = true;
        else if (a == "--assist-ask" && i + 1 < argc) assistAsk = QString::fromLocal8Bit(argv[++i]);
        else if (a == "--model-manager") modelManagerFlag = true;
        else if (a == "--download-model" && i + 1 < argc) autoDownloadModel = QString::fromLocal8Bit(argv[++i]);
        else if (a == "--model" && i + 1 < argc) assistModelArg = QString::fromLocal8Bit(argv[++i]);
        else if (a == "--tool-approve") toolApprovalMode = 1;
        else if (a == "--tool-deny") toolApprovalMode = 2;
        else if (a == "--context-budget-tokens" && i + 1 < argc) assistContextBudget = qMax(64, QString::fromLocal8Bit(argv[++i]).toInt());
        else if (a == "--lang" && i + 1 < argc) langArg = QString::fromLocal8Bit(argv[++i]);
        else if (a == "--lm-tab" && i + 1 < argc) lmTab = QString::fromLocal8Bit(argv[++i]).toInt();
        else if (a == "--lm-autotest") lmAutotest = true;
        else if (a == "--session-manager") sessionManagerFlag = true;
        else if (a == "--stats-detail") statsDetailFlag = true;
        else if (a == "--hostlink-dialog") hostlinkDialogFlag = true;
        else if (a == "--import-session" && i + 1 < argc) importSessionPath = QString::fromLocal8Bit(argv[++i]);
        else if (a == "--web-selftest") webSelftest = true;
        else if (a == "--catalog-dump" && i + 1 < argc) catalogDump = QString::fromLocal8Bit(argv[++i]);
    }
    QApplication app(argc, argv);
    {
        QString lang = langArg;
        if (lang.isEmpty()) lang = QString::fromLocal8Bit(qgetenv("LINGHU_LANG"));
        if (lang.isEmpty()) {
            const QString sys = QLocale::system().name();
            if (sys.startsWith(QStringLiteral("en"))) lang = QStringLiteral("en");
            else if (sys.startsWith(QStringLiteral("ja"))) lang = QStringLiteral("ja");
            else lang = QStringLiteral("zh");
        }
        lang = lang.toLower();
        if (lang.startsWith(QStringLiteral("zh"))) lang = QStringLiteral("zh");
        else if (lang.startsWith(QStringLiteral("ja"))) lang = QStringLiteral("ja");
        else if (lang.startsWith(QStringLiteral("pcn"))) lang = QStringLiteral("pcn");
        else if (lang.startsWith(QStringLiteral("en"))) lang = QStringLiteral("en");
        else lang = QStringLiteral("zh");
        loadI18n(lang);
    }
    app.setStyle(QStringLiteral("Fusion"));
    app.setPalette(Tok::palette());

    // --catalog-dump '{"model":"qwen4-35b-a3b","state":{...}}'：模型适配清单的组合求值自测（不进 UI）。
    if (!catalogDump.isEmpty()) {
        const QString catPath = shareFile(QStringLiteral("models-catalog.json"));
        const McCatalog cat = mcLoad(catPath);
        if (!cat.ok()) { fprintf(stderr, "catalog error: %s\n", qPrintable(cat.error)); return 2; }
        const QJsonObject q = QJsonDocument::fromJson(catalogDump.toUtf8()).object();
        const McModel *m = cat.model(q.value(QStringLiteral("model")).toString());
        if (!m) { fprintf(stderr, "model not found\n"); return 2; }
        QJsonObject state = mcDefaultState(*m);
        const QJsonObject over = q.value(QStringLiteral("state")).toObject();
        for (auto it = over.begin(); it != over.end(); ++it) state.insert(it.key(), it.value());
        QJsonObject out;
        out.insert(QStringLiteral("model"), m->id);
        out.insert(QStringLiteral("state"), state);
        const McDeny *d = mcDenyFor(*m, state);
        out.insert(QStringLiteral("denied"), d != nullptr);
        if (d) { out.insert(QStringLiteral("reason"), d->reason); out.insert(QStringLiteral("advice"), d->advice); }
        const McRun *r = mcRunFor(*m, state);
        out.insert(QStringLiteral("verified"), r != nullptr);
        if (r) {
            QJsonObject ro;
            if (r->hasGpu) ro.insert(QStringLiteral("gpuGiB"), r->gpuGiB);
            if (r->hasSpeed) { ro.insert(QStringLiteral("prompt"), r->prompt); ro.insert(QStringLiteral("gen"), r->gen); }
            out.insert(QStringLiteral("run"), ro);
        }
        QJsonArray as;
        for (const McAsset &a : mcActiveAssets(*m, state)) {
            QJsonObject ao;
            ao.insert(QStringLiteral("id"), a.id);
            ao.insert(QStringLiteral("path"), mcAssetRelPath(*m, a, state));
            ao.insert(QStringLiteral("bytes"), double(mcAssetBytes(*m, a, state)));
            ao.insert(QStringLiteral("url"), mcSourceUrl(cat, *m, q.value(QStringLiteral("source")).toString(QStringLiteral("ms")),
                                                        mcAssetRelPath(*m, a, state)));
            as.append(ao);
        }
        out.insert(QStringLiteral("assets"), as);
        out.insert(QStringLiteral("args"), QJsonArray::fromStringList(mcArgs(*m, state, linghuModelsDir())));
        printf("%s\n", QJsonDocument(out).toJson(QJsonDocument::Compact).constData());
        return 0;
    }

    // --web-selftest：联网工具自测（不进 UI）；打印配置、一次搜索与一次抓取的结果。
    if (webSelftest) {
        fprintf(stdout, "web-selftest enabled=%d url=%s\n", webToolsEnabled() ? 1 : 0, qPrintable(webSearchBaseUrl()));
        fprintf(stdout, "WEB_SEARCH %s\n", qPrintable(webSearchResultJson(QStringLiteral("python"), 3)));
        fprintf(stdout, "WEB_FETCH %s\n", qPrintable(webFetchResultJson(QStringLiteral("https://example.com/"), 1000)));
        return 0;
    }

    QWidget win;
    win.setWindowTitle(T("玲狐"));
    {
        int ww = winW, wh = winH;
        if (QScreen *scr = QGuiApplication::primaryScreen()) {
            const QRect ag = scr->availableGeometry();
            ww = qMin(ww, qMax(360, ag.width() - 24));
            wh = qMin(wh, qMax(300, ag.height() - 24));
        }
        win.resize(ww, wh);
    }

    win.setWindowIcon(QIcon(shareFile(QStringLiteral("linghu-mark-app.svg"))));
    {
        QString appQss = Tok::globalQss();
        const QString chevUp = shareFile(QStringLiteral("icons/chevron-up.svg"));
        const QString chevDown = shareFile(QStringLiteral("icons/chevron-down.svg"));
        if (!chevUp.isEmpty() && !chevDown.isEmpty()) {
            appQss += QStringLiteral("QSpinBox::up-button { subcontrol-origin: border; subcontrol-position: top right; width: 22px; border: none; background: transparent; }");
            appQss += QStringLiteral("QSpinBox::down-button { subcontrol-origin: border; subcontrol-position: bottom right; width: 22px; border: none; background: transparent; }");
            appQss += QStringLiteral("QSpinBox::up-arrow { image: url(%1); width: 12px; height: 12px; }").arg(chevUp);
            appQss += QStringLiteral("QSpinBox::down-arrow { image: url(%1); width: 12px; height: 12px; }").arg(chevDown);
        }
        win.setStyleSheet(appQss);
    }

    auto *nav = new QListWidget;
    nav->setObjectName("nav");
    nav->setAccessibleName(T("页面导航"));
    nav->setIconSize(QSize(20, 20));
    nav->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    nav->addItems({T("回到首页"), T("性能管理"), T("核显调校"), T("无线热点"), T("键盘模式"), T("虚拟屏幕"), T("玲狐小姐"), T("实验特性"), T("关于设备")});
    const QStringList icons{"home", "perf", "gpu", "wifi", "keyboard", "vdisplay", "assist", "lab", "about"};
    for (int i = 0; i < nav->count(); ++i) {
        nav->item(i)->setIcon(appIcon(icons[i]));
        nav->item(i)->setToolTip(nav->item(i)->text());
        nav->item(i)->setData(Qt::UserRole + 1, nav->item(i)->text());
        nav->item(i)->setData(Qt::AccessibleTextRole, nav->item(i)->text());
    }
    nav->setCurrentRow(-1);
    auto *stack = new PageStack;
    stack->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    auto *scroll = new QScrollArea;
    scroll->setAccessibleName(T("页面内容"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(false);
    scroll->setWidget(stack);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto syncStackSize = [&] {
        const int vw = scroll->viewport()->width();
        const int vh = scroll->viewport()->height();
        const int h = qMax(vh, stack->currentWidget() ? stack->currentWidget()->sizeHint().height() : 0);
        if (vw > 0 && (stack->width() != vw || stack->height() != h)) stack->resize(vw, h);
    };
    // 外层：启动闸门 ⇄ 主界面（服务就绪前不展示任何主界面内容）
    auto *outer = new QVBoxLayout(&win);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSizeConstraint(QLayout::SetNoConstraint);
    win.setMinimumSize(960, 600);
    auto *rootStack = new QStackedWidget;
    outer->addWidget(rootStack);
    auto *gate = new StartupGate(rootStack);
    rootStack->addWidget(gate);
    auto *shell = new QWidget;
    auto *shellLay = new QVBoxLayout(shell);
    shellLay->setContentsMargins(0, 0, 0, 0);
    auto *shellStack = new QStackedWidget;
    shellLay->addWidget(shellStack);
    // 功能页容器：可折叠侧栏（汉堡菜单）+ 内容滚动区
    auto *pageShell = new QWidget;
    auto *root = new QHBoxLayout(pageShell);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto *navPane = new QWidget;
    navPane->setFixedWidth(176);
    auto *navPaneLay = new QVBoxLayout(navPane);
    navPaneLay->setContentsMargins(0, 0, 0, 0);
    navPaneLay->setSpacing(0);
    auto *hamburger = new QToolButton;
    hamburger->setAutoRaise(true);
    hamburger->setFixedSize(40, 40);
    hamburger->setToolButtonStyle(Qt::ToolButtonIconOnly);
    hamburger->setAccessibleName(T("折叠导航栏"));
    hamburger->setToolTip(T("折叠 / 展开导航栏"));
    {
        const QIcon mi = appIcon(QStringLiteral("menu"));
        if (!mi.isNull()) hamburger->setIcon(mi); else hamburger->setText(QString::fromUtf8("≡"));
    }
    navPaneLay->addWidget(hamburger, 0, Qt::AlignLeft);
    nav->setFixedWidth(176);
    navPaneLay->addWidget(nav, 1);
    root->addWidget(navPane);
    auto *contentStack = new QStackedWidget;
    contentStack->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    contentStack->addWidget(scroll);
    root->addWidget(contentStack, 1);
    // 首页（无侧栏）+ 功能页容器
    auto *homePage = new HomeBackdrop();
    auto *homeScroll = new QScrollArea;
    homeScroll->setAccessibleName(T("首页内容"));
    homeScroll->setFrameShape(QFrame::NoFrame);
    homeScroll->setWidgetResizable(true);
    homeScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    homeScroll->setWidget(homePage);
    shellStack->addWidget(homeScroll);
    shellStack->addWidget(pageShell);
    shellStack->setCurrentWidget(homeScroll);
    rootStack->addWidget(shell);
    rootStack->setCurrentWidget(gate);

    // ================= 性能管理 =================
    auto *perf = new QWidget;
    auto *pl = new QVBoxLayout(perf);
    pl->addWidget(mkLabel(T("性能管理"), "title"));

    auto *cpuVal = new LoadRing("CPU");
    auto *gpuVal = new LoadRing("GPU");
    cpuVal->setMinimumSize(112, 112);
    gpuVal->setMinimumSize(112, 112);
    auto *dashboard = new Dashboard;
    auto *top = new QGridLayout(dashboard);
    top->setContentsMargins(20, 20, 20, 20);
    top->setSpacing(20);
    auto *ringsRow = new QWidget(dashboard);
    auto *rl = new QHBoxLayout(ringsRow);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(20);
    rl->addWidget(cpuVal, 1);
    rl->addWidget(gpuVal, 1);
    auto *statsW = new QWidget(dashboard);
    auto *stats = new QGridLayout(statsW);
    stats->setContentsMargins(0, 0, 0, 0);
    auto meter = [&](int row, const QString &name, int max, const QString &unit) {
        auto *label = mkLabel("—");
        label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        label->setMinimumWidth(label->fontMetrics().horizontalAdvance(QStringLiteral("9999 RPM")) + 16);
        auto *bar = new QProgressBar;
        bar->setObjectName(QStringLiteral("meter"));
        bar->setRange(0, max * 10);
        bar->setTextVisible(false);
        bar->setAccessibleName(name);
        stats->addWidget(mkLabel(name), row, 0);
        stats->addWidget(label, row, 1, Qt::AlignRight);
        stats->addWidget(bar, row+1, 0, 1, 2);
        return [=](QJsonValue v) {
            const bool valid = v.isDouble() && v.toDouble() >= 0;
            label->setText(valid ? QString::number(v.toDouble(), 'f', unit == "RPM" ? 0 : 1) + " " + unit : QStringLiteral("—"));
            if (valid) bar->setValue(qRound(qMin(v.toDouble(), double(max))*10));
            else bar->reset();
        };
    };
    auto powerVal = meter(0, T("功耗"), 30, "W");
    auto tempVal = meter(2, T("温度"), 100, "℃");
    auto fanVal = meter(4, T("风扇"), 7200, "RPM");
    top->addWidget(ringsRow, 0, 0);
    top->addWidget(statsW, 0, 1);
    top->setColumnStretch(0, 3);
    top->setColumnStretch(1, 2);
    dashboard->setMinimumHeight(196);
    dashboard->setMaximumHeight(216);
    pl->addWidget(dashboard, 0);
    auto *tdpLabel = mkLabel("TDP：—", "dim");
    tdpLabel->setWordWrap(true);
    tdpLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    pl->addWidget(tdpLabel);

    pl->addWidget(mkLabel(T("性能模式"), "sub"));
    auto *cardGroup = new QButtonGroup(perf);
    cardGroup->setExclusive(true);
    auto mkCard = [&](const QString &name, const QString &desc) {
        auto *b = new QPushButton;
        b->setAccessibleName(name);
        b->setAccessibleDescription(desc);
        auto *layout = new QVBoxLayout(b);
        layout->setContentsMargins(16, 12, 16, 12);
        auto *detail = mkLabel(desc);
        detail->setWordWrap(true);
        layout->addWidget(mkLabel(name, "big"));
        layout->addWidget(detail);
        for (auto *label : b->findChildren<QLabel *>()) label->setAttribute(Qt::WA_TransparentForMouseEvents);
        b->setObjectName("card");
        b->setCheckable(true);
        b->setMinimumSize(120, 96);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        cardGroup->addButton(b);
        return b;
    };
    auto *bSystem = mkCard(T("系统"), T("不施加参数，由系统管理。"));
    auto *bSmart = mkCard(T("智能"), T("按智能模式偏好施加参数。"));
    auto *bExpert = mkCard(T("专家"), T("使用自定义参数。"));
    auto *modeRow = new QGridLayout;
    modeRow->setSpacing(12);
    modeRow->addWidget(bSystem, 0, 0);
    modeRow->addWidget(bSmart, 0, 1);
    modeRow->addWidget(bExpert, 0, 2);
    modeRow->setColumnStretch(0, 1);
    modeRow->setColumnStretch(1, 1);
    modeRow->setColumnStretch(2, 1);
    pl->addLayout(modeRow);
    auto applyPerfLayout = [&](bool narrow) {
        top->removeWidget(ringsRow);
        top->removeWidget(statsW);
        modeRow->removeWidget(bSystem);
        modeRow->removeWidget(bSmart);
        modeRow->removeWidget(bExpert);
        if (narrow) {
            top->addWidget(ringsRow, 0, 0, 1, 2);
            top->addWidget(statsW, 1, 0, 1, 2);
            top->setColumnStretch(0, 1);
            top->setColumnStretch(1, 0);
            dashboard->setMinimumHeight(380);
            dashboard->setMaximumHeight(420);
            cpuVal->setMinimumSize(112, 112);
            gpuVal->setMinimumSize(112, 112);
            modeRow->addWidget(bSystem, 0, 0);
            modeRow->addWidget(bSmart, 1, 0);
            modeRow->addWidget(bExpert, 2, 0);
        } else {
            top->addWidget(ringsRow, 0, 0);
            top->addWidget(statsW, 0, 1);
            top->setColumnStretch(0, 3);
            top->setColumnStretch(1, 2);
            dashboard->setMinimumHeight(196);
            dashboard->setMaximumHeight(216);
            cpuVal->setMinimumSize(112, 112);
            gpuVal->setMinimumSize(112, 112);
            modeRow->addWidget(bSystem, 0, 0);
            modeRow->addWidget(bSmart, 0, 1);
            modeRow->addWidget(bExpert, 0, 2);
        }
    };

    auto *smartPanel = new QWidget;
    auto *spl = new QVBoxLayout(smartPanel);
    spl->setContentsMargins(0, 0, 0, 0);
    spl->setSpacing(10);
    spl->addWidget(mkLabel(T("智能模式偏好"), "sub"));
    auto *styleGroup = new QButtonGroup(perf);
    styleGroup->setExclusive(true);
    auto mkChoice = [&](const QString &name) {
        auto *b = new QPushButton(name);
        b->setObjectName("choice");
        b->setAccessibleName(name);
        b->setCheckable(true);
        b->setMinimumHeight(44);
        b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        styleGroup->addButton(b);
        return b;
    };
    auto *sPerf = mkChoice(T("高性能"));
    auto *sBatt = mkChoice(T("长续航"));
    auto *sQuiet = mkChoice(T("低噪音"));
    auto *styleRow = new QHBoxLayout;
    styleRow->addWidget(sPerf);
    styleRow->addWidget(sBatt);
    styleRow->addWidget(sQuiet);
    styleRow->setSpacing(16);
    spl->addLayout(styleRow);
    auto *styleProfiles = mkLabel("", "dim");
    styleProfiles->setWordWrap(true);
    spl->addWidget(styleProfiles);
    spl->addWidget(mkLabel(T("校准"), "sub"));
    auto *calHint = mkLabel(T("在 CPU 负载下按 TDP 阶梯实测（默认 10–35 W，每档 20 秒），生成 高性能 / 长续航 / 低噪音 三档参数。使用前建议先做一次校准。"), "dim");
    calHint->setWordWrap(true);
    spl->addWidget(calHint);
    auto *calOpts = new QHBoxLayout;
    auto *calAcChk = new QCheckBox(T("带电（AC）"));
    calAcChk->setChecked(true);
    auto *calDcChk = new QCheckBox(T("离电（电池）"));
    auto *calAllStylesChk = new QCheckBox(T("全风格"));
    calAllStylesChk->setChecked(true);
    calOpts->addWidget(mkLabel(T("校准对象："), "dim"));
    calOpts->addWidget(calAcChk);
    calOpts->addWidget(calDcChk);
    calOpts->addSpacing(16);
    calOpts->addWidget(calAllStylesChk);
    calOpts->addWidget(mkLabel(T("（不勾选=仅当前智能风格）"), "dim"));
    calOpts->addStretch();
    spl->addLayout(calOpts);
    auto *calBtn = new QPushButton(T("开始校准"));
    auto *calStatus = mkLabel("", "dim");
    calStatus->setWordWrap(true);
    auto *calBar = new QProgressBar;
    calBar->setTextVisible(false);
    calBar->setVisible(false);
    auto *calResults = mkLabel("", "dim");
    calResults->setWordWrap(true);
    auto *calSaveBtn = new QPushButton(T("保存并应用新配置"));
    auto *calDiscardBtn = new QPushButton(T("不保存"));
    auto *calDoneWidget = new QWidget(smartPanel);
    auto *calDoneRow = new QHBoxLayout(calDoneWidget);
    calDoneRow->setContentsMargins(0, 0, 0, 0);
    calDoneRow->addWidget(calSaveBtn);
    calDoneRow->addWidget(calDiscardBtn);
    calDoneRow->addStretch();
    calDoneWidget->setVisible(false);
    auto *calRow = new QHBoxLayout;
    calRow->addWidget(calBtn);
    calRow->addWidget(calStatus, 1);
    spl->addLayout(calRow);
    spl->addWidget(calBar);
    spl->addWidget(calDoneWidget);
    spl->addWidget(calResults);
    bool calRunning = false;
    QString lastStyle = "battery";
    QObject::connect(calBtn, &QPushButton::clicked, [&] {
        if (calRunning) {
            callDaemon("calibrate.cancel");
            calRunning = false;
            calStatus->setText(T("已取消校准"));
            return;
        }
        if (calAcChk->isChecked() == calDcChk->isChecked()) {
            calStatus->setText(T("请只勾选一种供电（带电 或 离电）"));
            return;
        }
        QJsonObject params;
        params["source"] = calAcChk->isChecked() ? "ac" : "dc";
        params["styles"] = calAllStylesChk->isChecked() ? "perf,battery,quiet" : lastStyle;
        QJsonObject r = callDaemon("calibrate.start", params);
        if (r.value("ok").toBool()) { calRunning = true; calStatus->setText(T("正在开始校准…")); calResults->setText(""); calDoneWidget->setVisible(false); }
        else calStatus->setText(T("校准启动失败：") + r.value("error").toString());
    });
    QObject::connect(calSaveBtn, &QPushButton::clicked, [&] {
        QJsonObject r = callDaemon("calibrate.apply");
        calStatus->setText(r.value("ok").toBool() ? T("已保存并应用新配置") : T("保存失败：") + r.value("error").toString());
    });
    QObject::connect(calDiscardBtn, &QPushButton::clicked, [&] {
        callDaemon("calibrate.discard");
        calStatus->setText(T("已放弃本次校准结果"));
    });
    pl->addWidget(smartPanel);
    auto *modeStatus = mkLabel("");
    auto *connection = mkLabel("");
    pl->addWidget(modeStatus);
    pl->addWidget(connection);

    // 专家参数（并入性能管理页，仅选中「专家」模式时显示）
    auto *expertPanel = new QWidget;
    auto *el = new QVBoxLayout(expertPanel);
    el->setContentsMargins(0, 0, 0, 0);
    el->setSpacing(10);
    el->addWidget(mkLabel(T("专家参数"), "sub"));
    el->addWidget(mkLabel(T("CPU实际功耗会受到BIOS和电源功率影响"), "dim"));
    auto *plugW = new QSpinBox;
    plugW->setRange(6, 35);
    plugW->setSuffix(" W");
    plugW->setFixedWidth(160);
    auto *battW = new QSpinBox;
    battW->setRange(6, 35);
    battW->setSuffix(" W");
    battW->setFixedWidth(160);
    auto *fastW = new QSpinBox;
    fastW->setRange(6, 35);
    fastW->setSuffix(" W");
    fastW->setFixedWidth(160);
    auto *fanPct = new QSpinBox;
    fanPct->setRange(0, 100);
    fanPct->setSuffix(" %");
    fanPct->setFixedWidth(160);
    auto *ef = new QGridLayout;
    // 手动档是 STAPM/Fast/Slow 三项（ryzenadj 同时生效），都不是「插电/未插电」两档
    ef->addWidget(mkLabel("STAPM（W）", "dim"), 0, 0);
    ef->addWidget(plugW, 0, 1);
    ef->addWidget(mkLabel("Fast（W）", "dim"), 1, 0);
    ef->addWidget(fastW, 1, 1);
    ef->addWidget(mkLabel("Slow（W）", "dim"), 2, 0);
    ef->addWidget(battW, 2, 1);
    ef->addWidget(mkLabel(T("风扇"), "dim"), 3, 0);
    ef->addWidget(fanPct, 3, 1);
    el->addLayout(ef);
    bool expertDirty = false;
    auto *expStatus = mkLabel("", "dim");
    auto *savedProfile = mkLabel("");
    savedProfile->setWordWrap(true);
    el->addWidget(savedProfile);
    el->addWidget(expStatus);
    auto *expRow = new QHBoxLayout;
    auto *saveBtn = new QPushButton(T("保存"));
    auto *restoreBtn = new QPushButton(T("还原默认设置"));
    auto *applyNow = new QPushButton(T("立即应用"));
    expRow->addWidget(saveBtn);
    expRow->addWidget(restoreBtn);
    expRow->addWidget(applyNow);
    expRow->addStretch();
    el->addLayout(expRow);
    el->addStretch();
    pl->addWidget(expertPanel);
    pl->addStretch(1);
    stack->addWidget(perf);
    QObject::connect(applyNow, &QPushButton::clicked, [&] {
        if (expertDirty) { expStatus->setText(T("有未保存的修改：请先点「保存」")); return; }
        QJsonObject r = callDaemon("policy.apply");
        expStatus->setText(r.value("ok").toBool() ? T("已立即应用") : T("应用失败：") + r.value("error").toString());
    });

    // 手动档 fast、slow 可能超出编辑范围，独立展示，不能静默截断成控件值。
    auto readProfile = [&] {
        const auto r = callDaemon("profiles.get");
        const auto values = r.value("result").toObject().value("manual").toArray();
        if (values.size() < 4) {
            savedProfile->setText(T("无法读取专家设置：") + r.value("error").toString());
            return;
        }
        const int stapmW = qRound(values[0].toDouble()/1000);
        const int fastWv = qRound(values[1].toDouble()/1000);
        const int slowW = qRound(values[2].toDouble()/1000);
        plugW->setRange(qMin(6, stapmW), qMax(35, stapmW));
        fastW->setRange(qMin(6, fastWv), qMax(35, fastWv));
        battW->setRange(qMin(6, slowW), qMax(35, slowW));
        {
            QSignalBlocker b1(plugW), b2(fastW), b3(battW), b4(fanPct);
            plugW->setValue(stapmW);
            fastW->setValue(fastWv);
            battW->setValue(slowW);
            fanPct->setValue(values[3].toInt());
        }
        savedProfile->setText(QString(T("已保存：STAPM %1 W · Fast %2 W · Slow %3 W · 风扇 %4%"))
            .arg(values[0].toDouble()/1000).arg(values[1].toDouble()/1000)
            .arg(values[2].toDouble()/1000).arg(values[3].toInt()));
    };
    auto markExpertDirty = [&](int) { expertDirty = true; };
    QObject::connect(plugW, QOverload<int>::of(&QSpinBox::valueChanged), markExpertDirty);
    QObject::connect(fastW, QOverload<int>::of(&QSpinBox::valueChanged), markExpertDirty);
    QObject::connect(battW, QOverload<int>::of(&QSpinBox::valueChanged), markExpertDirty);
    QObject::connect(fanPct, QOverload<int>::of(&QSpinBox::valueChanged), markExpertDirty);
    auto saveExpert = [&] {
        QJsonObject p{{"which", "manual"},
                      {"stapm_mw", plugW->value() * 1000},
                      {"fast_mw", fastW->value() * 1000},
                      {"slow_mw", battW->value() * 1000},
                      {"fan_percent", fanPct->value()}};
        QJsonObject r = callDaemon("profile.set", p);
        expStatus->setText(r.value("ok").toBool() ? T("参数保存成功。") : T("参数错误，请检查后再次尝试。"));
        expertDirty = false;
        readProfile();
    };
    QObject::connect(saveBtn, &QPushButton::clicked, saveExpert);
    QObject::connect(restoreBtn, &QPushButton::clicked, [&] {
        plugW->setValue(28);
        fastW->setValue(34);
        battW->setValue(30);
        fanPct->setValue(0);
        saveExpert();
    });
    savedProfile->setText(T("读取已保存参数…"));

    // ================= Wi-Fi 热点 =================
    auto *wifi = new QWidget;
    auto *wl = new QVBoxLayout(wifi);
    wl->addWidget(mkLabel(T("无线热点"), "title"));
    wl->addWidget(mkLabel(T("打开，管理 Wi-Fi 热点"), "dim"));
    auto *wifiCurrent = mkLabel(T("当前状态：读取中…"), "dim");
    wl->addWidget(wifiCurrent);
    auto *wifiCard = new QFrame;
    wifiCard->setObjectName("wifiCard");
    wifiCard->setMaximumWidth(600);
    wifiCard->setStyleSheet(QStringLiteral("QFrame#wifiCard { background-color: %1; border: 1px solid %2; border-radius: 12px; }").arg(Tok::qs(Tok::Bg1), Tok::qs(Tok::BorderSubtle)));
    auto *wl2 = new QVBoxLayout(wifiCard);
    wl2->setContentsMargins(16, 16, 16, 16);
    wl2->setSpacing(12);
    auto *wifiOn = new QCheckBox(T("开启 Wi-Fi 热点（应用后生效）"));
    auto *ssidEdit = new QLineEdit;
    ssidEdit->setAccessibleName(T("热点名称"));
    ssidEdit->setPlaceholderText(T("热点名称"));
    auto *pskEdit = new QLineEdit;
    pskEdit->setAccessibleName(T("热点密码（至少 8 位）"));
    pskEdit->setPlaceholderText(T("输入热点密码"));
    pskEdit->setEchoMode(QLineEdit::Password);
    auto *wifiApply = new QPushButton(T("应用"));
    wifiApply->setAccessibleName(T("应用热点设置"));
    wifiApply->setObjectName("primary");
    wifiApply->setMinimumHeight(40);
    auto *wifiStatus = mkLabel("", "dim");
    auto *wf = new QGridLayout;
    wf->addWidget(mkLabel(T("热点名称"), "dim"), 0, 0);
    wf->addWidget(ssidEdit, 0, 1);
    wf->addWidget(mkLabel(T("热点密码（至少 8 位）"), "dim"), 1, 0);
    wf->addWidget(pskEdit, 1, 1);
    wl2->addLayout(wf);
    wl2->addWidget(wifiOn);
    auto *wifiActRow = new QHBoxLayout;
    wifiActRow->addWidget(wifiStatus, 1);
    wifiActRow->addWidget(wifiApply);
    wl2->addLayout(wifiActRow);
    wl->addWidget(wifiCard, 0, Qt::AlignLeft);
    wl->addStretch();
    stack->addWidget(wifi);

    bool wifiDirty = false;
    QObject::connect(wifiOn, &QCheckBox::clicked, [&] { wifiDirty = true; });
    QObject::connect(wifiApply, &QPushButton::clicked, [&] {
        QJsonObject r;
        if (wifiOn->isChecked()) {
            if (ssidEdit->text().isEmpty() || pskEdit->text().size() < 8) {
                wifiStatus->setText(T("热点名称不能为空；密码至少 8 位。"));
                wifiStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Error)));
                return;
            }
            r = callDaemon("hotspot.start", {{"ifname", "wlan0"}, {"ssid", ssidEdit->text()}, {"psk", pskEdit->text()}});
        } else {
            r = callDaemon("hotspot.stop");
        }
        wifiDirty = !r.value("ok").toBool();
        wifiStatus->setText(wifiDirty ? T("操作失败：") + r.value("error").toString() : T("已应用到系统"));
        wifiStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(wifiDirty ? Tok::Error : Tok::Success)));
    });

    // ================= 键盘 =================
    auto *kbd = new QWidget;
    auto *kl = new QVBoxLayout(kbd);
    kl->addWidget(mkLabel(T("键盘模式"), "title"));
    kl->addWidget(mkLabel(T("开关（立即生效）"), "sub"));
    auto *touchpadCb = new ToggleSwitch(T("启用触摸板"));
    auto *touchpadStatus = mkLabel("", "dim");
    touchpadStatus->setVisible(false);
    kl->addWidget(touchpadCb);
    kl->addWidget(touchpadStatus);
    auto *btModeCb = new ToggleSwitch(T("蓝牙键盘模式（Fn+F3）"));
    auto *btModeStatus = mkLabel("", "dim");
    btModeStatus->setVisible(false);
    kl->addWidget(btModeCb);
    kl->addWidget(btModeStatus);
    kl->addWidget(mkLabel(T("功能键"), "sub"));
    auto *hotkeyGuardLabel = mkLabel(T("Fn 键守护：—"), "dim");
    kl->addWidget(hotkeyGuardLabel);
    const QStringList keys{T("显隐玲狐窗口"), T("Wi-Fi 热点"), T("蓝牙键盘模式"), T("虚拟显示器"),
                           T("低噪音档"), T("智能档"), T("专家档"), T("触控板开关"), T("静音（系统键）"), T("音量−（系统键）"), T("音量+（系统键）"), T("快捷键总览")};
    auto *shortcuts = new QGridLayout;
    QVector<QLabel *> kbdHdr, kbdKey, kbdFunc, kbdSt;
    auto kbdLabel = [&](const QString &t, bool dim) {
        auto *l = mkLabel(t, dim ? "dim" : "");
        l->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        return l;
    };
    kbdHdr << kbdLabel(T("按键"), true) << kbdLabel(T("功能"), true) << kbdLabel(T("状态"), true)
           << kbdLabel(T("按键"), true) << kbdLabel(T("功能"), true) << kbdLabel(T("状态"), true);
    QList<QLabel *> fnState;
    for (int i = 0; i < keys.size(); ++i) {
        kbdKey << kbdLabel(QString("Fn+F%1").arg(i+1), false);
        kbdFunc << kbdLabel(keys[i], false);
        auto *st = kbdLabel("—", true);
        if (i < 8) fnState.append(st);
        kbdSt << st;
    }
    auto applyKbdLayout = [&](bool narrow) {
        for (auto *l : kbdHdr) shortcuts->removeWidget(l);
        for (auto *l : kbdKey) shortcuts->removeWidget(l);
        for (auto *l : kbdFunc) shortcuts->removeWidget(l);
        for (auto *l : kbdSt) shortcuts->removeWidget(l);
        for (int i = 0; i < 3; ++i) shortcuts->addWidget(kbdHdr[i], 0, i);
        if (!narrow) for (int i = 0; i < 3; ++i) shortcuts->addWidget(kbdHdr[i + 3], 0, 3 + i);
        for (int i = 0; i < keys.size(); ++i) {
            const int r = narrow ? i + 1 : i % 6 + 1;
            const int c = narrow ? 0 : 3 * (i / 6);
            shortcuts->addWidget(kbdKey[i], r, c);
            shortcuts->addWidget(kbdFunc[i], r, c + 1);
            shortcuts->addWidget(kbdSt[i], r, c + 2);
        }
    };
    applyKbdLayout(false);
    kl->addLayout(shortcuts);
    auto *lastHotkey = mkLabel(T("最近按下：—"), "dim");
    kl->addWidget(lastHotkey);
    auto *l14note = mkLabel(T("L1–L4：Fn 组合可触发（本页只读显示 Fn 状态，不含映射编辑）。"), "dim");
    l14note->setWordWrap(true);
    l14note->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    kl->addWidget(l14note);
    kl->addStretch();
    stack->addWidget(kbd);
    QObject::connect(touchpadCb, &QCheckBox::toggled, [&](bool on) {
        const QJsonObject r = callDaemon("touchpad.set", {{"enabled", on}});
        if (!r.value("ok").toBool()) {
            QSignalBlocker blk(touchpadCb);
            touchpadCb->setChecked(!on);
            touchpadStatus->setText(T("触摸板切换失败：") + r.value("error").toString());
touchpadStatus->setVisible(true);
            touchpadStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Error)));
        } else {
            touchpadStatus->setText(T("已应用"));
touchpadStatus->setVisible(true);
            touchpadStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Success)));
        }
    });
    QObject::connect(btModeCb, &QCheckBox::toggled, [&](bool on) {
        const QJsonObject r = callDaemon("btkeyboard.set", {{"enable", on}});
        if (!r.value("ok").toBool()) {
            QSignalBlocker blk(btModeCb);
            btModeCb->setChecked(!on);
            btModeStatus->setText(T("蓝牙键盘操作失败：") + r.value("error").toString());
btModeStatus->setVisible(true);
            btModeStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Error)));
        } else {
            btModeStatus->setText(T("已应用"));
btModeStatus->setVisible(true);
            btModeStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Success)));
        }
    });

    // ================= 虚拟屏幕：输入 / 输出 两标签 =================
    auto *vdisp = new QWidget;
    auto *vl = new QVBoxLayout(vdisp);
    vl->addWidget(mkLabel(T("虚拟屏幕"), "title"));
    auto *vtabs = new QTabWidget(vdisp);
    vl->addWidget(vtabs, 1);

    // ---- 输出（设计师稿：虚拟显示器卡片 / 投屏输出 Sunshine·Miracast 分段 / 指示灯卡片）----
    auto *outPage = new QWidget;
    auto *outOuter = new QVBoxLayout(outPage);
    outOuter->setContentsMargins(0, 0, 0, 0);
    outOuter->setSpacing(0);
    auto *outScroll = new QScrollArea;
    outScroll->setFrameShape(QFrame::NoFrame);
    outScroll->setWidgetResizable(true);
    outScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *outInner = new QWidget;
    auto *ol = new QVBoxLayout(outInner);
    ol->setContentsMargins(16, 12, 16, 16);
    ol->setSpacing(16);
    outScroll->setWidget(outInner);
    outOuter->addWidget(outScroll);
    auto mkOutCard = [&](const QString &title, QHBoxLayout **headOut) -> QVBoxLayout * {
        auto *card = new QFrame;
        card->setObjectName(QStringLiteral("outCard"));
        card->setStyleSheet(QStringLiteral("QFrame#outCard { background-color: %1; border: 1px solid %2; border-radius: 14px; }").arg(Tok::qs(Tok::Bg1), Tok::qs(Tok::BorderSubtle)));
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(20, 16, 20, 16);
        cl->setSpacing(8);
        auto *hr = new QHBoxLayout;
        hr->addWidget(mkLabel(title, "sub"));
        hr->addStretch(1);
        cl->addLayout(hr);
        ol->addWidget(card);
        if (headOut) *headOut = hr;
        return cl;
    };

    // 虚拟显示器
    QHBoxLayout *vdHeadRow = nullptr;
    auto *vdCard = mkOutCard(T("虚拟显示器"), &vdHeadRow);
    auto *vdState = mkLabel(T("状态未知"), "dim");
    vdHeadRow->addWidget(vdState);
    auto *vkmsOn = new ToggleSwitch(T("开启虚拟显示器"));
    vdCard->addWidget(vkmsOn);
    auto *vdHint = mkLabel(T("创建虚拟显示输出，无需连接物理显示器。更改立即生效。"), "dim");
    vdHint->setWordWrap(true);
    vdCard->addWidget(vdHint);
    auto *vStatus = mkLabel("", "dim");
    vStatus->setWordWrap(true);
    vStatus->setVisible(false);
    vdCard->addWidget(vStatus);
    auto *vdAutoNote = mkLabel("", "dim");
    vdAutoNote->setWordWrap(true);
    vdAutoNote->setVisible(false);
    vdCard->addWidget(vdAutoNote);
    auto *vdBlocked = mkLabel("", "dim");
    vdBlocked->setWordWrap(true);
    vdBlocked->setVisible(false);
    vdBlocked->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Warning)));
    vdCard->addWidget(vdBlocked);
    auto *vdDeps = mkLabel(T("输出名称 Virtual-1 · 依赖 vkms 内核模块"), "dim");
    vdDeps->setWordWrap(true);
    vdCard->addWidget(vdDeps);

    // 投屏输出：Sunshine / Miracast 分段
    QHBoxLayout *castHeadRow = nullptr;
    auto *castCard = mkOutCard(T("投屏输出"), &castHeadRow);
    auto *segRow = new QHBoxLayout;
    segRow->setSpacing(6);
    auto *segSun = new QToolButton;
    segSun->setText(QStringLiteral("Sunshine"));
    segSun->setCheckable(true);
    segSun->setChecked(true);
    segSun->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *segMir = new QToolButton;
    segMir->setText(QStringLiteral("Miracast"));
    segMir->setCheckable(true);
    segMir->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    const QString segQss = QStringLiteral(
        "QToolButton { background-color: %1; color: %2; border: 1px solid %3; border-radius: 8px; padding: 6px 10px; }"
        "QToolButton:checked { color: %4; border-color: %4; }")
        .arg(Tok::qs(Tok::Bg0), Tok::qs(Tok::TextSecondary), Tok::qs(Tok::BorderSubtle), Tok::qs(Tok::Cyan));
    segSun->setStyleSheet(segQss);
    segMir->setStyleSheet(segQss);
    auto *segGroup = new QButtonGroup(castCard);
    segGroup->setExclusive(true);
    segGroup->addButton(segSun, 0);
    segGroup->addButton(segMir, 1);
    segRow->addWidget(segSun);
    segRow->addWidget(segMir);
    castCard->addLayout(segRow);
    auto *castStack = new QStackedWidget;
    castCard->addWidget(castStack);

    // Sunshine 页
    auto *sunPage = new QWidget;
    auto *sl2 = new QVBoxLayout(sunPage);
    sl2->setContentsMargins(0, 0, 0, 0);
    sl2->setSpacing(8);
    auto *sunshineStatus = mkLabel(T("Sunshine：检测中…"), "dim");
    sunshineStatus->setWordWrap(true);
    sl2->addWidget(sunshineStatus);
    auto *sunshinePath = mkLabel("", "dim");
    sunshinePath->setWordWrap(true);
    sunshinePath->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    sunshinePath->setVisible(false);
    sl2->addWidget(sunshinePath);
    sl2->addWidget(mkLabel(T("使用 Moonlight 连接"), "sub"));
    auto *sunHow = mkLabel(T("在手机、电脑或电视上打开 Moonlight，找到这台玲珑并完成配对。"), "dim");
    sunHow->setWordWrap(true);
    sl2->addWidget(sunHow);
    {
        QStringList v4;
        const auto addrs = QNetworkInterface::allAddresses();
        for (const QHostAddress &a : addrs)
            if (a.protocol() == QAbstractSocket::IPv4Protocol && !a.isLoopback()) v4 << a.toString();
        auto *addrRow = new QHBoxLayout;
        auto *addrLbl = mkLabel(v4.isEmpty()
            ? T("主机地址：在 Moonlight 中搜索这台玲珑")
            : T("主机地址：") + v4.join(QStringLiteral("，")), "dim");
        addrLbl->setWordWrap(true);
        addrRow->addWidget(addrLbl, 1);
        if (!v4.isEmpty()) {
            auto *copyBtn = new QPushButton(T("复制"));
            QObject::connect(copyBtn, &QPushButton::clicked, [v4] { QGuiApplication::clipboard()->setText(v4.join(QStringLiteral("\n"))); });
            addrRow->addWidget(copyBtn);
        }
        sl2->addLayout(addrRow);
    }
    castStack->addWidget(sunPage);

    // Miracast 页（后端：P2P 发现可用；连接与画面投送尚未实现）
    bool mirScanning = false;
    QStringList mirPeerKeys;
    auto *mirPage = new QWidget;
    auto *ml2 = new QVBoxLayout(mirPage);
    ml2->setContentsMargins(0, 0, 0, 0);
    ml2->setSpacing(8);
    ml2->addWidget(mkLabel(T("Miracast 输出 · 设备查找"), "sub"));
    auto *mirDesc = mkLabel(T("将玲珑的桌面无线投送到支持 Miracast 的电视或显示器。当前版本可以查找附近的 Miracast 设备；连接与画面投送尚未实现。"), "dim");
    mirDesc->setWordWrap(true);
    ml2->addWidget(mirDesc);
    auto *mirScanRow = new QHBoxLayout;
    auto *mirScanBtn = new QPushButton(T("查找设备"));
    auto *mirStateLbl = mkLabel("", "dim");
    mirStateLbl->setWordWrap(true);
    mirScanRow->addWidget(mirScanBtn);
    mirScanRow->addWidget(mirStateLbl, 1);
    auto *mirDisconnectBtn = new QPushButton(T("断开连接"));
    mirDisconnectBtn->setVisible(false);
    mirScanRow->addWidget(mirDisconnectBtn);
    QObject::connect(mirDisconnectBtn, &QPushButton::clicked, [&] {
        callDaemon(QStringLiteral("castout.disconnect"));
        mirStateLbl->setText(T("已断开"));
        mirStateLbl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::TextSecondary)));
    });
    ml2->addLayout(mirScanRow);
    auto *mirPeersBox = new QVBoxLayout;
    mirPeersBox->setSpacing(4);
    ml2->addLayout(mirPeersBox);
    auto *mirEmpty = mkLabel("", "dim");
    mirEmpty->setWordWrap(true);
    mirEmpty->setVisible(false);
    ml2->addWidget(mirEmpty);
    ml2->addWidget(mkLabel(T("HDCP 内容保护：尚未验证"), "dim"));
    auto *hdcpNote = mkLabel(T("Miracast 协议具备 HDCP 内容保护机制。玲狐的相关支持仍在评估中，尚未通过真机验证，不保证受保护内容可正常投送。"), "dim");
    hdcpNote->setWordWrap(true);
    ml2->addWidget(hdcpNote);
    castStack->addWidget(mirPage);
    QObject::connect(mirScanBtn, &QPushButton::clicked, [&] {
        if (mirScanning) {
            callDaemon(QStringLiteral("castout.scan.stop"));
            mirStateLbl->setText(T("已停止查找"));
            mirStateLbl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::TextSecondary)));
            return;
        }
        const QJsonObject sr2 = callDaemon(QStringLiteral("castout.scan.start"));
        if (!sr2.value("ok").toBool()) {
            const QString e = sr2.value("error").toString();
            mirStateLbl->setText(e.contains(QStringLiteral("busy"))
                ? T("Wi-Fi 正被 LinghuCast 输入占用，请先在「输入」页停止服务。")
                : T("查找失败：") + e);
            mirStateLbl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Error)));
        } else {
            mirStateLbl->setText(T("正在查找附近的 Miracast 设备…"));
            mirStateLbl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Cyan)));
            mirScanBtn->setText(T("停止查找"));
            mirScanning = true;
        }
    });
    QObject::connect(segGroup, &QButtonGroup::idToggled, [castStack](int id, bool on) {
        if (on) castStack->setCurrentIndex(id);
    });

    // 指示灯
    auto *ledCard = mkOutCard(T("指示灯"), nullptr);
    auto *ledHdr = mkLabel(T("只表示灯态，不代表对应功能正在使用"), "dim");
    ledHdr->setWordWrap(true);
    ledCard->addWidget(ledHdr);
    auto *led1Cb = new ToggleSwitch(T("指示灯 1（虚拟显示器指示）"));
    auto *led2Cb = new ToggleSwitch(T("指示灯 2（蓝牙键盘 / Wi-Fi Direct 指示）"));
    auto *ledStatus = mkLabel("", "dim");
    ledStatus->setVisible(false);
    ledCard->addWidget(led1Cb);
    ledCard->addWidget(led2Cb);
    ledCard->addWidget(ledStatus);
    ol->addStretch();

    // ---- 输入（LinghuCast：Wi-Fi Display 接收端） ----
    auto *inPage = new QWidget;
    auto *il = new QVBoxLayout(inPage);
    auto *castOn = new ToggleSwitch(T("开启服务"));
    auto *castStatus = mkLabel(T("服务未开启"), "dim");
    castStatus->setWordWrap(true);
    il->addWidget(castOn);
    il->addWidget(castStatus);
    auto *castPreview = new QLabel(T("连接后显示监看画面"));
    castPreview->setAlignment(Qt::AlignCenter);
    castPreview->setMinimumHeight(180);
    castPreview->setWordWrap(true);
    castPreview->setStyleSheet(QStringLiteral("background: %1; border-radius: 8px; color: %2;").arg(Tok::qs(Tok::Bg2), Tok::qs(Tok::TextSecondary)));
    il->addWidget(castPreview);
    il->addWidget(mkLabel(T("视频采集"), "sub"));
    auto *castRecord = new ToggleSwitch(T("录制"));
    il->addWidget(castRecord);
    auto *castCodecRow = new QHBoxLayout;
    castCodecRow->addWidget(mkLabel(T("编码"), "dim"));
    auto *castCodec = new QComboBox;
    castCodec->addItem(QStringLiteral("H.264"), QStringLiteral("h264"));
    castCodec->addItem(QStringLiteral("HEVC"), QStringLiteral("hevc"));
    castCodec->addItem(T("原始 TS（不转码）"), QStringLiteral("ts"));
    castCodecRow->addWidget(castCodec, 1);
    il->addLayout(castCodecRow);
    auto *castPath = mkLabel(T("保存位置：/var/lib/linghu/cast/rec-<时间>.ts"), "dim");
    castPath->setWordWrap(true);
    QString castSaveDir;
    auto updateCastPath = [&]() {
        if (castSaveDir.isEmpty()) castPath->setText(T("保存位置：/var/lib/linghu/cast/rec-<时间>.ts"));
        else castPath->setText(T("保存位置：") + castSaveDir + QStringLiteral("/rec-<时间>.ts"));
    };
    auto *castDirRow = new QHBoxLayout;
    castDirRow->addWidget(castPath, 1);
    auto *castDirBtn = new QPushButton(T("选择目录…"));
    castDirRow->addWidget(castDirBtn);
    il->addLayout(castDirRow);
    QObject::connect(castDirBtn, &QPushButton::clicked, [&]() {
        const QString d = QFileDialog::getExistingDirectory(vdisp, T("选择保存目录"),
            castSaveDir.isEmpty() ? QDir::homePath() : castSaveDir);
        if (d.isEmpty()) return;
        castSaveDir = d;
        updateCastPath();
    });
    il->addWidget(mkLabel(T("蓝牙"), "sub"));
    auto *castAutoBt = new ToggleSwitch(T("配对设备连接后自动切换蓝牙键盘模式"));
    auto *castAutoFs = new ToggleSwitch(T("自动进入全屏监看"));
    il->addWidget(castAutoBt);
    il->addWidget(castAutoFs);
    il->addWidget(mkLabel(T("蓝牙模式 L1~L4（优先于默认 L1~L4 自定义）"), "sub"));
    auto mkCastAction = [&](const QString &label) -> QComboBox * {
        auto *row = new QHBoxLayout;
        row->addWidget(mkLabel(label, "dim"));
        auto *cb = new QComboBox;
        cb->addItem(T("默认（不覆盖）"), QString());
        cb->addItem(T("录制 / 停止"), QStringLiteral("record_toggle"));
        cb->addItem(T("连接 / 断开屏幕"), QStringLiteral("screen_toggle"));
        cb->addItem(T("连接 / 断开蓝牙"), QStringLiteral("bt_toggle"));
        cb->addItem(T("切换全屏监看"), QStringLiteral("fullscreen_toggle"));
        cb->addItem(T("连接 / 断开虚拟屏幕"), QStringLiteral("vdisplay_toggle"));
        row->addWidget(cb, 1);
        il->addLayout(row);
        return cb;
    };
    auto *castL1 = mkCastAction(QStringLiteral("L1"));
    auto *castL2 = mkCastAction(QStringLiteral("L2"));
    auto *castL3 = mkCastAction(QStringLiteral("L3"));
    auto *castL4 = mkCastAction(QStringLiteral("L4"));
    il->addStretch();
    vtabs->addTab(inPage, T("输入"));
    vtabs->addTab(outPage, T("输出"));
    stack->addWidget(vdisp);

    QObject::connect(castOn, &QCheckBox::toggled, [&](bool on) {
        const QJsonObject r = callDaemon(on ? QStringLiteral("cast.start") : QStringLiteral("cast.stop"));
        if (!r.value("ok").toBool()) {
            QSignalBlocker blk(castOn);
            castOn->setChecked(!on);
            castStatus->setText(T("错误：") + r.value("error").toString());
        }
    });
    QObject::connect(castRecord, &QCheckBox::toggled, [&](bool on) {
        QJsonObject params;
        if (on) params.insert(QStringLiteral("codec"), castCodec->currentData().toString());
        if (on && !castSaveDir.isEmpty()) {
            params.insert(QStringLiteral("path"), castSaveDir + QStringLiteral("/rec-")
                + QString::number(QDateTime::currentSecsSinceEpoch()) + QStringLiteral(".ts"));
        }
        const QJsonObject r = callDaemon(on ? QStringLiteral("cast.record.start") : QStringLiteral("cast.record.stop"), params);
        if (!r.value("ok").toBool()) {
            QSignalBlocker blk(castRecord);
            castRecord->setChecked(!on);
            castStatus->setText(T("错误：") + r.value("error").toString());
        }
    });
    QObject::connect(castCodec, QOverload<int>::of(&QComboBox::currentIndexChanged), [&](int) {
        callDaemon(QStringLiteral("cast.config.set"), {{QStringLiteral("codec"), castCodec->currentData().toString()}});
    });
    QObject::connect(castAutoBt, &QCheckBox::toggled, [&](bool on) {
        callDaemon(QStringLiteral("cast.config.set"), {{QStringLiteral("auto_bt_switch"), on}});
    });
    QObject::connect(castAutoFs, &QCheckBox::toggled, [&](bool on) {
        callDaemon(QStringLiteral("cast.config.set"), {{QStringLiteral("auto_fullscreen"), on}});
    });
    auto castWireAction = [&](QComboBox *cb, const QString &key) {
        QObject::connect(cb, QOverload<int>::of(&QComboBox::currentIndexChanged), [cb, key](int) {
            callDaemon(QStringLiteral("cast.config.set"), {{key, cb->currentData().toString()}});
        });
    };
    castWireAction(castL1, QStringLiteral("l1"));
    castWireAction(castL2, QStringLiteral("l2"));
    castWireAction(castL3, QStringLiteral("l3"));
    castWireAction(castL4, QStringLiteral("l4"));
    {
        const QJsonObject c = callDaemon(QStringLiteral("cast.config.get")).value("result").toObject();
        QSignalBlocker b1(castCodec), b2(castAutoBt), b3(castAutoFs);
        QSignalBlocker b4(castL1), b5(castL2), b6(castL3), b7(castL4);
        int ci = castCodec->findData(c.value("codec").toString());
        castCodec->setCurrentIndex(ci >= 0 ? ci : 0);
        castAutoBt->setChecked(c.value("auto_bt_switch").toBool());
        castAutoFs->setChecked(c.value("auto_fullscreen").toBool());
        auto sel = [](QComboBox *cb, const QString &v) {
            int k = cb->findData(v);
            cb->setCurrentIndex(k >= 0 ? k : 0);
        };
        sel(castL1, c.value("l1").toString());
        sel(castL2, c.value("l2").toString());
        sel(castL3, c.value("l3").toString());
        sel(castL4, c.value("l4").toString());
    }
    bool castLive = false;
    bool castHasFrame = false;
    auto castRefresh = [&]() {
        const QJsonObject r = callDaemon(QStringLiteral("cast.get"));
        if (!r.value("ok").toBool()) return;
        const QJsonObject st = r.value("result").toObject();
        const QString state = st.value("state").toString();
        const QString dev = st.value("device").toString();
        const QString ip = st.value("ip").toString();
        const QString err = st.value("error").toString();
        {
            QSignalBlocker blk(castOn);
            castOn->setChecked(!(state == QStringLiteral("stopped") || state == QStringLiteral("error") || state.isEmpty()));
        }
        {
            QSignalBlocker blk(castRecord);
            castRecord->setChecked(st.value("recording").toBool());
        }
        QString text;
        if (state == QStringLiteral("stopped")) text = T("服务未开启");
        else if (state == QStringLiteral("starting")) text = T("启动中…");
        else if (state == QStringLiteral("waiting")) text = T("等待设备连接：在手机「画面ミラーリング」里选择 Linghu Cast");
        else if (state == QStringLiteral("connected")) text = T("已连接：") + dev + (ip.isEmpty() ? QString() : QStringLiteral("（") + ip + QStringLiteral("）"));
        else if (state == QStringLiteral("streaming")) text = T("正在接收：") + dev + QStringLiteral(" · ") + QString::number(st.value("rtp_packets").toInteger()) + T(" 包");
        else if (state == QStringLiteral("recording")) text = T("录制中：") + dev + QStringLiteral(" · ") + QString::number(st.value("rtp_packets").toInteger()) + T(" 包");
        else if (state == QStringLiteral("error")) text = T("错误：") + err;
        else text = state;
        castStatus->setText(text);
        const bool live = state == QStringLiteral("streaming") || state == QStringLiteral("recording");
        castLive = live;
        if (!live) {
            castHasFrame = false;
            castPreview->setPixmap(QPixmap());
            castPreview->setText(T("连接后显示监看画面"));
        } else if (!castHasFrame) {
            castPreview->setText(T("监看画面（/dev/video10）"));
        }
    };
    auto *castTimer = new QTimer(vdisp);
    QObject::connect(castTimer, &QTimer::timeout, [&]() { castRefresh(); });
    castTimer->start(1000);
    castRefresh();

    QObject::connect(led1Cb, &QCheckBox::toggled, [&](bool on) {
        const QJsonObject r = callDaemon("led.set", {{"index", 1}, {"on", on}});
        if (!r.value("ok").toBool()) {
            QSignalBlocker blk(led1Cb);
            led1Cb->setChecked(!on);
            ledStatus->setText(T("指示灯 1 操作失败：") + r.value("error").toString());
ledStatus->setVisible(true);
            ledStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Error)));
        } else {
            ledStatus->setText(T("已应用"));
ledStatus->setVisible(true);
            ledStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Success)));
        }
    });
    QObject::connect(led2Cb, &QCheckBox::toggled, [&](bool on) {
        const QJsonObject r = callDaemon("led.set", {{"index", 2}, {"on", on}});
        if (!r.value("ok").toBool()) {
            QSignalBlocker blk(led2Cb);
            led2Cb->setChecked(!on);
            ledStatus->setText(T("指示灯 2 操作失败：") + r.value("error").toString());
ledStatus->setVisible(true);
            ledStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Error)));
        } else {
            ledStatus->setText(T("已应用"));
ledStatus->setVisible(true);
            ledStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Success)));
        }
    });
    QObject::connect(vkmsOn, &QCheckBox::toggled, [&](bool on) {
        const QJsonObject r = callDaemon("vdisplay.set", {{"enable", on}});
        if (!r.value("ok").toBool()) {
            const QString vErr = r.value("error").toString();
            if (vErr.startsWith(QStringLiteral("blocked"))) {
                // 期望（关）保留：开关保持关，实际仍在运行由状态标签与 blocked 提示表达
                vStatus->setText(T("当前没有其它显示输出：桌面不允许关掉最后一个屏幕。请先接上显示器再关闭。"));
                vStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Warning)));
            } else {
                QSignalBlocker blk(vkmsOn);
                vkmsOn->setChecked(!on);
                vStatus->setText(T("错误：") + vErr);
                vStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Error)));
            }
vStatus->setVisible(true);
        } else {
            vStatus->setText(QString());
            vStatus->setVisible(false);
        }
    });

    // ================= 设置 =================
    auto *settings = new QWidget;
    auto *sl = new QVBoxLayout(settings);
    sl->addWidget(mkLabel(T("关于设备"), "title"));
    sl->addWidget(mkLabel(T("应用信息"), "sub"));
    auto *aboutRow = new QHBoxLayout;
    auto *logoLabel = new QLabel;
    logoLabel->setFixedSize(84, 84);
    logoLabel->setAlignment(Qt::AlignCenter);
    QString logoPath = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("linghu/linghu-mark.png"));
    if (logoPath.isEmpty()) logoPath = QStringLiteral("/run/current-system/sw/share/linghu/linghu-mark.png");
    QPixmap logoPm(logoPath);
    if (!logoPm.isNull())
        logoLabel->setPixmap(logoPm.scaled(84, 84, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    aboutRow->addWidget(logoLabel);
    auto *aboutText = new QVBoxLayout;
    aboutText->setSpacing(3);
    aboutText->addWidget(mkLabel(T("玲狐（Linghu）v0.2.0"), "sub"));
    auto *aboutInfo = mkLabel(T(
        "开源社区项目 · 非玲珑（Linglong）官方产品\n"
        "组件：linghu-qt 0.2.0 · liblinghu 0.2.0 · linghud 0.2.0\n"
        "许可：MIT + No Capture License 1.1（MITNC-1.1）\n"
        "源码：Kitsunome · projects/msfox-linghu\n"
        "linghud socket: ") + socketPath(), "dim");
    aboutInfo->setWordWrap(true);
    aboutInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
    aboutText->addWidget(aboutInfo);
    aboutRow->addLayout(aboutText, 1);
    sl->addLayout(aboutRow);
    sl->addWidget(mkLabel(T("设备与系统"), "sub"));
    auto *sysinfoLabel = mkLabel(T("读取中…"), "dim");
    sysinfoLabel->setWordWrap(true);
    sysinfoLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    sl->addWidget(sysinfoLabel);
    sl->addWidget(mkLabel(T("组件与依赖"), "sub"));
    auto *depsSummary = mkLabel(T("依赖：读取中…"), "dim");
    sl->addWidget(depsSummary);
    auto *depsList = new QListWidget;
    depsList->setAccessibleName(T("依赖列表"));
    depsList->setWordWrap(true);
    depsList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sl->addWidget(depsList, 0);
    auto *promptTitle = mkLabel(T("缺失依赖提示词"), "sub");
    auto *promptHint = mkLabel(T("检测发现缺少以下项目时自动生成；可复制给 AI 或按其中的 NixOS 修复建议操作。"), "dim");
    promptHint->setWordWrap(true);
    auto *promptEdit = new QPlainTextEdit;
    promptEdit->setReadOnly(true);
    promptEdit->setFixedHeight(240);
    promptEdit->setStyleSheet(QStringLiteral("QPlainTextEdit { font-family: monospace; font-size: 9pt; }"));
    auto *copyPromptBtn = new QPushButton(T("复制提示词"));
    auto *promptBox = new QVBoxLayout;
    promptBox->addWidget(promptTitle);
    promptBox->addWidget(promptHint);
    promptBox->addWidget(promptEdit);
    promptBox->addWidget(copyPromptBtn, 0, Qt::AlignLeft);
    sl->addLayout(promptBox);
    promptTitle->setVisible(false);
    promptHint->setVisible(false);
    promptEdit->setVisible(false);
    copyPromptBtn->setVisible(false);
    QObject::connect(copyPromptBtn, &QPushButton::clicked, [&] {
        QGuiApplication::clipboard()->setText(promptEdit->toPlainText());
    });
    stack->addWidget(settings);

    // ================= 玲狐小姐（本地助手，GPT 设计师会话页规范 2026-12-28） =================
    auto *assistPage = new QWidget;
    assistPage->setObjectName(QStringLiteral("assistPage"));
    auto *asl = new QVBoxLayout(assistPage);
    asl->setContentsMargins(16, 16, 16, 16);
    asl->setSpacing(12);
    // 页头：标题 + 角色 + 新对话
    auto *assistHead = new QHBoxLayout;
    assistHead->setSpacing(8);
    auto *assistTitleLabel = mkLabel(T("玲狐小姐"), "title");
    assistHead->addWidget(assistTitleLabel);
    auto *assistSessionBtn = new QPushButton(T("会话"));
    assistSessionBtn->setObjectName(QStringLiteral("sessionBtn"));
    assistSessionBtn->setAccessibleName(T("会话管理"));
    assistSessionBtn->setAutoDefault(false);
    assistSessionBtn->setFlat(true);
    assistSessionBtn->setMinimumWidth(0);
    assistSessionBtn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    assistSessionBtn->setStyleSheet(QStringLiteral("QPushButton#sessionBtn { text-align: left; border: 1px solid %1; border-radius: 8px; padding: 4px 10px; background: %2; color: %3; }").arg(Tok::qs(Tok::BorderSubtle), Tok::qs(Tok::Bg1), Tok::qs(Tok::TextPrimary)));
    assistHead->addWidget(assistSessionBtn, 1);
    auto *assistClear = new QPushButton(T("新对话"));
    assistClear->setAccessibleName(T("开始新对话"));
    assistHead->addWidget(assistClear);
    asl->addLayout(assistHead);
    auto *assistToolRow = new QHBoxLayout;
    assistToolRow->setSpacing(8);
    auto *assistModelCombo = new WideCombo;
    assistModelCombo->setAccessibleName(T("模型"));
    assistModelCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    assistModelCombo->setMinimumContentsLength(8);
    assistModelCombo->setVisible(false);
    assistModelCombo->view()->setTextElideMode(Qt::ElideNone);
    assistModelCombo->view()->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    QObject::connect(assistModelCombo, &QComboBox::currentTextChanged, [assistModelCombo](const QString &t) { assistModelCombo->setToolTip(t); });
    assistToolRow->addWidget(assistModelCombo, 1);
    qint64 assistCtxLimit = 0;
    auto *assistModelCard = new QPushButton(T("模型"));
    assistModelCard->setObjectName(QStringLiteral("modelCard"));
    assistModelCard->setFlat(true);
    assistModelCard->setAutoDefault(false);
    assistModelCard->setMinimumHeight(44);
    assistModelCard->setAccessibleName(T("模型"));
    assistModelCard->setMinimumWidth(0);
    assistModelCard->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    assistModelCard->setStyleSheet(QStringLiteral("QPushButton#modelCard { text-align: left; background: %1; border: 1px solid %2; border-radius: 10px; padding: 0 12px; color: %3; }").arg(Tok::qs(Tok::Bg2), Tok::qs(Tok::BorderSubtle), Tok::qs(Tok::TextPrimary)));
    assistToolRow->addWidget(assistModelCard, 1);
    auto modelCardParts = [](const QString &id) -> QPair<QString, QString> {
        QString s = QFileInfo(id).fileName();
        if (s.endsWith(QStringLiteral(".gguf"))) s.chop(5);
        static const QRegularExpression shard(QStringLiteral("-\\d{5}-of-\\d{5}$"));
        s.remove(shard);
        static const QRegularExpression ud(QStringLiteral("^(.*)-(UD-[A-Za-z0-9_]+)$"));
        const auto mu = ud.match(s);
        if (mu.hasMatch()) return {mu.captured(1), mu.captured(2)};
        static const QRegularExpression q(QStringLiteral("^(.*)-(IQ\\d[_A-Z0-9]*|Q\\d[_A-Z0-9]*|F\\d[_A-Z0-9]*|BF\\d[_A-Z0-9]*)$"));
        const auto mq = q.match(s);
        if (mq.hasMatch()) return {mq.captured(1), mq.captured(2)};
        return {s, QString()};
    };
    auto updateModelCard = [&]() {
        const QString id = assistModelCombo->currentData().toString();
        if (id.isEmpty()) { assistModelCard->setText(T("模型")); return; }
        const auto parts = modelCardParts(id);
        const QString ctxTxt = assistCtxLimit > 0 ? (assistCtxLimit % 1048576 == 0 ? QStringLiteral("%1M").arg(assistCtxLimit / 1048576) : QLocale().toString(assistCtxLimit)) : QString();
        const bool narrowCard = assistPage->width() > 0 && assistPage->width() < 440;
        QString text;
        if (narrowCard) {
            const int avail = qMax(64, assistModelCard->width() - 24);
            text = QFontMetrics(assistModelCard->font()).elidedText(parts.first, Qt::ElideRight, avail);
            QString second = parts.second;
            if (!ctxTxt.isEmpty()) second += (second.isEmpty() ? QString() : QStringLiteral(" · ")) + ctxTxt;
            if (!second.isEmpty()) text += QStringLiteral("\n") + second;
            text += QStringLiteral(" ›");
        } else {
            text = parts.second.isEmpty() ? parts.first : QStringLiteral("%1  %2").arg(parts.first, parts.second);
            if (!ctxTxt.isEmpty()) text += QStringLiteral(" · ") + ctxTxt;
            text += QStringLiteral(" ›");
        }
        assistModelCard->setText(text);
        assistModelCard->setAccessibleName(parts.first + (parts.second.isEmpty() ? QString() : QStringLiteral(" ") + parts.second) + (ctxTxt.isEmpty() ? QString() : QStringLiteral(" · ") + ctxTxt));
    };
    QObject::connect(assistModelCard, &QPushButton::clicked, [&]() {
        const QString id = assistModelCombo->currentData().toString();
        if (id.isEmpty()) return;
        if (assistModelCombo->count() > 1) {
            QMenu menu;
            for (int i = 0; i < assistModelCombo->count(); ++i) {
                const QString mid = assistModelCombo->itemData(i).toString();
                const auto parts = modelCardParts(mid);
                const QString label = parts.second.isEmpty() ? parts.first : QStringLiteral("%1  %2").arg(parts.first, parts.second);
                QAction *act = menu.addAction(label);
                QObject::connect(act, &QAction::triggered, [&, i]() { assistModelCombo->setCurrentIndex(i); updateModelCard(); });
            }
            menu.exec(assistModelCard->mapToGlobal(QPoint(0, assistModelCard->height())));
            return;
        }
        const auto parts = modelCardParts(id);
        QStringList lines;
        lines << T("模型：%1").arg(parts.first);
        if (!parts.second.isEmpty()) lines << T("量化：%1").arg(parts.second);
        if (assistCtxLimit > 0) lines << T("上下文：%1").arg(QLocale().toString(assistCtxLimit));
        QMessageBox::information(&win, T("模型详情"), lines.join(QLatin1Char('\n')));
    });
    auto *assistModelManage = new QPushButton(T("本地模型 ›"));
    assistModelManage->setAccessibleName(T("本地模型"));
    assistModelManage->setVisible(false);
    assistToolRow->insertWidget(0, assistModelManage);
    auto *assistModeLabel = new QLabel(T("角色"));
    assistToolRow->addWidget(assistModeLabel);
    auto *assistMode = new QComboBox;
    assistMode->setAccessibleName(T("对话角色"));
    assistMode->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    assistMode->setMinimumContentsLength(6);
    assistMode->setMinimumWidth(0);
    assistMode->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    assistMode->addItems({T("自由对话"), T("翻译助手"), T("文本续写"), T("文件解读"), T("会议纪要"), T("周报助手"), T("PC 助手")});
    assistToolRow->addWidget(assistMode);
    asl->addLayout(assistToolRow);
    auto *assistAutoApprove = new QCheckBox(T("自动批准工具调用"));
    assistAutoApprove->setToolTip(T("勾选后，玲狐小姐调用工具（shell_exec、文件写入等）时直接执行，不再弹出确认框。"));
    assistAutoApprove->setAccessibleDescription(T("勾选后工具调用不再弹出确认框，直接执行"));
    {
        QSettings st(QStringLiteral("linghu"), QStringLiteral("linghu-qt"));
        assistAutoApprove->setChecked(st.value(QStringLiteral("assist_auto_approve"), false).toBool());
    }
    QObject::connect(assistAutoApprove, &QCheckBox::toggled, [](bool on) {
        QSettings st(QStringLiteral("linghu"), QStringLiteral("linghu-qt"));
        st.setValue(QStringLiteral("assist_auto_approve"), on);
    });
    asl->addWidget(assistAutoApprove, 0, Qt::AlignLeft);
    auto *assistDesc = new QPushButton(T("本地运行 ⓘ"));
    assistDesc->setFlat(true);
    assistDesc->setAutoDefault(false);
    assistDesc->setStyleSheet(QStringLiteral("text-align: left; border: none; background: transparent; color: %1;").arg(Tok::qs(Tok::TextMuted)));
    assistDesc->setAccessibleName(T("本地助手详情"));
    asl->addWidget(assistDesc, 0, Qt::AlignLeft);
    QObject::connect(assistDesc, &QPushButton::clicked, [&]() {
        QDialog dlg(&win);
        dlg.setWindowTitle(T("本地助手详情"));
        dlg.setMinimumWidth(420);
        auto *dv = new QVBoxLayout(&dlg);
        dv->setContentsMargins(16, 14, 16, 14);
        dv->setSpacing(8);
        auto *d1 = new QLabel(T("本地运行（llama.cpp · 127.0.0.1:8080）· 社区项目 Linghu 的 AI 助手，非玲珑官方助手"));
        d1->setWordWrap(true);
        d1->setTextInteractionFlags(Qt::TextSelectableByMouse);
        dv->addWidget(d1);
        QString webText;
        const QJsonValue wv = readDeclaredComponents().value(QStringLiteral("webSearch"));
        if (webToolsEnabled()) webText = T("联网搜索已启用（本地 SearXNG）");
        else if (wv.isBool() && !wv.toBool()) webText = T("系统配置已禁用联网搜索与网页读取。若要启用，请检查 NixOS 的 services.linghu.webSearch。");
        else webText = T("未配置联网工具");
        auto *d2 = new QLabel(webText);
        d2->setWordWrap(true);
        d2->setTextInteractionFlags(Qt::TextSelectableByMouse);
        dv->addWidget(d2);
        auto *dr = new QHBoxLayout;
        dr->addStretch(1);
        auto *dclose = new QPushButton(T("关闭"));
        dclose->setAutoDefault(false);
        dr->addWidget(dclose);
        dv->addLayout(dr);
        QObject::connect(dclose, &QPushButton::clicked, &dlg, &QDialog::accept);
        dlg.exec();
    });
    auto *assistGoalCard = new GoalCard;
    asl->addWidget(assistGoalCard);

    // 消息区：欢迎块 / 历史（QScrollArea；整页不再滚动）
    auto *assistMessageStack = new QStackedWidget;
    assistMessageStack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    assistMessageStack->setMinimumHeight(0);
    auto *assistWelcome = new QWidget;
    auto *welcomeLay = new QVBoxLayout(assistWelcome);
    welcomeLay->setContentsMargins(24, 16, 24, 16);
    welcomeLay->setSpacing(0);
    welcomeLay->addStretch(45);
    auto *welcomeLogo = new QLabel;
    welcomeLogo->setAlignment(Qt::AlignHCenter);
    welcomeLogo->setPixmap(assistantAvatarPixmap(48, win.devicePixelRatioF()));
    welcomeLay->addWidget(welcomeLogo);
    welcomeLay->addSpacing(12);
    auto *welcomeTitle = new QLabel(T("想从哪件事开始？"));
    welcomeTitle->setAlignment(Qt::AlignHCenter);
    {
        QFont f = welcomeTitle->font();
        f.setPointSizeF(f.pointSizeF() * 1.2);
        f.setBold(true);
        welcomeTitle->setFont(f);
    }
    welcomeLay->addWidget(welcomeTitle);
    welcomeLay->addSpacing(8);
    auto *welcomeSub = new QLabel(T("直接输入问题，或选一个开头再补充。"));
    welcomeSub->setAlignment(Qt::AlignHCenter);
    welcomeSub->setWordWrap(true);
    welcomeLay->addWidget(welcomeSub);
    welcomeLay->addSpacing(16);
    auto *welcomeBtns = new QWidget;
    auto *welcomeBtnLay = new QHBoxLayout(welcomeBtns);
    welcomeBtnLay->setContentsMargins(0, 0, 0, 0);
    welcomeBtnLay->setSpacing(8);
    auto *welcomeTodo = new QPushButton(T("整理待办"));
    auto *welcomeErr = new QPushButton(T("解释报错"));
    welcomeBtnLay->addStretch(1);
    welcomeBtnLay->addWidget(welcomeTodo);
    welcomeBtnLay->addWidget(welcomeErr);
    welcomeBtnLay->addStretch(1);
    welcomeLay->addWidget(welcomeBtns);
    welcomeLay->addStretch(55);
    auto *assistChatPage = new QWidget;
    auto *chatPageLay = new QVBoxLayout(assistChatPage);
    chatPageLay->setContentsMargins(0, 0, 0, 0);
    auto *assistChatScroll = new ChatScroll;
    assistChatScroll->setAccessibleName(T("对话记录"));
    assistChatScroll->setFrameShape(QFrame::NoFrame);
    assistChatScroll->setWidgetResizable(true);
    assistChatScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *assistChatInner = new QWidget;
    assistChatInner->setMaximumWidth(760);
    auto *assistChatLay = new QVBoxLayout(assistChatInner);
    assistChatLay->setContentsMargins(12, 12, 12, 12);
    assistChatLay->setSpacing(10);
    assistChatLay->addStretch(1);
    assistChatScroll->setWidget(assistChatInner);
    assistChatScroll->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    chatPageLay->addWidget(assistChatScroll);
    assistMessageStack->addWidget(assistWelcome);
    assistMessageStack->addWidget(assistChatPage);
    assistMessageStack->setCurrentWidget(assistWelcome);
    asl->addWidget(assistMessageStack, 1);

    // 状态条（输入上方）
    auto *assistStatusRow = new QHBoxLayout;
    assistStatusRow->setSpacing(8);
    auto *assistStatusIcon = new QLabel;
    assistStatusRow->addWidget(assistStatusIcon);
    auto *assistStatusLabel = new QLabel(T("正在检查本地助手…"));
    assistStatusLabel->setAccessibleName(T("本地助手状态"));
    assistStatusLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    assistStatusLabel->setWordWrap(true);
    assistStatusRow->addWidget(assistStatusLabel, 1);
    auto *assistRecheck = new QPushButton(T("重新检查"));
    assistRecheck->setVisible(false);
    assistStatusRow->addWidget(assistRecheck);
    auto *assistStopBtn = new QPushButton(T("停止"));
    assistStopBtn->setVisible(false);
    assistStatusRow->addWidget(assistStopBtn);
    auto *assistLatestBtn = new QPushButton(T("回到最新"));
    assistLatestBtn->setVisible(false);
    assistStatusRow->addWidget(assistLatestBtn);
    auto *assistCopyBtn = new QPushButton(T("复制回复"));
    assistCopyBtn->setAccessibleName(T("复制最近一条完整回复"));
    assistCopyBtn->setEnabled(false);
    assistStatusRow->addWidget(assistCopyBtn);
    asl->addLayout(assistStatusRow);

    // 输入卡：多行输入 + 快捷键提示 + 发送
    auto *assistInputCard = new QFrame;
    assistInputCard->setObjectName(QStringLiteral("assistInputCard"));
    auto *inputCardLay = new QVBoxLayout(assistInputCard);
    inputCardLay->setContentsMargins(12, 12, 12, 12);
    inputCardLay->setSpacing(8);
    auto *assistInputEdit = new ChatInput;
    assistInputEdit->setObjectName(QStringLiteral("assistInput"));
    assistInputEdit->setAccessibleName(T("消息输入"));
    assistInputEdit->setAccessibleDescription(T("Shift+Enter 发送，Enter 换行"));
    assistInputEdit->setPlaceholderText(T("输入内容…  Shift+Enter 发送 · Enter 换行"));
    assistInputEdit->setFrameShape(QFrame::NoFrame);
    assistInputEdit->setTabChangesFocus(true);
    inputCardLay->addWidget(assistInputEdit);
    auto *inputFoot = new QHBoxLayout;
    inputFoot->setSpacing(8);
    struct AssistStatsData {
        int turns = 0, steps = 0, cachedTurns = 0;
        double prompt = 0, completion = 0, genMs = 0, genN = 0, cached = 0;
        int windowUsed = 0;
    };
    auto statsData = std::make_shared<AssistStatsData>();
    auto statsNarrow = std::make_shared<bool>(false);
    std::function<void()> refreshSessionStatsLater;
    std::function<void()> assistApplyNarrow;
    auto *assistStatsBtn = new QPushButton;
    assistStatsBtn->setObjectName(QStringLiteral("statsBtn"));
    assistStatsBtn->setFlat(true);
    assistStatsBtn->setAutoDefault(false);
    assistStatsBtn->setMinimumHeight(44);
    assistStatsBtn->setEnabled(false);
    assistStatsBtn->setAccessibleName(T("会话统计"));
    assistStatsBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    assistStatsBtn->setStyleSheet(QStringLiteral("QPushButton#statsBtn { text-align: left; border: none; background: transparent; padding: 0; color: %1; } QPushButton#statsBtn:focus { border: 1px solid %2; border-radius: 6px; }").arg(Tok::qs(Tok::TextMuted), Tok::qs(Tok::FocusRing)));
    inputFoot->addWidget(assistStatsBtn, 1);
    auto *assistSend = new QPushButton(T("发送"));
    assistSend->setObjectName(QStringLiteral("assistSend"));
    assistSend->setAccessibleName(T("发送消息"));
    assistSend->setMinimumSize(88, 36);
    assistSend->setEnabled(false);
    inputFoot->addWidget(assistSend);
    inputCardLay->addLayout(inputFoot);
    asl->addWidget(assistInputCard);
    auto *assistHost = new AssistHost(assistPage);
    auto *assistScroll = new QScrollArea;
    assistScroll->setAccessibleName(T("玲狐小姐页面"));
    assistScroll->setFrameShape(QFrame::NoFrame);
    assistScroll->setWidgetResizable(true);
    assistScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    assistScroll->setWidget(assistHost);
    contentStack->addWidget(assistScroll);
    // ================= GPU（配置隶属性能配置档，非全局） =================
    auto *gpuPage = new QWidget;
    auto *gpl = new QVBoxLayout(gpuPage);
    gpl->addWidget(mkLabel(T("核显调校"), "title"));
    auto *gpuIntro = mkLabel(T("GPU 配置随性能配置档保存；系统模式下不施加。"), "dim");
    gpuIntro->setWordWrap(true);
    gpuIntro->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    gpl->addWidget(gpuIntro);
    auto *gpuActiveLabel = mkLabel(T("正在生效：读取中…"), "");
    {
        QFont af = gpuActiveLabel->font();
        af.setBold(true);
        gpuActiveLabel->setFont(af);
    }
    gpl->addWidget(gpuActiveLabel);
    auto *gpuProfRow = new QHBoxLayout;
    gpuProfRow->addWidget(mkLabel(T("配置档"), "dim"));
    auto *gpuProf = new QComboBox;
    gpuProf->setAccessibleName(T("GPU 配置档"));
    gpuProf->addItems({T("高性能 · 带电"), T("长续航 · 带电"), T("低噪音 · 带电"),
                       T("高性能 · 离电"), T("长续航 · 离电"), T("低噪音 · 离电"), T("专家（手动）")});
    const QStringList gpuIds{"perf", "battery", "quiet", "perf_dc", "battery_dc", "quiet_dc", "manual"};
    gpuProfRow->addWidget(gpuProf, 1);
    gpl->addLayout(gpuProfRow);
    auto *gpuStatus = mkLabel("", "dim");
    gpuStatus->setWordWrap(true);
    gpuStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    gpl->addWidget(gpuStatus);
    gpl->addWidget(mkLabel(T("GPU 性能级别（自动超频/降频）"), "sub"));
    auto *gpuAuto = new QRadioButton(T("自动（驱动按负载调频）"));
    auto *gpuHigh = new QRadioButton(T("高性能（强制最高 SCLK 2700 MHz）"));
    auto *gpuLow = new QRadioButton(T("低功耗（强制最低 SCLK 800 MHz）"));
    gpl->addWidget(gpuAuto);
    gpl->addWidget(gpuHigh);
    gpl->addWidget(gpuLow);
    auto *gpuPlHint = mkLabel(T("通过 amdgpu power_dpm_force_performance_level 设置；SCLK 最高 2700 MHz（OD 范围 800–2700，不能超出）。"), "dim");
    gpuPlHint->setWordWrap(true);
    gpuPlHint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto *gpuGttRow = new QHBoxLayout;
    gpuGttRow->addWidget(mkLabel(T("GTT 共享显存（0 = 不改）"), "dim"));
    auto *gpuGtt = new QSpinBox;
    gpuGtt->setAccessibleName(T("GTT 共享显存（0=不改）"));
    gpuGtt->setRange(0, 64);
    gpuGtt->setSuffix(" GiB");
    gpuGtt->setSpecialValueText(T("不改"));
    gpuGttRow->addWidget(gpuGtt);
    gpuGttRow->addStretch(1);
    gpl->addLayout(gpuGttRow);
    auto *gpuUma = mkLabel("", "dim");
    gpuUma->setWordWrap(true);
    gpuUma->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    gpl->addWidget(gpuUma);
    auto *gpuBtnRow = new QHBoxLayout;
    auto *gpuSave = new QPushButton(T("保存到配置档"));
    gpuSave->setAccessibleName(T("保存到配置档"));
    gpuSave->setObjectName("primary");
    gpuSave->setMinimumHeight(40);
    auto *gpuApplyBtn = new QPushButton(T("应用并验证"));
    gpuApplyBtn->setAccessibleName(T("应用并验证"));
    gpuApplyBtn->setMinimumHeight(40);
    auto *gpuClear = new QPushButton(T("清除"));
    gpuClear->setAccessibleName(T("清除 GPU 配置"));
    gpuClear->setObjectName("danger");
    gpuClear->setMinimumHeight(40);
    gpuBtnRow->addWidget(gpuSave);
    gpuBtnRow->addWidget(gpuApplyBtn);
    gpuBtnRow->addWidget(gpuClear);
    gpuBtnRow->addStretch();
    gpl->addWidget(mkLabel(T("验证会先保存，约 5 秒"), "dim"));
    gpl->addLayout(gpuBtnRow);
    auto *gpuVerifyLabel = mkLabel("", "dim");
    gpuVerifyLabel->setWordWrap(true);
    gpuVerifyLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    gpl->addWidget(gpuVerifyLabel);
    auto *gpuAutoApply = new QCheckBox(T("开机自动应用（需先通过负载验证）"));
    gpl->addWidget(gpuAutoApply);
    auto *gpuNote = mkLabel(T("UMA 显存（carve-out）由 BIOS 启动时分配，Linux 运行期不能改；要改需重启进 BIOS：F2 → Advanced → GFX Configuration → iGPU Configuration=UMA_SPECIFIED → UMA Frame buffer Size → F10。"), "dim");
    gpuNote->setWordWrap(true);
    gpuNote->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    gpl->addWidget(gpuPlHint);
    gpl->addWidget(gpuNote);
    gpl->addStretch();
    stack->addWidget(gpuPage);
    bool gpuDirty = false;
    bool gpuProfileInit = false;

    // 常规侧栏顺序：功能页 → 助手 → 设置（设置永远在最后）
    stack->removeWidget(settings);
    stack->addWidget(settings);

    // ================= 首页（无侧栏）：系统状态 + 功能入口 =================
    auto *homeLay = new QVBoxLayout(homePage);
    homeLay->setContentsMargins(32, 24, 32, 24);
    homeLay->setSpacing(16);
    auto *hBrandRow = new QHBoxLayout;
    auto *hBrandCol = new QVBoxLayout;
    hBrandCol->setSpacing(0);
    hBrandCol->addWidget(mkLabel(T("玲狐 Linghu"), "title"));
    hBrandCol->addWidget(mkLabel(T("口袋玲珑"), "dim"));
    hBrandRow->addLayout(hBrandCol);
    hBrandRow->addStretch(1);
    auto *homeConn = mkLabel(T("正在连接…"), "dim");
    hBrandRow->addWidget(homeConn, 0, Qt::AlignRight | Qt::AlignVCenter);
    auto *homeSettingsBtn = new QToolButton;
    homeSettingsBtn->setText(T("设置"));
    homeSettingsBtn->setAutoRaise(true);
    homeSettingsBtn->setCursor(Qt::PointingHandCursor);
    homeSettingsBtn->setAccessibleName(T("设置"));
    homeSettingsBtn->setStyleSheet(QStringLiteral("QToolButton { color: %1; background: transparent; border: none; } QToolButton:hover { color: %2; }").arg(Tok::qs(Tok::TextSecondary), Tok::qs(Tok::Cyan)));
    hBrandRow->addWidget(homeSettingsBtn, 0, Qt::AlignRight | Qt::AlignVCenter);
    homeLay->addLayout(hBrandRow);
    // ---- 设置页（无侧栏，从主页「设置」进入；不进侧栏也不进八宫格）----
    auto *hsScroll = new QScrollArea;
    hsScroll->setFrameShape(QFrame::NoFrame);
    hsScroll->setWidgetResizable(true);
    hsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *hsPage = new QWidget;
    auto *hsLay = new QVBoxLayout(hsPage);
    hsLay->setContentsMargins(32, 24, 32, 16);
    hsLay->setSpacing(16);
    auto *hsHead = new QHBoxLayout;
    auto *hsBack = new QToolButton;
    hsBack->setText(QStringLiteral("‹"));
    hsBack->setAutoRaise(true);
    hsBack->setFixedSize(36, 36);
    hsBack->setAccessibleName(T("返回主页"));
    hsBack->setToolTip(T("返回主页"));
    hsHead->addWidget(hsBack);
    hsHead->addWidget(mkLabel(T("设置"), "title"));
    hsHead->addStretch(1);
    hsLay->addLayout(hsHead);
    auto mkSection = [&](const QString &title, const QString &tag) -> QVBoxLayout * {
        auto *card = new QFrame;
        card->setObjectName(QStringLiteral("settingsCard"));
        card->setStyleSheet(QStringLiteral("QFrame#settingsCard { background-color: %1; border: 1px solid %2; border-radius: 14px; }").arg(Tok::qs(Tok::Bg1), Tok::qs(Tok::BorderSubtle)));
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(24, 20, 24, 20);
        cl->setSpacing(10);
        auto *tr = new QHBoxLayout;
        tr->addWidget(mkLabel(title, "sub"));
        tr->addStretch(1);
        if (!tag.isEmpty()) {
            auto *tl = new QLabel(tag);
            tl->setStyleSheet(QStringLiteral("color: %1; background: %2; border-radius: 5px; padding: 2px 8px; font-size: 11px;").arg(Tok::qs(Tok::TextSecondary), Tok::qs(Tok::Bg2)));
            tr->addWidget(tl);
        }
        cl->addLayout(tr);
        hsLay->addWidget(card);
        return cl;
    };
    auto *secConn = mkSection(T("远程连接"), QStringLiteral("linghud TCP"));
    auto *connSub = mkLabel(T("允许 DSH 插件通过 TCP 连接到此设备。JSON-lines 无鉴权——只给受信网络开放。"), "dim");
    connSub->setWordWrap(true);
    secConn->addWidget(connSub);
    auto *tcpOn = new ToggleSwitch(T("启用远程连接"));
    secConn->addWidget(tcpOn);
    auto *portRow = new QHBoxLayout;
    portRow->addWidget(mkLabel(T("监听端口"), "dim"));
    portRow->addStretch(1);
    auto *portSpin = new QSpinBox;
    portSpin->setRange(1024, 65535);
    portSpin->setFixedWidth(120);
    portRow->addWidget(portSpin);
    secConn->addLayout(portRow);
    secConn->addWidget(mkLabel(T("监听范围"), "dim"));
    auto *scopeRow = new QHBoxLayout;
    scopeRow->setSpacing(24);
    auto *scLocal = new QRadioButton(T("仅本机"));
    auto *scUsb4 = new QRadioButton(T("USB4"));
    auto *scLan = new QRadioButton(T("局域网（IPv4 + IPv6）"));
    scLocal->setToolTip(QStringLiteral("127.0.0.1"));
    scUsb4->setToolTip(QStringLiteral("169.254.20.3"));
    auto *scopeGroup = new QButtonGroup(hsPage);
    scopeGroup->addButton(scLocal, 0);
    scopeGroup->addButton(scUsb4, 1);
    scopeGroup->addButton(scLan, 2);
    scopeRow->addWidget(scLocal);
    scopeRow->addWidget(scUsb4);
    scopeRow->addWidget(scLan);
    scopeRow->addStretch(1);
    secConn->addLayout(scopeRow);
    auto *scopeHint = mkLabel(QString(), "dim");
    scopeHint->setWordWrap(true);
    secConn->addWidget(scopeHint);
    auto updateScopeHint = [&] {
        const int id = scopeGroup->checkedId();
        scopeHint->setText(id == 0 ? T("仅允许此设备上的程序连接。")
            : (id == 1 ? T("允许通过 USB4（thunderbolt0）连接的设备访问。")
                       : T("允许局域网内的设备连接。请仅在可信网络中启用。")));
    };
    auto *connState = mkLabel(QString(), "dim");
    secConn->addWidget(connState);
    auto *secVdisp = mkSection(T("虚拟显示器"), QString());
    auto *vdSync = new ToggleSwitch(T("显示器插拔后同步状态"));
    auto *vdSyncHint = mkLabel(T("接入或拔出显示器时，按「虚拟屏幕 → 输出」中的开关设置，自动开启或关闭虚拟显示器。"), "dim");
    vdSyncHint->setWordWrap(true);
    secVdisp->addWidget(vdSync);
    secVdisp->addWidget(vdSyncHint);
    auto *vdHeadless = new ToggleSwitch(T("启动时无屏自动开启"));
    auto *vdHeadlessHint = mkLabel(T("玲狐启动时，如果未检测到物理显示器，自动开启虚拟显示器，以便远程访问桌面。"), "dim");
    vdHeadlessHint->setWordWrap(true);
    secVdisp->addWidget(vdHeadless);
    secVdisp->addWidget(vdHeadlessHint);
    auto *secHud = mkSection(T("快捷键"), QString());
    auto *hudOn = new ToggleSwitch(T("启用快捷键 HUD"));
    auto *hudHint = mkLabel(T("点按一次 Win 键，松开后再次按住，即可显示快捷键提示。"), "dim");
    hudHint->setWordWrap(true);
    secHud->addWidget(hudOn);
    secHud->addWidget(hudHint);
    auto *hudSupp = new ToggleSwitch(T("防止系统菜单弹出"));
    auto *hudSuppHint = mkLabel(T("使用快捷键 HUD 时，阻止 Win 键唤出系统应用程序启动器。"), "dim");
    hudSuppHint->setWordWrap(true);
    secHud->addWidget(hudSupp);
    secHud->addWidget(hudSuppHint);
    auto applyHudDeps = [&] {
        const bool on = hudOn->isChecked();
        hudSupp->setEnabled(on);
        hudSuppHint->setText(on
            ? T("使用快捷键 HUD 时，阻止 Win 键唤出系统应用程序启动器。")
            : T("启用快捷键 HUD 后可用。"));
    };
    auto *secStart = mkSection(T("启动"), QString());
    auto *autoOn = new ToggleSwitch(T("登录时自动启动玲狐"));
    secStart->addWidget(autoOn);
    auto *secNotify = mkSection(T("通知"), QString());
    auto *notifyConn = new ToggleSwitch(T("DSH 插件连接时"));
    auto *notifyAct = new ToggleSwitch(T("DSH 插件操作时"));
    secNotify->addWidget(notifyConn);
    secNotify->addWidget(notifyAct);
    hsLay->addStretch(1);
    auto *hsStatus = mkLabel(QString(), "dim");
    hsStatus->setWordWrap(true);
    hsLay->addWidget(hsStatus);
    auto *hsBtnRow = new QHBoxLayout;
    hsBtnRow->addStretch(1);
    auto *hsCancel = new QPushButton(T("取消"));
    auto *hsSave = new QPushButton(T("保存更改"));
    hsBtnRow->addWidget(hsCancel);
    hsBtnRow->addWidget(hsSave);
    hsLay->addLayout(hsBtnRow);
    hsScroll->setWidget(hsPage);
    shellStack->addWidget(hsScroll);

    auto autostartPath = [&] { return QDir::homePath() + QStringLiteral("/.config/autostart/linglong-qt.desktop"); };
    auto autostartEnabled = [&] {
        QFile f(autostartPath());
        if (!f.exists()) return true;   // 没有用户覆盖时，系统级 /etc/xdg/autostart/linglong-qt.desktop 生效
        if (!f.open(QIODevice::ReadOnly)) return false;
        return !QString::fromUtf8(f.readAll()).contains(QStringLiteral("Hidden=true"));
    };
    bool hsLoaded = false;
    bool snapTcp = true, snapAuto = true, snapNc = true, snapNa = true;
    bool snapVdSync = false, snapVdHeadless = false;
    bool snapHud = true, snapHudSupp = true;
    int snapPort = 1053, snapScope = 2;
    auto updateDirty = [&] {
        if (!hsLoaded) { hsSave->setEnabled(false); return; }
        const int scope = scopeGroup->checkedId() < 0 ? 2 : scopeGroup->checkedId();
        hsSave->setEnabled(tcpOn->isChecked() != snapTcp || portSpin->value() != snapPort
            || scope != snapScope || autoOn->isChecked() != snapAuto
            || notifyConn->isChecked() != snapNc || notifyAct->isChecked() != snapNa
            || vdSync->isChecked() != snapVdSync || vdHeadless->isChecked() != snapVdHeadless
            || hudOn->isChecked() != snapHud || hudSupp->isChecked() != snapHudSupp);
    };
    QObject::connect(tcpOn, &QCheckBox::toggled, [&](bool on) {
        portSpin->setEnabled(on);
        scLocal->setEnabled(on);
        scUsb4->setEnabled(on);
        scLan->setEnabled(on);
        updateDirty();
    });
    QObject::connect(portSpin, QOverload<int>::of(&QSpinBox::valueChanged), [&](int) { updateDirty(); });
    QObject::connect(scopeGroup, &QButtonGroup::idToggled, [&](int, bool on) { if (on) { updateScopeHint(); updateDirty(); } });
    QObject::connect(autoOn, &QCheckBox::toggled, [&](bool) { updateDirty(); });
    QObject::connect(notifyConn, &QCheckBox::toggled, [&](bool) { updateDirty(); });
    QObject::connect(notifyAct, &QCheckBox::toggled, [&](bool) { updateDirty(); });
    QObject::connect(vdSync, &QCheckBox::toggled, [&](bool) { updateDirty(); });
    QObject::connect(vdHeadless, &QCheckBox::toggled, [&](bool) { updateDirty(); });
    QObject::connect(hudOn, &QCheckBox::toggled, [&](bool) { applyHudDeps(); updateDirty(); });
    QObject::connect(hudSupp, &QCheckBox::toggled, [&](bool) { updateDirty(); });

    auto hsLoad = [&] {
        const QJsonObject r = callDaemon(QStringLiteral("settings.get"));
        if (!r.value("ok").toBool()) {
            hsStatus->setText(T("读取设置失败：") + r.value("error").toString());
            hsLoaded = false;
            hsSave->setEnabled(false);
            return;
        }
        const QJsonObject res = r.value("result").toObject();
        const QJsonObject tcp = res.value("tcp").toObject();
        const QJsonObject nt = res.value("notify").toObject();
        tcpOn->setChecked(tcp.value("enabled").toBool());
        portSpin->setValue(tcp.value("port").toInt(1053));
        const QString sc = tcp.value("scope").toString(QStringLiteral("lan"));
        if (sc == QLatin1String("loopback")) scLocal->setChecked(true);
        else if (sc == QLatin1String("usb4")) scUsb4->setChecked(true);
        else scLan->setChecked(true);
        updateScopeHint();
        notifyConn->setChecked(nt.value("connect").toBool());
        notifyAct->setChecked(nt.value("action").toBool());
        const QJsonObject vd = res.value("vdisplay").toObject();
        vdSync->setChecked(vd.value("sync_hotplug").toBool());
        vdHeadless->setChecked(vd.value("auto_headless").toBool());
        const QJsonObject hd = res.value("hud").toObject();
        hudOn->setChecked(hd.value("enabled").toBool(true));
        hudSupp->setChecked(hd.value("suppress_menu").toBool(true));
        applyHudDeps();
        autoOn->setChecked(autostartEnabled());
        connState->setText(tcp.value("listening").toBool()
            ? T("正在监听：") + tcp.value("bound").toString() : T("未监听"));
        snapTcp = tcpOn->isChecked();
        snapPort = portSpin->value();
        snapScope = scopeGroup->checkedId();
        snapNc = notifyConn->isChecked();
        snapNa = notifyAct->isChecked();
        snapVdSync = vdSync->isChecked();
        snapVdHeadless = vdHeadless->isChecked();
        snapHud = hudOn->isChecked();
        snapHudSupp = hudSupp->isChecked();
        snapAuto = autoOn->isChecked();
        hsLoaded = true;
        hsStatus->setText(QString());
        updateDirty();
    };
    QObject::connect(hsSave, &QPushButton::clicked, [&] {
        QJsonObject p;
        p.insert(QStringLiteral("tcp_enabled"), tcpOn->isChecked());
        p.insert(QStringLiteral("tcp_port"), portSpin->value());
        const int sid = scopeGroup->checkedId();
        p.insert(QStringLiteral("tcp_scope"), sid == 0 ? QStringLiteral("loopback") : (sid == 1 ? QStringLiteral("usb4") : QStringLiteral("lan")));
        p.insert(QStringLiteral("notify_connect"), notifyConn->isChecked());
        p.insert(QStringLiteral("notify_action"), notifyAct->isChecked());
        p.insert(QStringLiteral("vdisplay_sync_hotplug"), vdSync->isChecked());
        p.insert(QStringLiteral("vdisplay_auto_headless"), vdHeadless->isChecked());
        p.insert(QStringLiteral("hud_enabled"), hudOn->isChecked());
        p.insert(QStringLiteral("hud_suppress_menu"), hudSupp->isChecked());
        const QJsonObject r = callDaemon(QStringLiteral("settings.set"), p);
        if (!r.value("ok").toBool()) {
            hsStatus->setText(T("保存失败：") + r.value("error").toString());
            return;
        }
        QFile af(autostartPath());
        if (autoOn->isChecked()) {
            if (af.exists()) af.remove();  // 回到系统级自启
        } else {
            QDir().mkpath(QDir::homePath() + QStringLiteral("/.config/autostart"));
            if (!af.open(QIODevice::WriteOnly | QIODevice::Text)) {
                hsStatus->setText(T("自启设置写入失败"));
                return;
            }
            af.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=玲狐\nExec=/run/current-system/sw/bin/linghu-qt --tray\nHidden=true\n").toUtf8());
            af.close();
        }
        hsLoad();
        hsStatus->setText(T("已保存"));
    });
    QObject::connect(hsBack, &QToolButton::clicked, [&] { shellStack->setCurrentWidget(homeScroll); });
    QObject::connect(hsCancel, &QPushButton::clicked, [&] { hsLoad(); shellStack->setCurrentWidget(homeScroll); });
    QObject::connect(homeSettingsBtn, &QToolButton::clicked, [&] {
        hsLoad();
        shellStack->setCurrentWidget(hsScroll);
    });

    auto *hTop = new QGridLayout;
    auto *hCard = new QFrame;
    hCard->setObjectName("homeCard");
    hCard->setStyleSheet(QStringLiteral("QFrame#homeCard { background-color: %1; color: %2; border: 1px solid %3; border-radius: 12px; }").arg(Tok::qs(Tok::Bg1), Tok::qs(Tok::TextPrimary), Tok::qs(Tok::BorderSubtle)));
    auto *hCardL = new QVBoxLayout(hCard);
    hCardL->setContentsMargins(20, 16, 20, 16);
    hCardL->setSpacing(10);
    auto *hTitleRow = new QHBoxLayout;
    hTitleRow->addWidget(mkLabel(T("系统状态"), "sub"));
    hTitleRow->addStretch(1);
    auto *homeElecBtn = new QToolButton;
    homeElecBtn->setText(T("电气详情") + QStringLiteral(" ▾"));
    homeElecBtn->setCheckable(true);
    homeElecBtn->setAutoRaise(true);
    homeElecBtn->setCursor(Qt::PointingHandCursor);
    homeElecBtn->setStyleSheet(QStringLiteral("QToolButton { color: %1; background: transparent; border: none; } QToolButton:hover { color: %2; }").arg(Tok::qs(Tok::TextSecondary), Tok::qs(Tok::Cyan)));
    homeElecBtn->setVisible(false);
    hTitleRow->addWidget(homeElecBtn);
    hCardL->addLayout(hTitleRow);
    auto *hMetrics = new QHBoxLayout;
    hMetrics->setSpacing(24);
    struct HomeMetric { QLabel *val; QLabel *sub; QProgressBar *bar; };
    auto metric = [&](const QString &cap, bool withBar) -> HomeMetric {
        auto *col = new QVBoxLayout;
        col->setSpacing(2);
        auto *val = mkLabel("—");
        val->setStyleSheet("font-size: 15pt; font-weight: 600;");
        auto *sub = mkLabel("", "dim");
        col->addWidget(val);
        col->addWidget(sub);
        QProgressBar *bar = nullptr;
        if (withBar) {
            bar = new QProgressBar;
            bar->setTextVisible(false);
            bar->setFixedHeight(5);
            bar->setRange(0, 1000);
            bar->setValue(0);
            bar->setStyleSheet(QStringLiteral("QProgressBar { background: %1; border: none; border-radius: 2px; } QProgressBar::chunk { background: %2; border-radius: 2px; }").arg(Tok::qs(Tok::Bg2), Tok::qs(Tok::Cyan)));
            col->addWidget(bar);
        }
        col->addWidget(mkLabel(cap, "dim"));
        hMetrics->addLayout(col, 1);
        return HomeMetric{val, sub, bar};
    };
    auto homeCpu = metric(T("CPU"), true);
    auto homeGpu = metric(T("GPU"), true);
    auto homePwr = metric(T("功耗"), false);
    auto homeFan = metric(T("风扇"), false);
    hCardL->addLayout(hMetrics);
    // 电压 / 电流：默认折叠；有读数时标题行的「电气详情」可展开
    auto *homeElec = new QFrame;
    homeElec->setObjectName("elecPanel");
    homeElec->setStyleSheet(QStringLiteral("QFrame#elecPanel { background-color: %1; border-radius: 8px; }").arg(Tok::qs(Tok::Bg2)));
    auto *elecGrid = new QGridLayout(homeElec);
    elecGrid->setContentsMargins(12, 10, 12, 10);
    elecGrid->setHorizontalSpacing(16);
    elecGrid->setVerticalSpacing(2);
    struct ElecRow { QLabel *name; QLabel *volt; QLabel *amp; };
    auto mkElec = [&](int row, const QString &name) -> ElecRow {
        auto *n = mkLabel(name, "dim");
        auto *v = mkLabel("—");
        auto *a = mkLabel("—");
        elecGrid->addWidget(n, row, 0);
        elecGrid->addWidget(v, row, 1, Qt::AlignRight);
        elecGrid->addWidget(a, row, 2, Qt::AlignRight);
        return ElecRow{n, v, a};
    };
    auto elecGpu = mkElec(1, T("GPU"));
    auto elecCpu = mkElec(2, T("CPU"));
    auto elecBat = mkElec(3, T("电池"));
    elecGrid->addWidget(mkLabel(T("电压"), "dim"), 0, 1, Qt::AlignRight);
    elecGrid->addWidget(mkLabel(T("电流"), "dim"), 0, 2, Qt::AlignRight);
    elecGrid->setColumnStretch(0, 1);
    homeElec->setVisible(false);
    hCardL->addWidget(homeElec);
    QObject::connect(homeElecBtn, &QToolButton::toggled, [&](bool on) {
        homeElec->setVisible(on);
        homeElecBtn->setText(T("电气详情") + (on ? QStringLiteral(" ▴") : QStringLiteral(" ▾")));
    });
    UmaMemoryBar *homeMemBar = nullptr;
    QLabel *homeMemText = nullptr;
    {
        auto *w = new QWidget;
        auto *bl = new QHBoxLayout(w);
        bl->setContentsMargins(0, 0, 0, 0);
        bl->setSpacing(8);
        auto *nl = new QLabel(T("内存"));
        nl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::TextSecondary)));
        nl->setMinimumWidth(96);
        bl->addWidget(nl);
        homeMemBar = new UmaMemoryBar;
        bl->addWidget(homeMemBar, 1);
        auto *tl = new QLabel(T("暂无读数"));
        tl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::TextSecondary)));
        bl->addWidget(tl);
        homeMemText = tl;
        hCardL->addWidget(w);
    }
    // zram：独立槽（总长 = disksize 逻辑容量，填充 = 压缩前原始数据量）；未启用时只留一行文字
    QWidget *homeZramRow = nullptr;
    QProgressBar *homeZramBar = nullptr;
    QLabel *homeZramText = nullptr, *homeZramDetail = nullptr, *homeZramOff = nullptr;
    {
        auto *w = new QWidget;
        auto *bl = new QHBoxLayout(w);
        bl->setContentsMargins(0, 0, 0, 0);
        bl->setSpacing(8);
        auto *nl = new QLabel(T("zram · 原始数据"));
        nl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::TextSecondary)));
        nl->setMinimumWidth(120);
        bl->addWidget(nl);
        auto *bar = new QProgressBar;
        bar->setTextVisible(false);
        bar->setFixedHeight(10);
        bar->setRange(0, 1000);
        bar->setValue(0);
        bar->setStyleSheet(QStringLiteral("QProgressBar { background: %1; border: none; border-radius: 5px; } QProgressBar::chunk { background: %2; border-radius: 5px; }").arg(Tok::qs(Tok::Bg2), QStringLiteral("#65E2AD")));
        bl->addWidget(bar, 1);
        auto *tl = new QLabel(T("暂无读数"));
        tl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::TextSecondary)));
        bl->addWidget(tl);
        homeZramRow = w;
        homeZramBar = bar;
        homeZramText = tl;
        homeZramDetail = mkLabel("", "dim");
        homeZramOff = mkLabel(T("未启用 zram"), "dim");
        hCardL->addWidget(w);
        hCardL->addWidget(homeZramDetail);
        hCardL->addWidget(homeZramOff);
        w->setVisible(false);
        homeZramDetail->setVisible(false);
        homeZramOff->setVisible(false);
    }
    auto *hSep = new QFrame;
    hSep->setFrameShape(QFrame::HLine);
    hSep->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::BorderSubtle)));
    hCardL->addWidget(hSep);
    auto *hModeRow = new QHBoxLayout;
    hModeRow->addWidget(mkLabel(T("性能模式"), "dim"));
    hModeRow->addStretch(1);
    auto *homeMode = mkLabel("—");
    hModeRow->addWidget(homeMode);
    hCardL->addLayout(hModeRow);
    auto *hSupRow = new QHBoxLayout;
    hSupRow->addWidget(mkLabel(T("电源状态"), "dim"));
    hSupRow->addStretch(1);
    auto *homeSupply = mkLabel("—");
    hSupRow->addWidget(homeSupply);
    hCardL->addLayout(hSupRow);
    hTop->addWidget(hCard, 0, 0);
    auto *deviceArt = new DeviceArt;
    {
        QFile f(QStringLiteral("/run/current-system/sw/share/linghu/linglong-outline.svg"));
        if (f.open(QIODevice::ReadOnly)) deviceArt->svg = f.readAll();
    }
    hTop->addWidget(deviceArt, 0, 1);
    hTop->setColumnStretch(0, 64);
    hTop->setColumnStretch(1, 36);
    homeLay->addLayout(hTop);

    homeLay->addWidget(mkLabel(T("功能入口"), "sub"));
    auto *hGrid = new QGridLayout;
    hGrid->setSpacing(12);
    const QStringList hTitles{T("性能管理"), T("核显调校"), T("无线热点"), T("键盘模式"), T("虚拟屏幕"), T("玲狐小姐"), T("实验特性"), T("关于设备")};
    const QStringList hDescs{T("模式与功耗"), T("性能与显存"), T("网络共享"), T("工作模式"), T("虚拟显示"), T("本地对话与工具"), T("主机互联 · 开发中"), T("设备信息与玲狐版本")};
    const QStringList hIcons{"perf", "gpu", "wifi", "keyboard", "vdisplay", "assist", "lab", "about"};
    std::function<void(int)> navigateToRow;
    QVector<HomeEntryButton *> homeBtns;
    for (int i = 0; i < 8; i++) {
        auto *b = new HomeEntryButton(appIcon(hIcons[i]), hTitles[i], hDescs[i], homePage);
        QObject::connect(b, &QAbstractButton::clicked, [&, i]() { if (navigateToRow) navigateToRow(i + 1); });
        homeBtns.append(b);
        hGrid->addWidget(b, i / 4, i % 4);
    }
    for (int i = 0; i < 4; i++) hGrid->setColumnStretch(i, 1);
    auto applyHomeLayout = [&](bool narrow) {
        for (auto *b : homeBtns) hGrid->removeWidget(b);
        hTop->removeWidget(hCard);
        hTop->removeWidget(deviceArt);
        if (narrow) {
            hTop->addWidget(hCard, 0, 0);
            hTop->addWidget(deviceArt, 1, 0);
            hTop->setColumnStretch(0, 1);
            hTop->setColumnStretch(1, 0);
            for (int i = 0; i < homeBtns.size(); i++) hGrid->addWidget(homeBtns[i], i / 2, i % 2);
            hGrid->setColumnStretch(0, 1);
            hGrid->setColumnStretch(1, 1);
            hGrid->setColumnStretch(2, 0);
            hGrid->setColumnStretch(3, 0);
        } else {
            hTop->addWidget(hCard, 0, 0);
            hTop->addWidget(deviceArt, 0, 1);
            hTop->setColumnStretch(0, 64);
            hTop->setColumnStretch(1, 36);
            for (int i = 0; i < homeBtns.size(); i++) hGrid->addWidget(homeBtns[i], i / 4, i % 4);
            for (int i = 0; i < 4; i++) hGrid->setColumnStretch(i, 1);
        }
    };
    homeLay->addLayout(hGrid);
    homeLay->addStretch(1);

    auto showHostlinkDialog = [&]() {
        int port = 8787;
        {
            QFile pf(QStringLiteral("/etc/linghu/hostlink.json"));
            if (pf.open(QIODevice::ReadOnly)) {
                const QJsonObject pj = QJsonDocument::fromJson(pf.readAll()).object();
                if (pj.value(QStringLiteral("port")).toInt() > 0) port = pj.value(QStringLiteral("port")).toInt();
            }
        }
        QString tok;
        {
            QFile f(QStringLiteral("/var/lib/linghu/hostlink/token"));
            if (f.open(QIODevice::ReadOnly)) tok = QString::fromUtf8(f.readAll()).trimmed();
        }
        bool running = false;
        {
            QProcess p;
            p.start(QStringLiteral("curl"), {QStringLiteral("-sS"), QStringLiteral("-m"), QStringLiteral("2"),
                                            QStringLiteral("http://127.0.0.1:%1/healthz").arg(port)});
            if (p.waitForFinished(2500)) {
                const QJsonObject j = QJsonDocument::fromJson(p.readAllStandardOutput()).object();
                running = j.value(QStringLiteral("ok")).toBool();
            }
            if (p.state() != QProcess::NotRunning) { p.kill(); p.waitForFinished(500); }
        }
        QString usb4v4, usb4v6;
        for (const QNetworkInterface &ni : QNetworkInterface::allInterfaces()) {
            if (ni.name() != QStringLiteral("thunderbolt0")) continue;
            for (const QNetworkAddressEntry &ae : ni.addressEntries()) {
                if (ae.ip().protocol() == QAbstractSocket::IPv4Protocol && usb4v4.isEmpty())
                    usb4v4 = ae.ip().toString();
                else if (ae.ip().protocol() == QAbstractSocket::IPv6Protocol && ae.ip().isLinkLocal() && usb4v6.isEmpty())
                    usb4v6 = ae.ip().toString();
            }
        }
        QDialog dlg(&win);
        dlg.setWindowTitle(T("主机互联 · 文件传输"));
        dlg.setModal(true);
        auto *v = new QVBoxLayout(&dlg);
        v->setContentsMargins(24, 20, 24, 20);
        v->setSpacing(10);
        v->addWidget(mkLabel(T("主机互联 · 文件传输"), "title"));
        v->addWidget(mkLabel(T("服务状态：%1").arg(running ? T("运行中") : T("未运行")), "dim"));
        const QString localUrl = tok.isEmpty() ? QString() : QStringLiteral("http://127.0.0.1:%1/?token=%2").arg(port).arg(tok);
        const QString usb4Url4 = (tok.isEmpty() || usb4v4.isEmpty()) ? QString()
            : QStringLiteral("http://%1:%2/?token=%3").arg(usb4v4).arg(port).arg(tok);
        const QString usb4Url6 = (tok.isEmpty() || usb4v6.isEmpty()) ? QString()
            : QStringLiteral("http://[%1%25thunderbolt0]:%2/?token=%3").arg(usb4v6).arg(port).arg(tok);
        // 只展示「对面设备」能访问的地址（USB4）：IPv4 与 IPv6 link-local 都列，有哪条显示哪条
        if (!usb4Url4.isEmpty() || !usb4Url6.isEmpty()) {
            v->addWidget(mkLabel(T("另一台设备访问玲珑的地址（USB4）：")));
            if (!usb4Url4.isEmpty()) {
                auto *u4 = mkLabel(QStringLiteral("IPv4：") + usb4Url4);
                u4->setTextInteractionFlags(Qt::TextSelectableByMouse);
                u4->setWordWrap(true);
                v->addWidget(u4);
            }
            if (!usb4Url6.isEmpty()) {
                auto *u6 = mkLabel(QStringLiteral("IPv6：") + usb4Url6);
                u6->setTextInteractionFlags(Qt::TextSelectableByMouse);
                u6->setWordWrap(true);
                v->addWidget(u6);
            }
        } else if (tok.isEmpty()) {
            v->addWidget(mkLabel(T("访问令牌尚未生成（服务未启动过）"), "dim"));
        } else {
            v->addWidget(mkLabel(T("USB4 未连接（thunderbolt0 不存在）——连接后这里会显示另一台设备可用的地址"), "dim"));
        }
        v->addWidget(mkLabel(T("文件保存在 %1").arg(QStringLiteral("/var/lib/linghu/hostlink/files")), "dim"));
        auto *note = mkLabel(T("在另一台主机上打开上面的地址即可上传 / 下载。"), "dim");
        note->setWordWrap(true);
        v->addWidget(note);
        auto *row = new QHBoxLayout;
        row->addStretch(1);
        if (!usb4Url4.isEmpty()) {
            auto *copy4 = new QPushButton(T("复制 IPv4 地址"));
            copy4->setAutoDefault(false);
            QObject::connect(copy4, &QPushButton::clicked, &dlg, [usb4Url4]() { QGuiApplication::clipboard()->setText(usb4Url4); });
            row->addWidget(copy4);
        }
        if (!usb4Url6.isEmpty()) {
            auto *copy6 = new QPushButton(T("复制 IPv6 地址"));
            copy6->setAutoDefault(false);
            QObject::connect(copy6, &QPushButton::clicked, &dlg, [usb4Url6]() { QGuiApplication::clipboard()->setText(usb4Url6); });
            row->addWidget(copy6);
        }
        if (!localUrl.isEmpty()) {
            auto *openBtn = new QPushButton(T("打开本机页面"));
            openBtn->setAutoDefault(false);
            QObject::connect(openBtn, &QPushButton::clicked, &dlg, [localUrl]() { QDesktopServices::openUrl(QUrl(localUrl)); });
            row->addWidget(openBtn);
        }
        auto *closeBtn = new QPushButton(T("关闭"));
        closeBtn->setAutoDefault(false);
        QObject::connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
        row->addWidget(closeBtn);
        v->addLayout(row);
        dlg.exec();
    };
    auto *labPage = new ExperimentalPage;
    labPage->onItem = [&](const QString &name) {
        if (name == T("MTP 服务")) showHostlinkDialog();
    };
    stack->addWidget(labPage);
    // 导航：0=回到首页，1..8=功能页（性能管理/核显调校/无线热点/键盘模式/虚拟屏幕/玲狐小姐/实验特性/关于设备）
    std::function<void()> onAssistShow;
    std::function<void()> openLocalModels;
    LocalModelsPage *localModelsPage = nullptr;
    QVector<QWidget *> pageByRow{nullptr, perf, gpuPage, wifi, kbd, vdisp, assistPage, labPage, settings};
    bool navCollapsed = false;
    // 声明式禁用通用页（2026-12-29）：contentStack 的第三个同级分支（可纵向滚动）。
    auto *disabledPage = new DeclarativelyDisabledPage;
    auto *disabledScroll = new QScrollArea;
    disabledScroll->setAccessibleName(QStringLiteral("声明式禁用说明"));
    disabledScroll->setFrameShape(QFrame::NoFrame);
    disabledScroll->setWidgetResizable(true);
    disabledScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    disabledScroll->setWidget(disabledPage);
    contentStack->addWidget(disabledScroll);

    // row → 组件 id：4 键盘模式 = btKeyboard，5 虚拟屏幕 = sunshine，6 玲狐小姐 = assistant
    auto componentForRow = [](int row) -> QString {
        if (row == 4) return QStringLiteral("btKeyboard");
        if (row == 5) return QStringLiteral("sunshine");
        if (row == 6) return QStringLiteral("assistant");
        return QString();
    };
    std::function<void(int)> showFeatureRow;

    auto showDeclarativelyDisabled = [&](int row, const QString &comp) {
        DeclaredDisabledSpec spec;
        spec.componentId = comp;
        if (comp == QStringLiteral("btKeyboard")) {
            spec.pageTitle = QStringLiteral("键盘模式");
            spec.iconKey = QStringLiteral("keyboard");
            spec.statusText = QStringLiteral("NixOS 配置已禁用蓝牙键盘服务");
            spec.summary = QStringLiteral("本机未检测到可用的替代实例，因此暂不显示此页的控制项。");
            spec.optionPath = QStringLiteral("services.linghu.btKeyboard");
            spec.note = QStringLiteral("此选项控制蓝牙键盘服务，不代表触摸板或其他功能键已被禁用。");
        } else if (comp == QStringLiteral("sunshine")) {
            spec.pageTitle = QStringLiteral("虚拟屏幕");
            spec.iconKey = QStringLiteral("vdisplay");
            spec.statusText = QStringLiteral("NixOS 配置已禁用 Sunshine 串流组件");
            spec.summary = QStringLiteral("本机未检测到可用的 Sunshine 实例，因此暂不显示此页的控制项。");
            spec.optionPath = QStringLiteral("services.linghu.sunshine");
            spec.note = QStringLiteral("此选项将 Sunshine 加入系统环境，不会自动启动串流，也不改变虚拟输出的状态。");
        } else if (comp == QStringLiteral("assistant")) {
            spec.pageTitle = QStringLiteral("玲狐小姐");
            spec.iconKey = QStringLiteral("assist");
            spec.statusText = QStringLiteral("NixOS 配置已禁用本地助手");
            spec.summary = QStringLiteral("本机未检测到可用的替代实例，因此暂不显示对话界面。");
            spec.optionPath = QStringLiteral("services.linghu.assistant");
        }
        spec.recheck = [&, row, comp]() -> int {
            const QJsonObject comps = readDeclaredComponents();
            if (!comps.contains(comp)) return -1;
            if (comps.value(comp).toBool()) { showFeatureRow(row); return 1; }
            const int alt = localAlternativeState(comp);
            if (alt == 1) { showFeatureRow(row); return 1; }
            return alt == -1 ? -1 : 0;
        };
        disabledPage->setSpec(spec);
        contentStack->setCurrentWidget(disabledScroll);
        disabledScroll->verticalScrollBar()->setValue(0);
    };

    showFeatureRow = [&](int row) {
        if (row <= 0 || row >= pageByRow.size()) return;
        shellStack->setCurrentWidget(pageShell);
        const QString comp = componentForRow(row);
        if (!comp.isEmpty() && componentDeclarativelyDisabled(comp)) {
            showDeclarativelyDisabled(row, comp);
            return;
        }
        if (row == 6) {
            contentStack->setCurrentWidget(assistScroll);
            if (onAssistShow) onAssistShow();
        } else {
            contentStack->setCurrentWidget(scroll);
            stack->setCurrentWidget(pageByRow[row]);
            syncStackSize();
        }
    };
    navigateToRow = [&](int row) {
        if (row <= 0) {
            shellStack->setCurrentWidget(homeScroll);
            QSignalBlocker b(nav);
            nav->setCurrentRow(-1);
            return;
        }
        if (row >= pageByRow.size()) return;
        QSignalBlocker b(nav);
        nav->setCurrentRow(row);
        showFeatureRow(row);
    };
    QObject::connect(nav, &QListWidget::currentRowChanged, [&](int row) {
        if (row == 0) { navigateToRow(0); return; }
        if (row > 0 && row < pageByRow.size()) showFeatureRow(row);
    });
    std::function<void(bool)> setNavCollapsed = [&](bool collapsed) {
        navCollapsed = collapsed;
        const int w = navCollapsed ? 56 : 176;
        navPane->setFixedWidth(w);
        nav->setFixedWidth(w);
        for (int i = 0; i < nav->count(); i++) {
            QListWidgetItem *it = nav->item(i);
            it->setText(navCollapsed ? QString() : it->data(Qt::UserRole + 1).toString());
            it->setTextAlignment(navCollapsed ? Qt::AlignCenter : (Qt::AlignLeft | Qt::AlignVCenter));
        }
        hamburger->setAccessibleName(navCollapsed ? T("展开导航栏") : T("折叠导航栏"));
    };
    QObject::connect(hamburger, &QToolButton::clicked, [&] { setNavCollapsed(!navCollapsed); });
    {
        auto navLastNarrow = std::make_shared<bool>(win.width() < 900);
        if (*navLastNarrow) setNavCollapsed(true);
        auto perfNarrow = std::make_shared<bool>((win.width() - (navCollapsed ? 56 : 200)) < 680);
        applyPerfLayout(*perfNarrow);
        auto homeNarrow = std::make_shared<bool>((win.width() - (navCollapsed ? 56 : 200)) < 680);
        applyHomeLayout(*homeNarrow);
        auto kbdNarrow = std::make_shared<bool>((win.width() - (navCollapsed ? 56 : 200)) < 680);
        applyKbdLayout(*kbdNarrow);
        QTimer *autoNav = new QTimer(&win);
        QObject::connect(autoNav, &QTimer::timeout, &win, [&, navLastNarrow, perfNarrow, homeNarrow, kbdNarrow, statsNarrow] {
            syncStackSize();
            const bool narrow = win.width() < 900;
            if (narrow != *navLastNarrow) {
                *navLastNarrow = narrow;
                setNavCollapsed(narrow);
            }
            const bool pn = (win.width() - (navCollapsed ? 56 : 200)) < 680;
            if (pn != *perfNarrow) {
                *perfNarrow = pn;
                applyPerfLayout(pn);
            }
            if (pn != *homeNarrow) {
                *homeNarrow = pn;
                applyHomeLayout(pn);
            }
            if (pn != *kbdNarrow) {
                *kbdNarrow = pn;
                applyKbdLayout(pn);
            }
            const bool sn = (win.width() - (navCollapsed ? 56 : 200)) < 560;
            if (sn != *statsNarrow) {
                *statsNarrow = sn;
                if (refreshSessionStatsLater) refreshSessionStatsLater();
                if (assistApplyNarrow) assistApplyNarrow();
            }
        });
        autoNav->start(400);
    }

    auto assistantBase = [] { return curlBin(); };
    auto assistantSystemPrompt = [&](const QString &mode) {
        QString persona;
        for (const QString &fn : {QStringLiteral("AGENTS.md"), QStringLiteral("SOUL.md"), QStringLiteral("PROFILE.md"), QStringLiteral("MEMORY.md"), QStringLiteral("ENVIRONMENT.md")}) {
            QFile f(QStringLiteral("/etc/linghu/assistant/") + fn);
            if (f.open(QIODevice::ReadOnly)) {
                const QString t = QString::fromUtf8(f.readAll()).trimmed();
                if (!t.isEmpty()) persona += QStringLiteral("\n\n---\n") + t;
            }
        }
        {
            QFile uf(QDir::homePath() + QStringLiteral("/.local/share/linghu/assistant/MEMORY.md"));
            if (uf.open(QIODevice::ReadOnly)) {
                const QString t = QString::fromUtf8(uf.readAll()).trimmed();
                if (!t.isEmpty()) persona += T("\n\n---\n用户记忆（~/.local/share/linghu/assistant/MEMORY.md）：\n") + t;
            }
        }
        QDir sd(QStringLiteral("/etc/linghu/skills"));
        if (sd.exists()) {
            const QStringList names = sd.entryList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
            if (!names.isEmpty())
                persona += T("\n\n通用 Linux 技能（/etc/linghu/skills/）：") + names.join(QStringLiteral(", ")) +
                           QStringLiteral("。");
        }
        QDir nsd(QStringLiteral("/etc/linghu/nixos-skills"));
        if (nsd.exists() && QFile::exists(QStringLiteral("/etc/NIXOS"))) {
            const QStringList names = nsd.entryList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
            if (!names.isEmpty())
                persona += T("\n\nNixOS 技能（/etc/linghu/nixos-skills/，本机是 NixOS）：") + names.join(QStringLiteral(", ")) +
                           T("。涉及 NixOS 操作（构建/清理/恢复/系统配置）时先读对应 SKILL.md 再回答。");
        }
        QString p = T("你是「玲狐小姐」，开源项目 Linghu（玲狐）的本地 AI 助手（社区项目，非玲珑/Linglong 官方产品）。"
                                   "用简洁、可靠的中文回答；不确定就说不确定，不编造设备状态、参数或事实。你可以使用工具（get_current_time、file_read、file_list、file_write、shell_exec、load_skill、device_state）：需要实时、文件或设备信息时先调用工具并依据结果回答；file_write 与 shell_exec 会请用户审批，被拒绝时不要重试；需要技能时先 load_skill 读取正文再照做。调用工具时请直接发起工具调用（function call），不要用文字请求批准或复述参数让人批准——写文件/执行命令的批准由系统弹窗处理。也可调用 goal_set 建立目标和子任务清单、goal_update 更新完成数（多步任务时先建立目标，每完成一项就更新）。") + persona;
        p += T(" 需要向用户确认或选择时，调用 ask_user_question（问题 + 可选选项），等用户回答后再继续。");
        if (webToolsEnabled())
            p += T(" 联网工具已启用：可用 web_search 搜索互联网、web_fetch 抓取网页正文；引用搜索结果时注明来源 URL，不确定就说不确定。");
        if (mode == T("翻译助手"))
            return p + T(" 任务：翻译用户给出的文本（默认中译英或英译中，保留专有名词与格式）。");
        if (mode == T("文本续写"))
            return p + T(" 任务：按用户给的片段与原意续写，保持风格一致，不添加无关解释。");
        if (mode == T("文件解读"))
            return p + T(" 任务：解读用户粘贴的文档或代码，给出要点、风险与行动项。");
        if (mode == T("会议纪要"))
            return p + T(" 任务：把用户给的记录整理成会议纪要（议题 / 结论 / 待办 / 负责人）。");
        if (mode == T("周报助手"))
            return p + T(" 任务：把用户给的流水整理成周报（本周完成 / 进行中 / 风险 / 下周计划）。");
        if (mode == T("PC 助手")) {
            QJsonObject st = callDaemon("state.get");
            return p + T(" 任务：作为设备助手，结合下面的本机快照回答性能/模式/硬件问题，可给出 llctl 控制命令建议（不假装已执行）。"
                                      "可用 llctl 方法：state.get、sensors.get、mode.set、style.set、profiles.get、profile.set、tdp.get/set、fan.set、led.set、touchpad.get/set、vdisplay.get/set、hotspot.start/stop、btkeyboard.get/set、sunshine.get、sysinfo.get、deps.get、calibrate.start/status/cancel。本机快照：")
                      + QString::fromUtf8(QJsonDocument(deviceStateAllowed(st.value("result").toObject())).toJson(QJsonDocument::Compact));
        }
        return p;
    };

    QJsonArray assistHistory;
    QJsonObject assistGoal;
    auto refreshGoalCard = [&]() { assistGoalCard->setGoal(assistGoal); };
    auto fmtCtxNum = [](qint64 n) -> QString {
        if (n <= 0) return QStringLiteral("—");
        if (n % 1048576 == 0) return QStringLiteral("%1M").arg(n / 1048576);
        if (n >= 1024 && n % 1024 == 0) return QStringLiteral("%1K").arg(n / 1024);
        return QLocale().toString(n);
    };
    auto refreshSessionStats = [&]() {
        AssistStatsData d;
        for (const QJsonValue &v : assistHistory) {
            const QJsonObject mm2 = v.toObject();
            if (mm2.value(QStringLiteral("role")).toString() != QStringLiteral("assistant")) continue;
            const QJsonObject st = mm2.value(QStringLiteral("stats")).toObject();
            if (st.isEmpty()) continue;
            ++d.turns;
            d.steps += st.value(QStringLiteral("steps")).toInt();
            d.prompt += st.value(QStringLiteral("prompt")).toDouble();
            d.completion += st.value(QStringLiteral("completion")).toDouble();
            if (st.contains(QStringLiteral("cached"))) { d.cached += st.value(QStringLiteral("cached")).toDouble(); ++d.cachedTurns; }
            d.genMs += st.value(QStringLiteral("gen_ms")).toDouble();
            d.genN += st.value(QStringLiteral("gen_n")).toDouble();
            if (st.contains(QStringLiteral("window"))) d.windowUsed = st.value(QStringLiteral("window")).toInt();
        }
        *statsData = d;
        const QString dash = QStringLiteral("—");
        if (d.turns <= 0) {
            assistStatsBtn->setText(QString());
            assistStatsBtn->setEnabled(false);
            assistStatsBtn->setAccessibleName(T("会话统计"));
            return;
        }
        const bool narrow = assistPage->width() > 0 ? assistPage->width() < 560 : *statsNarrow;
        *statsNarrow = narrow;
        auto compactNum = [](double n) -> QString {
            if (n >= 1000000000.0) return QStringLiteral("%1B").arg(n / 1e9, 0, 'f', 1);
            if (n >= 1000000.0) return QStringLiteral("%1M").arg(n / 1e6, 0, 'f', 1);
            if (n >= 10000.0) return QStringLiteral("%1k").arg(n / 1e3, 0, 'f', 1);
            return QLocale().toString(qint64(llround(n)));
        };
        const QString spd = (d.genMs > 0 && d.genN > 0) ? T("%1 tok/s").arg(d.genN / (d.genMs / 1000.0), 0, 'f', 1) : dash;
        const QString hit = (d.cachedTurns > 0 && d.prompt > 0) ? T("%1%").arg(qlonglong(llround(100.0 * d.cached / d.prompt))) : dash;
        const QString sep = narrow ? QStringLiteral("  ") : QStringLiteral("  ·  ");
        auto makeGroups = [&](bool compact) -> QStringList {
            QStringList g;
            if (assistCtxLimit > 0)
                g << (d.windowUsed > 0 ? T("窗口 %1 / %2").arg(compact ? compactNum(d.windowUsed) : QLocale().toString(d.windowUsed), fmtCtxNum(assistCtxLimit))
                                       : T("窗口 — / %1").arg(fmtCtxNum(assistCtxLimit)));
            else
                g << T("窗口 %1 / %2").arg(dash, dash);
            g << T("累计 %1").arg(compact ? compactNum(d.prompt + d.completion) : QLocale().toString(qint64(d.prompt + d.completion)));
            g << T("%1 轮 · %2 步").arg(d.turns).arg(d.steps);
            g << T("生成 %1").arg(spd);
            g << T("缓存命中 %1").arg(hit);
            return g;
        };
        const QFontMetrics fm(assistStatsBtn->font());
        const int avail = qMax(100, assistPage->width() - (assistPage->width() < 440 ? 128 : 152));
        auto pack = [&](const QStringList &groups) -> QStringList {
            QStringList lines;
            QString cur;
            int curW = 0;
            for (const QString &grp : groups) {
                const int gw = fm.horizontalAdvance(cur.isEmpty() ? grp : sep + grp);
                if (!cur.isEmpty() && curW + gw > avail) {
                    lines << cur;
                    cur = grp;
                    curW = fm.horizontalAdvance(grp);
                } else {
                    cur = cur.isEmpty() ? grp : cur + sep + grp;
                    curW += gw;
                }
            }
            if (!cur.isEmpty()) lines << cur;
            return lines;
        };
        const QStringList full = makeGroups(false);
        bool tooWide = false;
        for (const QString &grp : full) if (fm.horizontalAdvance(grp) > avail) tooWide = true;
        QStringList lines = pack(tooWide ? makeGroups(true) : full);
        if (lines.size() > 2 && !tooWide) {
            const QStringList compactLines = pack(makeGroups(true));
            if (compactLines.size() < lines.size()) lines = compactLines;
        }
        assistStatsBtn->setStyleSheet(QStringLiteral("QPushButton#statsBtn { text-align: left; border: none; background: transparent; padding: 0; color: %1; %2 } QPushButton#statsBtn:focus { border: 1px solid %3; border-radius: 6px; }")
            .arg(Tok::qs(Tok::TextMuted), narrow ? QStringLiteral("font-size: 10pt;") : QString(), Tok::qs(Tok::FocusRing)));
        assistStatsBtn->setEnabled(true);
        assistStatsBtn->setText(lines.join(QStringLiteral("\n")) + QStringLiteral(" ›"));
        const QString winTxt = assistCtxLimit > 0 ? fmtCtxNum(assistCtxLimit) : dash;
        const QString usedTxt = d.windowUsed > 0 ? QLocale().toString(d.windowUsed) : dash;
        const QString hitFull = (d.cachedTurns > 0 && d.prompt > 0) ? T("%1%").arg(qlonglong(llround(100.0 * d.cached / d.prompt))) : dash;
        assistStatsBtn->setAccessibleName(T("会话统计，当前窗口 %1 / %2，累计处理 %3，%4 轮，%5 步，生成速度 %6，缓存命中率 %7，查看详情")
            .arg(usedTxt, winTxt, QLocale().toString(qint64(d.prompt + d.completion))).arg(d.turns).arg(d.steps).arg(spd, hitFull));
    };
    refreshSessionStatsLater = refreshSessionStats;
    QObject::connect(assistStatsBtn, &QPushButton::clicked, [&]() {
        const AssistStatsData d = *statsData;
        const QString dash = QStringLiteral("—");
        QDialog dlg(&win);
        dlg.setWindowTitle(T("会话统计"));
        dlg.setModal(true);
        auto *v = new QVBoxLayout(&dlg);
        v->setContentsMargins(24, 20, 24, 20);
        v->setSpacing(14);
        auto *form = new QFormLayout;
        form->setLabelAlignment(Qt::AlignLeft);
        form->setHorizontalSpacing(24);
        form->setVerticalSpacing(8);
        const QString winTxt = (assistCtxLimit > 0 && d.windowUsed > 0)
            ? T("%1 / %2").arg(QLocale().toString(d.windowUsed), QLocale().toString(assistCtxLimit)) : dash;
        form->addRow(mkLabel(T("当前窗口（词元）")), mkLabel(winTxt));
        form->addRow(mkLabel(T("累计处理（词元）")), mkLabel(d.turns > 0 ? QLocale().toString(qint64(d.prompt + d.completion)) : dash));
        form->addRow(mkLabel(T("总轮数 / 总步数")), mkLabel(QStringLiteral("%1 / %2").arg(d.turns).arg(d.steps)));
        const QString spd = (d.genMs > 0 && d.genN > 0) ? T("%1 tok/s").arg(d.genN / (d.genMs / 1000.0), 0, 'f', 1) : dash;
        form->addRow(mkLabel(T("平均生成速度")), mkLabel(spd));
        const QString hit = (d.cachedTurns > 0 && d.prompt > 0) ? T("%1%").arg(qlonglong(llround(100.0 * d.cached / d.prompt))) : dash;
        form->addRow(mkLabel(T("缓存命中")), mkLabel(hit));
        v->addLayout(form);
        auto *note1 = mkLabel(T("窗口已用取最近一次请求的 prompt_tokens + completion_tokens。"), "dim");
        note1->setWordWrap(true);
        auto *note2 = mkLabel(T("平均速度按累计输出词元数除以已统计各轮总用时计算，包含等待时间。这里展示的是会话速度，不是模型跑分。"), "dim");
        note2->setWordWrap(true);
        v->addWidget(note1);
        v->addWidget(note2);
        auto *row = new QHBoxLayout;
        row->addStretch(1);
        auto *close = new QPushButton(T("关闭"));
        close->setDefault(true);
        close->setAutoDefault(true);
        row->addWidget(close);
        v->addLayout(row);
        QObject::connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
        close->setFocus();
        dlg.exec();
    });
    auto refreshCtxLimit = [&]() {
        auto *p = new QProcess(&win);
        QStringList args{"-sS", "-m", "5", "http://127.0.0.1:8080/props"};
        QObject::connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), [&, p](int code, QProcess::ExitStatus st) {
            const QByteArray out = p->readAllStandardOutput();
            p->deleteLater();
            if (code != 0 || st != QProcess::NormalExit) return;
            const QJsonObject r = QJsonDocument::fromJson(out).object();
            const qint64 nctx = qint64(r.value(QStringLiteral("default_generation_settings")).toObject().value(QStringLiteral("n_ctx")).toDouble());
            if (nctx > 0) { assistCtxLimit = nctx; refreshSessionStats(); updateModelCard(); }
        });
        QObject::connect(p, &QProcess::errorOccurred, [&, p](QProcess::ProcessError) { p->deleteLater(); });
        p->start(curlBin(), args);
    };
    bool assistBusy = false;
    bool assistStopRequested = false;
    QString assistSessionId;
    QString assistSessionTitleText;
    bool assistTitleManual = false;
    QString assistLastTitleTurn;
    QProcess *assistActiveProc = nullptr;
    int assistState = 0;   // 0 检查中 / 1 就绪 / 2 未就绪 / 3 思考中 / 4 错误
    QString lastAssistReply;
    ChatMessageRow *pendingRow = nullptr;
    QJsonArray turnFileChanges;
    bool turnHadShell = false;
    qint64 turnStartMs = 0;
    int turnSteps = 0;
    int turnPromptTokens = 0;
    int turnCompletionTokens = 0;
    int turnCachedTokens = 0;
    double turnGenMs = 0;
    int turnGenN = 0;
    int turnWindowUsed = 0;
    QVector<ChatMessageRow *> assistRows;
    QVector<ToolCard *> assistToolCards;
    QVector<QLabel *> userAvatarSlots;

    auto stripThink = [](QString s) {
        s.remove(QRegularExpression(QStringLiteral("(?s)<think>.*?</think>\\s*")));
        return s.trimmed();
    };
    const QPixmap assistantAvatar = assistantAvatarPixmap(36, win.devicePixelRatioF());

    auto userAvatarPixmap = [&](int side) -> QPixmap {
        QString home;
        const QString login = currentLogin(&home);
        const qreal dpr = win.devicePixelRatioF();
        const AvatarResult ar = resolveAvatar(login, home, QStringLiteral("/var/lib/AccountsService"), qMax(1, int(std::ceil(side * dpr))));
        if (ar.source == AvatarSource::Mark || ar.source == AvatarSource::Missing)
            return markAvatarPixmap(side, dpr);
        return circularPhotoPixmap(ar.image, side, dpr);
    };
    auto refreshUserAvatar = [&] {
        const QPixmap pm = userAvatarPixmap(36);
        for (QLabel *slot : userAvatarSlots) {
            if (!slot) continue;
            if (!pm.isNull()) { slot->setPixmap(pm); slot->setText(QString()); }
            else slot->setText(T("我"));
        }
    };

    auto adjustInputHeight = [&] {
        QTextDocument *doc = assistInputEdit->document();
        doc->setTextWidth(qMax(120, assistInputEdit->viewport()->width()));
        const qreal lineH = qMax<qreal>(1.0, assistInputEdit->fontMetrics().lineSpacing());
        const qreal docH = doc->size().height();
        const int lines = qBound(2, int(std::ceil(docH / lineH - 0.01)), 6);
        const int h = int(std::ceil(lines * lineH)) + 2 * int(std::ceil(doc->documentMargin())) + 6;
        if (assistInputEdit->height() != h) assistInputEdit->setFixedHeight(h);
    };
    auto chatMaxTextWidth = [&] {
        const int vw = qMin(assistChatScroll->viewport()->width(), 760);
        const int fontH = qMax(1, assistInputEdit->fontMetrics().height());
        int w = int(vw * 0.76) - 36 - 10 - 28;
        w = qMin(w, 42 * fontH);
        return qMax(140, w);
    };
    auto updateSendEnabled = [&] {
        assistSend->setEnabled(assistState == 1 && !assistBusy && !assistInputEdit->toPlainText().trimmed().isEmpty());
    };
    auto setAssistState = [&](int st, const QString &detail) {
        assistState = st;
        QString glyph;
        QString text;
        QString iconStyle;
        bool recheck = false;
        bool bold = false;
        switch (st) {
        case 0: glyph = QStringLiteral("status-checking"); text = T("正在检查本地助手…"); iconStyle = QStringLiteral("color: %1;").arg(Tok::qs(Tok::TextMuted)); break;
        case 1: glyph = QStringLiteral("status-ok"); text = T("本地助手就绪"); iconStyle = QStringLiteral("color: %1;").arg(Tok::qs(Tok::Success)); break;
        case 2: glyph = QStringLiteral("status-unready"); text = T("本地助手未就绪") + (detail.isEmpty() ? QString() : QStringLiteral("：") + detail); iconStyle = QStringLiteral("color: %1;").arg(Tok::qs(Tok::Warning)); recheck = true; break;
        case 3: glyph = QStringLiteral("status-busy"); text = detail.isEmpty() ? T("思考中，可先写下一条") : detail; iconStyle = QStringLiteral("color: %1;").arg(Tok::qs(Tok::Cyan)); break;
        case 4: glyph = QStringLiteral("status-error"); text = T("回复失败：") + (detail.isEmpty() ? T("未收到有效回复") : detail); iconStyle = QStringLiteral("color: %1;").arg(Tok::qs(Tok::Error)); recheck = true; bold = true; break;
        default: break;
        }
        const QString statusIconPath = glyph.isEmpty() ? QString() : shareFile(QStringLiteral("icons/") + glyph + QStringLiteral(".svg"));
        if (!statusIconPath.isEmpty()) {
            assistStatusIcon->setText(QString());
            assistStatusIcon->setPixmap(svgResourcePixmap(statusIconPath, 16, assistStatusIcon->devicePixelRatioF()));
            assistStatusIcon->setStyleSheet(QString());
        } else {
            assistStatusIcon->setText(glyph);
            assistStatusIcon->setStyleSheet(iconStyle);
        }
        assistStatusLabel->setText(text);
        assistStatusLabel->setStyleSheet(bold ? QStringLiteral("font-weight: 700;") : QString());
        assistRecheck->setVisible(recheck);
        assistMode->setEnabled(st != 3);
        assistClear->setEnabled(st != 3);
        assistModelCombo->setEnabled(st != 3);
        assistStopBtn->setVisible(st == 3);
        updateSendEnabled();
    };
    auto addChatRow = [&](bool mine, const QString &text) -> ChatMessageRow * {
        const QPixmap av = mine ? userAvatarPixmap(36) : assistantAvatar;
        auto *row = new ChatMessageRow(mine, mine ? T("我") : T("玲狐小姐"), text, av, assistChatInner);
        if (mine) userAvatarSlots.append(row->avatarLabel);
        row->setMaxTextWidth(chatMaxTextWidth());
        assistChatLay->insertWidget(qMax(0, assistChatLay->count() - 1), row);
        assistRows.append(row);
        return row;
    };
    auto addToolCard = [&](const QString &name, const QString &args) -> ToolCard * {
        auto *card = new ToolCard(name, args, assistChatInner);
        assistChatLay->insertWidget(qMax(0, assistChatLay->count() - 1), card);
        assistToolCards.append(card);
        return card;
    };
    QVector<QWidget *> assistFileCards;
    QVector<ToolCard *> turnToolCards;
    QVector<QWidget *> assistProcessCards;
    auto addFileChangeCard = [&](const QJsonArray &files, bool shellUnknown) -> QWidget * {
        auto *card = new FileChangeCard(files, shellUnknown, assistChatInner);
        assistChatLay->insertWidget(qMax(0, assistChatLay->count() - 1), card);
        assistFileCards.append(card);
        return card;
    };
    auto removeRow = [&](ChatMessageRow *row) {
        if (!row) return;
        assistChatLay->removeWidget(row);
        const int i = userAvatarSlots.indexOf(row->avatarLabel);
        if (i >= 0) userAvatarSlots.removeAt(i);
        assistRows.removeAll(row);
        row->deleteLater();
    };
    auto scrollToLatest = [&] {
        QScrollBar *sb = assistChatScroll->verticalScrollBar();
        QTimer::singleShot(0, assistChatScroll, [sb] { sb->setValue(sb->maximum()); });
    };
    auto summarizeForContext = [&](const QJsonArray &dropped) -> QString {
        QStringList lines;
        for (const QJsonValue &v : dropped) {
            const QJsonObject m = v.toObject();
            const QString r = m.value(QStringLiteral("role")).toString();
            const QString c = m.value(QStringLiteral("content")).toString().left(16000);
            if (!c.isEmpty()) lines << QStringLiteral("[%1] %2").arg(r, c);
        }
        const QString joined = lines.join(QLatin1Char('\n')).left(96000);
        const QString mid = assistModelCombo->currentData().toString();
        QJsonObject body{{QStringLiteral("model"), mid.isEmpty() ? QStringLiteral("linghu-assistant") : mid},
                         {QStringLiteral("messages"), QJsonArray{
                             QJsonObject{{QStringLiteral("role"), QStringLiteral("system")}, {QStringLiteral("content"), T("你是一个对话摘要器。把以下对话历史压缩成简洁要点，保留关键事实、决定、待办、用户偏好与设备状态。只输出摘要（不超过 400 字）。")}},
                             QJsonObject{{QStringLiteral("role"), QStringLiteral("user")}, {QStringLiteral("content"), joined}}}},
                         {QStringLiteral("temperature"), 0.8},
                         {QStringLiteral("stream"), false}};
        QProcess sp;
        sp.start(assistantBase(), QStringList{"-sS", "-m", "120", "-H", "Content-Type: application/json", "--data-binary", "@-", "http://127.0.0.1:8080/v1/chat/completions"});
        if (!sp.waitForStarted(2000)) return QString();
        sp.write(QJsonDocument(body).toJson(QJsonDocument::Compact));
        sp.closeWriteChannel();
        if (!sp.waitForFinished(120000)) { sp.kill(); return QString(); }
        const QJsonObject r = QJsonDocument::fromJson(sp.readAllStandardOutput()).object();
        const QJsonObject msg = r.value(QStringLiteral("choices")).toArray().at(0).toObject().value(QStringLiteral("message")).toObject();
        QString c = msg.value(QStringLiteral("content")).toString();
        if (c.trimmed().isEmpty()) c = msg.value(QStringLiteral("reasoning_content")).toString();
        return stripThink(c).trimmed().left(16000);
    };

    auto clearAssistRows = [&] {
        for (ChatMessageRow *r : assistRows) {
            assistChatLay->removeWidget(r);
            r->deleteLater();
        }
        assistRows.clear();
        for (ToolCard *t : assistToolCards) {
            assistChatLay->removeWidget(t);
            t->deleteLater();
        }
        assistToolCards.clear();
        for (QWidget *c : assistFileCards) {
            assistChatLay->removeWidget(c);
            c->deleteLater();
        }
        assistFileCards.clear();
        for (QWidget *c : assistProcessCards) {
            assistChatLay->removeWidget(c);
            c->deleteLater();
        }
        assistProcessCards.clear();
        userAvatarSlots.clear();
        pendingRow = nullptr;
    };

    auto refreshSessionCombo = [&] {
        const QString t = assistSessionTitleText.isEmpty() ? T("新对话") : assistSessionTitleText;
        const QString prefix = T("会话") + QStringLiteral("｜");
        const QString suffix = QStringLiteral(" ›");
        QString label = prefix + t + suffix;
        const int w = assistSessionBtn->width();
        if (w > 60) {
            const QFontMetrics fmBtn(assistSessionBtn->font());
            const int avail = w - 24;
            const int fixed = fmBtn.horizontalAdvance(prefix) + fmBtn.horizontalAdvance(suffix);
            if (fmBtn.horizontalAdvance(t) > avail - fixed)
                label = prefix + fmBtn.elidedText(t, Qt::ElideMiddle, qMax(24, avail - fixed)) + suffix;
        }
        assistSessionBtn->setText(label);
        assistSessionBtn->setToolTip(t);
        assistSessionBtn->setAccessibleName(T("会话管理") + QStringLiteral("：") + t);
    };
    auto applyAssistNarrow = [&]() {
        const bool narrow = assistPage->width() > 0 && assistPage->width() < 440;
        assistTitleLabel->setVisible(!narrow);
        assistDesc->setVisible(!narrow);
        assistModeLabel->setVisible(!narrow);
        assistMode->setMinimumContentsLength(narrow ? 2 : 6);
        assistMode->setMinimumWidth(narrow ? 76 : 0);
        assistModelManage->setVisible(!narrow);
        assistSend->setMinimumWidth(narrow ? 64 : 88);
        refreshSessionCombo();
        updateModelCard();
        QTimer::singleShot(0, &win, [&]() { refreshSessionCombo(); updateModelCard(); });
    };
    assistApplyNarrow = applyAssistNarrow;

    auto saveSession = [&] {
        if (assistSessionId.isEmpty())
            assistSessionId = QString::number(QDateTime::currentMSecsSinceEpoch());
        QJsonObject o{{QStringLiteral("version"), 1},
                      {QStringLiteral("history"), assistHistory},
                      {QStringLiteral("model"), assistModelCombo->currentData().toString()},
                      {QStringLiteral("role"), assistMode->currentText()},
                      {QStringLiteral("title"), assistSessionTitleText.isEmpty() ? T("新对话") : assistSessionTitleText},
                      {QStringLiteral("titleMode"), assistTitleManual ? QStringLiteral("manual") : QStringLiteral("auto")}};
        if (!assistLastTitleTurn.isEmpty()) o.insert(QStringLiteral("lastTitleTurn"), assistLastTitleTurn);
        if (!assistGoal.isEmpty()) o.insert(QStringLiteral("goal"), assistGoal);
        QFile f(assistantSessionsDir() + QLatin1Char('/') + assistSessionId + QStringLiteral(".json"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
            f.close();
        }
        QFile cf(QDir::homePath() + QStringLiteral("/.local/share/linghu/assistant/current-session"));
        if (cf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            cf.write(assistSessionId.toUtf8());
            cf.close();
        }
        refreshSessionCombo();
        refreshSessionStats();
    };

    auto applySessionObject = [&](const QJsonObject &o) {
        const QJsonArray h = o.value(QStringLiteral("history")).toArray();
        const QString role = o.value(QStringLiteral("role")).toString();
        const QString model = o.value(QStringLiteral("model")).toString();
        assistSessionTitleText = o.value(QStringLiteral("title")).toString();
        assistTitleManual = o.value(QStringLiteral("titleMode")).toString() != QStringLiteral("auto");
        assistLastTitleTurn = o.value(QStringLiteral("lastTitleTurn")).toString();
        if (!role.isEmpty()) {
            const QSignalBlocker b(assistMode);
            const int ri = assistMode->findText(role);
            if (ri >= 0) assistMode->setCurrentIndex(ri);
        }
        if (!model.isEmpty()) {
            const int mi = assistModelCombo->findData(model);
            if (mi >= 0) assistModelCombo->setCurrentIndex(mi);
            assistModelArg = model;
        }
        assistHistory = h;
        assistGoal = o.value(QStringLiteral("goal")).toObject();
        refreshGoalCard();
        lastAssistReply.clear();
        QHash<QString, ToolCard *> toolCardsById;
        QVector<ToolCard *> roundCards;
        QVector<QWidget *> roundFiles;
        auto arrangeRound = [&](ChatMessageRow *anchor) {
            if (!anchor) return;
            for (ToolCard *c : roundCards) assistChatLay->removeWidget(c);
            for (QWidget *f : roundFiles) assistChatLay->removeWidget(f);
            const int idx = assistChatLay->indexOf(anchor);
            if (idx >= 0) {
                int ins = idx + 1;
                QVector<ToolCard *> failedCards, okCards;
                for (ToolCard *c : roundCards) (c->failed() ? failedCards : okCards).append(c);
                for (ToolCard *c : failedCards) assistChatLay->insertWidget(ins++, c);
                for (QWidget *f : roundFiles) assistChatLay->insertWidget(ins++, f);
                const bool withThink = !anchor->thinkLabel->text().trimmed().isEmpty();
                if (okCards.size() >= 2) {
                    auto *g = new ProcessGroupCard(okCards.size(), withThink);
                    assistProcessCards.append(g);
                    assistChatLay->insertWidget(ins++, g);
                    for (ToolCard *c : okCards) g->addChild(c);
                } else {
                    for (ToolCard *c : okCards) assistChatLay->insertWidget(ins++, c);
                }
            }
            roundCards.clear();
            roundFiles.clear();
        };
        for (const QJsonValue &v : h) {
            const QJsonObject m = v.toObject();
            const QString r = m.value(QStringLiteral("role")).toString();
            const QString c = m.value(QStringLiteral("content")).toString();
            if (r == QStringLiteral("user") && !c.isEmpty()) {
                roundCards.clear();
                roundFiles.clear();
                addChatRow(true, c);
            } else if (r == QStringLiteral("assistant")) {
                if (m.contains(QStringLiteral("tool_calls"))) {
                    for (const QJsonValue &cv : m.value(QStringLiteral("tool_calls")).toArray()) {
                        const QJsonObject tc = cv.toObject();
                        const QString fnName = tc.value(QStringLiteral("function")).toObject().value(QStringLiteral("name")).toString();
                        const QString argStr = tc.value(QStringLiteral("function")).toObject().value(QStringLiteral("arguments")).toString();
                        QJsonObject targs = QJsonDocument::fromJson(argStr.toUtf8()).object();
                        const QString compactArgs = QString::fromUtf8(QJsonDocument(targs).toJson(QJsonDocument::Compact)).left(2000);
                        ToolCard *tcard = addToolCard(fnName, compactArgs);
                        roundCards.append(tcard);
                        toolCardsById.insert(tc.value(QStringLiteral("id")).toString(), tcard);
                    }
                } else if (!c.isEmpty()) {
                    ChatMessageRow *row = addChatRow(false, c);
                    const QJsonObject st = m.value(QStringLiteral("stats")).toObject();
                    if (!st.isEmpty()) {
                        const int stSteps = st.value(QStringLiteral("steps")).toInt();
                        const double sec = st.value(QStringLiteral("ms")).toDouble() / 1000.0;
                        const int stPrompt = st.value(QStringLiteral("prompt")).toInt();
                        const int stCompletion = st.value(QStringLiteral("completion")).toInt();
                        const double tps = sec > 0 ? stCompletion / sec : 0;
                        row->setMeta(T("%1 步 · %2s · tokens %3 → %4 · %5 tok/s")
                                         .arg(stSteps).arg(sec, 0, 'f', 1).arg(stPrompt).arg(stCompletion).arg(tps, 0, 'f', 1));
                    }
                    const QString th = m.value(QStringLiteral("reasoning")).toString().trimmed();
                    if (!th.isEmpty()) { row->setThink(th); row->finishThink(); }
                    const QJsonArray fs = m.value(QStringLiteral("files")).toArray();
                    const bool su = m.value(QStringLiteral("shellUnknown")).toBool();
                    if (!fs.isEmpty() || su) roundFiles.append(addFileChangeCard(fs, su));
                    arrangeRound(row);
                }
            } else if (r == QStringLiteral("tool")) {
                if (ToolCard *tcard = toolCardsById.value(m.value(QStringLiteral("tool_call_id")).toString(), nullptr)) {
                    const QJsonObject rj = QJsonDocument::fromJson(c.toUtf8()).object();
                    const QString errtxt = rj.value(QStringLiteral("error")).toString();
                    if (rj.value(QStringLiteral("ok")).toBool())
                        tcard->setResult(c, T("已完成"), Tok::Success);
                    else if (errtxt.contains(T("拒绝")))
                        tcard->setResult(c, T("已拒绝"), Tok::Error);
                    else
                        tcard->setResult(c, T("失败"), Tok::Error);
                }
            }
        }
        for (int i = h.size() - 1; i >= 0; --i) {
            const QJsonObject m = h.at(i).toObject();
            if (m.value(QStringLiteral("role")).toString() == QStringLiteral("assistant")
                && !m.value(QStringLiteral("content")).toString().isEmpty()
                && !m.contains(QStringLiteral("tool_calls"))) {
                lastAssistReply = m.value(QStringLiteral("content")).toString();
                break;
            }
        }
        assistCopyBtn->setEnabled(!lastAssistReply.isEmpty());
        assistMessageStack->setCurrentWidget(h.isEmpty() ? assistWelcome : assistChatPage);
        refreshSessionStats();
    };

    auto loadSession = [&] {
        QString id;
        QFile cf(QDir::homePath() + QStringLiteral("/.local/share/linghu/assistant/current-session"));
        if (cf.open(QIODevice::ReadOnly)) id = QString::fromUtf8(cf.readAll()).trimmed();
        if (id.isEmpty()) {
            QFile old(assistantSessionFile());
            if (old.open(QIODevice::ReadOnly)) {
                id = QString::number(QDateTime::currentMSecsSinceEpoch());
                QFile nf(assistantSessionsDir() + QLatin1Char('/') + id + QStringLiteral(".json"));
                if (nf.open(QIODevice::WriteOnly | QIODevice::Truncate)) { nf.write(old.readAll()); nf.close(); }
            }
        }
        if (id.isEmpty()) id = QString::number(QDateTime::currentMSecsSinceEpoch());
        assistSessionId = id;
        QFile f(assistantSessionsDir() + QLatin1Char('/') + assistSessionId + QStringLiteral(".json"));
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            applySessionObject(o);
        }
        refreshSessionCombo();
    };

    auto newSession = [&] {
        if (assistState == 3) return;
        if (!assistHistory.isEmpty() || !assistRows.isEmpty()) saveSession();
        clearAssistRows();
        assistHistory = QJsonArray();
        assistSessionTitleText.clear();
        assistTitleManual = false;
        assistLastTitleTurn.clear();
        assistGoal = QJsonObject();
        refreshGoalCard();
        lastAssistReply.clear();
        assistCopyBtn->setEnabled(false);
        assistSessionId = QString::number(QDateTime::currentMSecsSinceEpoch());
        QFile cf(QDir::homePath() + QStringLiteral("/.local/share/linghu/assistant/current-session"));
        if (cf.open(QIODevice::WriteOnly | QIODevice::Truncate)) cf.write(assistSessionId.toUtf8());
        assistInputEdit->clear();
        assistMessageStack->setCurrentWidget(assistWelcome);
        refreshSessionCombo();
        refreshSessionStats();
        assistInputEdit->setFocus();
    };

    auto switchSession = [&](const QString &id) {
        if (assistState == 3 || id.isEmpty() || id == assistSessionId) return;
        saveSession();
        QFile f(assistantSessionsDir() + QLatin1Char('/') + id + QStringLiteral(".json"));
        if (!f.open(QIODevice::ReadOnly)) { refreshSessionCombo(); return; }
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        clearAssistRows();
        assistHistory = QJsonArray();
        lastAssistReply.clear();
        assistCopyBtn->setEnabled(false);
        assistSessionId = id;
        applySessionObject(o);
        refreshSessionCombo();
        QFile cf(QDir::homePath() + QStringLiteral("/.local/share/linghu/assistant/current-session"));
        if (cf.open(QIODevice::WriteOnly | QIODevice::Truncate)) cf.write(assistSessionId.toUtf8());
    };

    auto updateWelcome = [&] {
        const QString m = assistMode->currentText();
        const bool free = (m == T("自由对话"));
        if (free) {
            welcomeTitle->setText(T("想从哪件事开始？"));
            welcomeSub->setText(T("直接输入问题，或选一个开头再补充。"));
        } else {
            welcomeTitle->setText(T("当前角色：%1").arg(m));
            welcomeSub->setText(T("在下方输入要处理的内容。"));
        }
        welcomeBtns->setVisible(free);
    };

    auto performTool = [&](const QString &name, const QJsonObject &args) -> QString {
        auto errJson = [](const QString &e) {
            return QJsonDocument(QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), e}}).toJson(QJsonDocument::Compact);
        };
        auto okJson = [](const QJsonValue &v) {
            return QJsonDocument(QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("result"), v}}).toJson(QJsonDocument::Compact);
        };
        auto approve = [&](const QString &what) -> bool {
            if (toolApprovalMode == 1) return true;
            if (toolApprovalMode == 2) return false;
            if (assistAutoApprove->isChecked()) return true;
            const auto ans = QMessageBox::question(&win, T("工具调用审批"),
                T("玲狐小姐想执行：\n\n%1\n\n允许这一次吗？").arg(what.left(1500)),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            return ans == QMessageBox::Yes;
        };
        if (name == QStringLiteral("get_current_time")) {
            const QDateTime now = QDateTime::currentDateTime();
            return okJson(now.toString(Qt::ISODateWithMs) + QStringLiteral(" (") + now.timeZoneAbbreviation() + QLatin1Char(')'));
        }
        if (name == QStringLiteral("device_state")) {
            const QJsonObject r = callDaemon(QStringLiteral("state.get"));
            if (!r.value(QStringLiteral("ok")).toBool()) return okJson(r);
            return okJson(deviceStateAllowed(r.value(QStringLiteral("result")).toObject()));
        }
        if (name == QStringLiteral("file_read")) {
            const QString path = expandUserPath(args.value(QStringLiteral("path")).toString());
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) return errJson(T("无法打开 ") + path + QStringLiteral("：") + f.errorString());
            const QString all = QString::fromUtf8(f.readAll());
            const QStringList lines = all.split(QLatin1Char('\n'));
            const int off = qMax(1, args.value(QStringLiteral("offset")).toInt(1));
            /* 上限照搬 DSH read：默认/最大 2000 行、单行最长 2000 字符、输出 50 KiB */
            const int lim = qBound(1, args.value(QStringLiteral("limit")).toInt(2000), 2000);
            QStringList part;
            for (int i = off - 1; i < lines.size() && i < off - 1 + lim; ++i) {
                QString line = lines.at(i);
                if (line.size() > 2000) line = line.left(2000) + QStringLiteral("…");
                part << QStringLiteral("%1: %2").arg(i + 1).arg(line);
            }
            QString text = part.join(QLatin1Char('\n'));
            const QByteArray tb = text.toUtf8();
            if (tb.size() > 51200) text = QString::fromUtf8(tb.left(51200));
            return okJson(QJsonObject{{QStringLiteral("path"), path},
                                      {QStringLiteral("total_lines"), lines.size()},
                                      {QStringLiteral("text"), text}});
        }
        if (name == QStringLiteral("file_list")) {
            const QString path = expandUserPath(args.value(QStringLiteral("path")).toString());
            QDir dir(path);
            if (!dir.exists()) return errJson(T("目录不存在：") + path);
            QStringList out;
            const QFileInfoList list = dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Name);
            for (const QFileInfo &fi : list.mid(0, 200))
                out << QStringLiteral("%1 %2 %3").arg(fi.isDir() ? QStringLiteral("d") : QStringLiteral("-")).arg(fi.size()).arg(fi.fileName());
            return okJson(QJsonObject{{QStringLiteral("path"), path},
                                      {QStringLiteral("entries"), out.join(QLatin1Char('\n')).left(20000)}});
        }
        if (name == QStringLiteral("file_write")) {
            const QString path = expandUserPath(args.value(QStringLiteral("path")).toString());
            const QString content = args.value(QStringLiteral("content")).toString();
            if (!approve(T("file_write：写入 %1（%2 字节）").arg(path).arg(content.toUtf8().size())))
                return errJson(T("用户拒绝了这次工具调用（user denied）"));
            QString oldText;
            { QFile of(path); if (of.open(QIODevice::ReadOnly)) oldText = QString::fromUtf8(of.readAll()); }
            QDir().mkpath(QFileInfo(path).absolutePath());
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return errJson(T("无法写入 ") + path + QStringLiteral("：") + f.errorString());
            const qint64 n = f.write(content.toUtf8());
            f.close();
            int added = 0, removed = 0;
            lineDiffCounts(oldText, content, &added, &removed);
            turnFileChanges.append(QJsonObject{{QStringLiteral("path"), path}, {QStringLiteral("added"), added}, {QStringLiteral("removed"), removed}});
            return okJson(QJsonObject{{QStringLiteral("path"), path}, {QStringLiteral("bytes"), n}});
        }
        if (name == QStringLiteral("shell_exec")) {
            const QString cmd = args.value(QStringLiteral("command")).toString();
            if (cmd.trimmed().isEmpty()) return errJson(T("command 为空"));
            if (!approve(QStringLiteral("shell_exec：\n%1").arg(cmd.left(1200))))
                return errJson(T("用户拒绝了这次工具调用（user denied）"));
            turnHadShell = true;
            /* 超时照搬 DSH bash-local：默认 120000ms、上限 600000ms */
            const int timeout = qBound(500, args.value(QStringLiteral("timeout_ms")).toInt(120000), 600000);
            QProcess sp;
            sp.setProcessChannelMode(QProcess::MergedChannels);
            sp.start(bashBin(), {QStringLiteral("-lc"), cmd});
            if (!sp.waitForStarted(2000)) return errJson(T("无法启动 bash"));
            if (!sp.waitForFinished(timeout)) {
                sp.kill();
                sp.waitForFinished(1000);
                const QString out = QString::fromUtf8(sp.readAll()).left(64000);
                return errJson(T("超时（%1 ms），已终止。输出：%2").arg(timeout).arg(out));
            }
            const QString out = QString::fromUtf8(sp.readAll()).left(64000);
            return okJson(QJsonObject{{QStringLiteral("exit_code"), sp.exitCode()}, {QStringLiteral("output"), out}});
        }
        if (name == QStringLiteral("load_skill")) {
            const QString nm = args.value(QStringLiteral("name")).toString();
            if (nm.contains(QLatin1Char('/')) || nm.contains(QStringLiteral("..")))
                return errJson(T("技能名不合法"));
            const QStringList roots = {QStringLiteral("/etc/linghu/skills"),
                                       QStringLiteral("/etc/linghu/nixos-skills"),
                                       QDir::homePath() + QStringLiteral("/.local/share/linghu/skills")};
            if (!nm.isEmpty()) {
                for (const QString &r : roots) {
                    const QStringList cands = {r + QLatin1Char('/') + nm,
                                               r + QLatin1Char('/') + nm + QStringLiteral(".md"),
                                               r + QLatin1Char('/') + nm + QStringLiteral("/SKILL.md"),
                                               r + QLatin1Char('/') + nm + QStringLiteral("/skill.md")};
                    for (const QString &p : cands) {
                        QFile f(p);
                        if (f.open(QIODevice::ReadOnly))
                            return okJson(QStringLiteral("<skill name=\"%1\" path=\"%2\">\n%3\n</skill>").arg(nm, p, QString::fromUtf8(f.readAll()).left(12000)));
                    }
                }
            }
            QStringList avail;
            for (const QString &r : roots) {
                QDir d(r);
                if (!d.exists()) continue;
                const QStringList ents = d.entryList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Name);
                for (const QString &e : ents) {
                    QString label = e;
                    if (label.endsWith(QStringLiteral(".md"))) label.chop(3);
                    if (label == QStringLiteral("README")) continue;
                    avail << label;
                }
            }
            return errJson((nm.isEmpty() ? T("需要 name 参数。") : T("找不到技能 ") + nm + QStringLiteral("。")) + T(" 可用技能：") + avail.join(QStringLiteral(", ")));
        }
        if (name == QStringLiteral("memory_note")) {
            const QString t = args.value(QStringLiteral("text")).toString().trimmed();
            if (t.isEmpty()) return errJson(T("text 为空"));
            const QString dir = QDir::homePath() + QStringLiteral("/.local/share/linghu/assistant");
            QDir().mkpath(dir);
            QFile f(dir + QStringLiteral("/MEMORY.md"));
            if (!f.open(QIODevice::WriteOnly | QIODevice::Append)) return errJson(T("无法写入 MEMORY.md：") + f.errorString());
            QString one = t; one.replace(QLatin1Char('\n'), QLatin1Char(' '));
            const QString line = QStringLiteral("- ") + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) + QLatin1Char(' ') + one.left(1000) + QLatin1Char('\n');
            f.write(line.toUtf8());
            f.close();
            return okJson(QJsonObject{{QStringLiteral("saved"), line.trimmed()}, {QStringLiteral("path"), f.fileName()}});
        }
        if (name == QStringLiteral("memory_search")) {
            const QString q = args.value(QStringLiteral("query")).toString().trimmed();
            QFile f(QDir::homePath() + QStringLiteral("/.local/share/linghu/assistant/MEMORY.md"));
            if (!f.open(QIODevice::ReadOnly)) return okJson(QJsonObject{{QStringLiteral("matches"), QString()}});
            const QStringList lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'));
            QStringList hits;
            for (const QString &l : lines) if (q.isEmpty() || l.contains(q, Qt::CaseInsensitive)) hits << l;
            return okJson(QJsonObject{{QStringLiteral("matches"), hits.mid(0, 50).join(QLatin1Char('\n')).left(8000)}});
        }
        if (name == QStringLiteral("goal_set") || name == QStringLiteral("goal_update")) {
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            auto parseTasks = [](const QJsonArray &raw) {
                QJsonArray out;
                for (const QJsonValue &tv : raw) {
                    if (tv.isString()) {
                        const QString s = tv.toString().trimmed();
                        if (!s.isEmpty()) out.append(QJsonObject{{QStringLiteral("title"), s}, {QStringLiteral("done"), false}});
                    } else if (tv.isObject()) {
                        const QJsonObject to = tv.toObject();
                        const QString s = to.value(QStringLiteral("title")).toString().trimmed();
                        if (!s.isEmpty()) out.append(QJsonObject{{QStringLiteral("title"), s}, {QStringLiteral("done"), to.value(QStringLiteral("done")).toBool()}});
                    }
                }
                return out;
            };
            if (name == QStringLiteral("goal_set")) {
                const QString title = args.value(QStringLiteral("title")).toString().trimmed();
                if (title.isEmpty()) return errJson(T("title 为空"));
                assistGoal = QJsonObject{{QStringLiteral("title"), title},
                                         {QStringLiteral("tasks"), parseTasks(args.value(QStringLiteral("tasks")).toArray())},
                                         {QStringLiteral("createdAt"), double(now)},
                                         {QStringLiteral("updatedAt"), double(now)},
                                         {QStringLiteral("done"), false},
                                         {QStringLiteral("doneAt"), 0}};
                refreshGoalCard();
                return okJson(assistGoal);
            }
            if (assistGoal.isEmpty()) {
                const QString title = args.value(QStringLiteral("title")).toString().trimmed();
                if (title.isEmpty()) return errJson(T("还没有目标，请先用 goal_set 建立目标。"));
                assistGoal = QJsonObject{{QStringLiteral("title"), title},
                                         {QStringLiteral("tasks"), QJsonArray()},
                                         {QStringLiteral("createdAt"), double(now)},
                                         {QStringLiteral("updatedAt"), double(now)},
                                         {QStringLiteral("done"), false},
                                         {QStringLiteral("doneAt"), 0}};
            }
            const QString newTitle = args.value(QStringLiteral("title")).toString().trimmed();
            if (!newTitle.isEmpty()) assistGoal.insert(QStringLiteral("title"), newTitle);
            if (args.contains(QStringLiteral("tasks")))
                assistGoal.insert(QStringLiteral("tasks"), parseTasks(args.value(QStringLiteral("tasks")).toArray()));
            if (args.contains(QStringLiteral("completed"))) {
                QJsonArray tasks = assistGoal.value(QStringLiteral("tasks")).toArray();
                const int n = args.value(QStringLiteral("completed")).toInt();
                for (int i = 0; i < tasks.size(); ++i) {
                    QJsonObject t = tasks.at(i).toObject();
                    t.insert(QStringLiteral("done"), i < n);
                    tasks.replace(i, t);
                }
                assistGoal.insert(QStringLiteral("tasks"), tasks);
            }
            if (args.contains(QStringLiteral("done"))) {
                const bool done = args.value(QStringLiteral("done")).toBool();
                assistGoal.insert(QStringLiteral("done"), done);
                if (done) {
                    QJsonArray tasks = assistGoal.value(QStringLiteral("tasks")).toArray();
                    for (int i = 0; i < tasks.size(); ++i) {
                        QJsonObject t = tasks.at(i).toObject();
                        t.insert(QStringLiteral("done"), true);
                        tasks.replace(i, t);
                    }
                    assistGoal.insert(QStringLiteral("tasks"), tasks);
                    if (qint64(assistGoal.value(QStringLiteral("doneAt")).toDouble()) <= 0)
                        assistGoal.insert(QStringLiteral("doneAt"), double(now));
                } else {
                    assistGoal.insert(QStringLiteral("doneAt"), 0);
                }
            }
            assistGoal.insert(QStringLiteral("updatedAt"), double(now));
            refreshGoalCard();
            return okJson(assistGoal);
        }
        if (name == QStringLiteral("ask_user_question")) {
            const QString q = args.value(QStringLiteral("question")).toString().trimmed();
            if (q.isEmpty()) return errJson(T("question 为空"));
            QStringList opts;
            for (const QJsonValue &v : args.value(QStringLiteral("options")).toArray()) {
                const QString s = v.toString().trimmed();
                if (!s.isEmpty()) opts << s;
            }
            if (opts.size() > 6) opts = opts.mid(0, 6);
            AskDialog dlg(&win);
            dlg.setWindowTitle(T("玲狐小姐的提问"));
            dlg.setModal(true);
            dlg.setMinimumWidth(420);
            auto *lv = new QVBoxLayout(&dlg);
            lv->setContentsMargins(16, 14, 16, 14);
            lv->setSpacing(8);
            auto *ql = new QLabel(q);
            ql->setWordWrap(true);
            ql->setTextInteractionFlags(Qt::TextSelectableByMouse);
            ql->setStyleSheet(QStringLiteral("font-weight: 700;"));
            ql->setAccessibleName(T("提问内容"));
            lv->addWidget(ql);
            QString answer;
            bool answered = false;
            QString selected;
            int selectedIdx = -1;
            bool manualSource = false;
            bool confirmSkip = false;
            QPushButton *skipBtn = nullptr;
            auto *sourceHint = new QLabel(T("请选择一项，或手动输入回答"));
            sourceHint->setWordWrap(true);
            sourceHint->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::TextMuted)));
            sourceHint->setAccessibleName(T("当前回答方式"));
            lv->addWidget(sourceHint);
            QVector<QPushButton *> optBtns;
            QPushButton *ok = nullptr;
            QLineEdit *edit = nullptr;
            auto updateSend = [&]() {
                const bool has = manualSource ? (edit && !edit->text().trimmed().isEmpty()) : !selected.isEmpty();
                if (ok) ok->setEnabled(has);
                if (manualSource) sourceHint->setText(T("将发送手动回答"));
                else if (!selected.isEmpty()) sourceHint->setText(T("已选第 %1 项").arg(selectedIdx + 1));
                else sourceHint->setText(T("请选择一项，或手动输入回答"));
            };
            auto resetSkipConfirm = [&]() {
                if (!confirmSkip) return;
                confirmSkip = false;
                if (skipBtn) {
                    skipBtn->setText(T("跳过"));
                    skipBtn->setAccessibleName(T("跳过这个问题，不发送回答"));
                }
            };
            for (int i = 0; i < opts.size(); ++i) {
                auto *b = new QPushButton(opts.at(i));
                b->setAccessibleName(opts.at(i));
                b->setCheckable(true);
                b->setAutoDefault(false);
                lv->addWidget(b);
                optBtns.append(b);
                QObject::connect(b, &QPushButton::clicked, [&, b, i]() {
                    if (!b->isChecked()) { selected.clear(); selectedIdx = -1; resetSkipConfirm(); updateSend(); return; }
                    selected = b->text();
                    selectedIdx = i;
                    manualSource = false;
                    for (QPushButton *o : optBtns) if (o != b && o->isChecked()) o->setChecked(false);
                    resetSkipConfirm();
                    updateSend();
                });
            }
            auto *hint = new QLabel(T("或者手动输入回答："));
            lv->addWidget(hint);
            edit = new QLineEdit;
            edit->setAccessibleName(T("手动回答"));
            edit->setPlaceholderText(T("输入回答…"));
            lv->addWidget(edit);
            QObject::connect(edit, &QLineEdit::textEdited, [&](const QString &t) {
                manualSource = !t.trimmed().isEmpty();
                resetSkipConfirm();
                updateSend();
            });
            auto *bh = new QHBoxLayout;
            bh->addStretch(1);
            skipBtn = new QPushButton(T("跳过"));
            skipBtn->setAccessibleName(T("跳过这个问题，不发送回答"));
            skipBtn->setAutoDefault(false);
            bh->addWidget(skipBtn);
            ok = new QPushButton(T("发送回答"));
            ok->setAutoDefault(false);
            ok->setAccessibleName(T("发送回答"));
            ok->setEnabled(false);
            bh->addWidget(ok);
            lv->addLayout(bh);
            QObject::connect(ok, &QPushButton::clicked, [&]() {
                // 仅「发送回答」提交；按当前来源发送（选项或手动回答），不猜
                if (manualSource && !edit->text().trimmed().isEmpty()) {
                    answer = edit->text().trimmed();
                    answered = true;
                    dlg.accept();
                    return;
                }
                if (!selected.isEmpty()) {
                    answer = selected;
                    answered = true;
                    dlg.accept();
                }
            });
            updateSend();
            const auto skipAction = [&]() {
                const bool hasContent = !selected.isEmpty() || (edit && !edit->text().trimmed().isEmpty());
                if (!hasContent) { dlg.reject(); return; }
                if (confirmSkip) return;   // 再次 Esc / 关窗不舍弃，必须激活确认按钮
                confirmSkip = true;
                if (skipBtn) {
                    skipBtn->setText(T("确认跳过"));
                    skipBtn->setAccessibleName(T("确认跳过，舍弃回答"));
                }
                sourceHint->setText(T("将舍弃当前回答"));
            };
            dlg.onSkip = skipAction;
            QObject::connect(skipBtn, &QPushButton::clicked, [&]() {
                const bool hasContent = !selected.isEmpty() || (edit && !edit->text().trimmed().isEmpty());
                if (!hasContent || confirmSkip) { dlg.reject(); return; }
                skipAction();
            });
            if (qEnvironmentVariableIsSet("LINGHU_ASK_AUTOTEST")) {
                QTimer::singleShot(1200, &dlg, [&]() {
                    if (!optBtns.isEmpty()) {
                        optBtns.first()->click();
                    } else if (edit) {
                        edit->setText(QStringLiteral("test"));
                        manualSource = true;
                        updateSend();
                    }
                    if (ok) ok->click();
                });
            }
            setAssistState(3, T("等待你的回答…"));
            const int rc = dlg.exec();
            setAssistState(3, QString());
            if (rc != QDialog::Accepted || !answered) return okJson(QJsonObject{{QStringLiteral("skipped"), true}});
            return okJson(QJsonObject{{QStringLiteral("answer"), answer}});
        }
        if (name == QStringLiteral("web_search"))
            return webSearchResultJson(args.value(QStringLiteral("query")).toString(), args.value(QStringLiteral("limit")).toInt(5));
        if (name == QStringLiteral("web_fetch"))
            return webFetchResultJson(args.value(QStringLiteral("url")).toString(), args.value(QStringLiteral("max_chars")).toInt(6000));
        return errJson(T("未知工具：") + name);
    };

    auto sendAssistant = [&] {
        if (assistBusy || assistState != 1) return;
        const QString text = assistInputEdit->toPlainText();
        if (text.trimmed().isEmpty()) return;
        const QString mode = assistMode->currentText();
        addChatRow(true, text);
        assistMessageStack->setCurrentWidget(assistChatPage);
        assistInputEdit->clear();
        adjustInputHeight();
        assistBusy = true;
        assistStopRequested = false;
        turnFileChanges = QJsonArray();
        turnHadShell = false;
        turnToolCards.clear();
        turnStartMs = QDateTime::currentMSecsSinceEpoch();
        turnSteps = 0;
        turnPromptTokens = 0;
        turnCompletionTokens = 0;
        turnCachedTokens = 0;
        turnGenMs = 0;
        turnGenN = 0;
        turnWindowUsed = 0;
        setAssistState(3, QString());
        const QString modelId = assistModelCombo->currentData().toString();
        const QJsonArray toolDefs = assistantToolsSchema();
        auto conversation = std::make_shared<QJsonArray>();
        conversation->append(QJsonObject{{QStringLiteral("role"), QStringLiteral("system")}, {QStringLiteral("content"), assistantSystemPrompt(mode)}});
        for (const QJsonValue &v : assistHistory) {
            QJsonObject mo = v.toObject();
            mo.remove(QStringLiteral("reasoning"));
            mo.remove(QStringLiteral("files"));
            mo.remove(QStringLiteral("shellUnknown"));
            conversation->append(mo);
        }
        conversation->append(QJsonObject{{QStringLiteral("role"), QStringLiteral("user")}, {QStringLiteral("content"), text}});

        {
            auto estTokens = [](const QJsonArray &arr) {
                int t = 0;
                for (int i = 1; i < arr.size(); ++i) {
                    const QJsonObject m = arr.at(i).toObject();
                    const QString c = m.value(QStringLiteral("content")).toString();
                    t += int(c.length() / 3) + 8;
                    if (m.contains(QStringLiteral("tool_calls"))) t += 32;
                }
                return t;
            };
            const int est = estTokens(*conversation);
            const int effectiveBudget = assistContextBudget > 0 ? assistContextBudget
                                      : (assistCtxLimit > 0 ? int(assistCtxLimit * 9 / 10) : 0);
            if (effectiveBudget > 0 && est > effectiveBudget && conversation->size() > 5) {
                const QJsonArray old = *conversation;
                const int keepFrom = qMax(1, old.size() - 4);
                QJsonArray dropped;
                for (int i = 1; i < keepFrom; ++i) dropped.append(old.at(i));
                if (!dropped.isEmpty()) {
                    const QString sum = summarizeForContext(dropped);
                    QJsonArray neu;
                    neu.append(old.at(0));
                    if (!sum.isEmpty())
                        neu.append(QJsonObject{{QStringLiteral("role"), QStringLiteral("user")}, {QStringLiteral("content"), T("[此前对话摘要] ") + sum}});
                    for (int i = keepFrom; i < old.size(); ++i) neu.append(old.at(i));
                    *conversation = neu;
                    addChatRow(false, sum.isEmpty()
                        ? T("上下文已压缩：丢弃前 %1 条消息（摘要失败）").arg(dropped.size())
                        : T("上下文已压缩：前 %1 条 → 摘要 %2 字（预算 %3 tokens，估算 %4）").arg(dropped.size()).arg(sum.length()).arg(effectiveBudget).arg(est));
                }
            }
        }

        pendingRow = addChatRow(false, T("正在思考…"));
        scrollToLatest();
        auto failNow = [&, text](const QString &reason) {
            if (pendingRow) { removeRow(pendingRow); pendingRow = nullptr; }
            if (assistInputEdit->toPlainText().trimmed().isEmpty()) assistInputEdit->setPlainText(text);
            assistBusy = false;
            setAssistState(4, reason);
        };

        auto rr = std::make_shared<std::function<void(int)>>();
        *rr = [&, conversation, toolDefs, modelId, rr, failNow](int depth) {
            struct RS {
                QByteArray buf;
                QString think;
                QString content;
                bool sawSse = false;
                bool started = false;
                int promptTokens = -1;
                int completionTokens = -1;
                int cachedTokens = -1;
                double genMs = 0;
                int genN = 0;
                QString finish;
                QMap<int, QJsonObject> tcs;
            };
            auto rs = std::make_shared<RS>();
            auto *p = new QProcess(&win);
            assistActiveProc = p;
            QJsonObject body{{QStringLiteral("model"), modelId.isEmpty() ? QStringLiteral("linghu-assistant") : modelId},
                             {QStringLiteral("messages"), *conversation},
                             {QStringLiteral("stream"), true},
                             {QStringLiteral("stream_options"), QJsonObject{{QStringLiteral("include_usage"), true}}},
                             {QStringLiteral("tools"), toolDefs},
                             {QStringLiteral("tool_choice"), QStringLiteral("auto")},
                             {QStringLiteral("chat_template_kwargs"), QJsonObject{{QStringLiteral("enable_thinking"), true}}}};
            const QByteArray payload = QJsonDocument(body).toJson(QJsonDocument::Compact);
            QStringList args{"-sS", "-N", "-m", "300", "-H", "Content-Type: application/json", "--data-binary", "@-",
                             "http://127.0.0.1:8080/v1/chat/completions"};
            QObject::connect(p, &QProcess::readyReadStandardOutput, [&, p, rs]() {
                rs->buf += p->readAllStandardOutput();
                for (;;) {
                    const int nl = rs->buf.indexOf('\n');
                    if (nl < 0) break;
                    const QByteArray line = rs->buf.left(nl);
                    rs->buf.remove(0, nl + 1);
                    const QByteArray raw = line.trimmed();
                    if (!raw.startsWith("data:")) continue;
                    const QByteArray data = raw.mid(5).trimmed();
                    if (data == "[DONE]") continue;
                    const QJsonObject chunk = QJsonDocument::fromJson(data).object();
                    const QJsonObject usage = chunk.value(QStringLiteral("usage")).toObject();
                    if (!usage.isEmpty()) {
                        rs->promptTokens = usage.value(QStringLiteral("prompt_tokens")).toInt(-1);
                        rs->completionTokens = usage.value(QStringLiteral("completion_tokens")).toInt(-1);
                        const QJsonObject ptd = usage.value(QStringLiteral("prompt_tokens_details")).toObject();
                        if (ptd.contains(QStringLiteral("cached_tokens"))) rs->cachedTokens = ptd.value(QStringLiteral("cached_tokens")).toInt();
                    }
                    const QJsonObject tim = chunk.value(QStringLiteral("timings")).toObject();
                    if (!tim.isEmpty()) { rs->genMs = tim.value(QStringLiteral("predicted_ms")).toDouble(); rs->genN = tim.value(QStringLiteral("predicted_n")).toInt(); }
                    const QJsonArray choices = chunk.value(QStringLiteral("choices")).toArray();
                    if (choices.isEmpty()) continue;
                    rs->sawSse = true;
                    const QJsonObject c0 = choices.at(0).toObject();
                    const QJsonObject delta = c0.value(QStringLiteral("delta")).toObject();
                    const QString rc = delta.value(QStringLiteral("reasoning_content")).toString();
                    const QString cc = delta.value(QStringLiteral("content")).toString();
                    const QString fr = c0.value(QStringLiteral("finish_reason")).toString();
                    if (!fr.isEmpty()) rs->finish = fr;
                    const QJsonArray dtc = delta.value(QStringLiteral("tool_calls")).toArray();
                    for (const QJsonValue &tv : dtc) {
                        const QJsonObject t = tv.toObject();
                        const int ix = t.value(QStringLiteral("index")).toInt(0);
                        QJsonObject cur = rs->tcs.value(ix);
                        const QString tid = t.value(QStringLiteral("id")).toString();
                        if (!tid.isEmpty()) cur.insert(QStringLiteral("id"), tid);
                        const QJsonObject fn = t.value(QStringLiteral("function")).toObject();
                        const QString fname = fn.value(QStringLiteral("name")).toString();
                        if (!fname.isEmpty()) cur.insert(QStringLiteral("name"), cur.value(QStringLiteral("name")).toString() + fname);
                        const QString fargs = fn.value(QStringLiteral("arguments")).toString();
                        if (!fargs.isEmpty()) cur.insert(QStringLiteral("arguments"), cur.value(QStringLiteral("arguments")).toString() + fargs);
                        rs->tcs.insert(ix, cur);
                    }
                    if (!pendingRow) continue;
                    if (!rc.isEmpty()) {
                        rs->think += rc;
                        if (!rs->started) { rs->started = true; pendingRow->setText(QString()); }
                        pendingRow->appendThink(rc);
                    }
                    if (!cc.isEmpty()) {
                        rs->content += cc;
                        if (!rs->started) { rs->started = true; pendingRow->setText(QString()); }
                        pendingRow->appendText(cc);
                    }
                    if (!rc.isEmpty() || !cc.isEmpty()) scrollToLatest();   /* 流式输出期间滚动显示 */
                }
            });
            QObject::connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                             [&, p, rs, depth, conversation, toolDefs, modelId, rr, failNow](int code, QProcess::ExitStatus status) {
                const QByteArray rest = p->readAllStandardOutput();
                const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
                p->deleteLater();
                assistActiveProc = nullptr;
                const bool stopped = assistStopRequested;
                assistStopRequested = false;
                if (stopped) {
                    assistBusy = false;
                    const QString got = stripThink(rs->content).trimmed();
                    const QString th = rs->think.trimmed();
                    if (!pendingRow && !got.isEmpty()) pendingRow = addChatRow(false, got);
                    if (pendingRow) {
                        if (got.isEmpty() && th.isEmpty()) removeRow(pendingRow);
                        else {
                            pendingRow->setText(got.isEmpty() ? T("（已停止，未生成正文）") : got);
                            pendingRow->setMeta(T("已停止 · 回复中断"));
                            pendingRow->finishThink();
                        }
                        pendingRow = nullptr;
                    }
                    setAssistState(1, QString());
                    scrollToLatest();
                    return;
                }
                if (code != 0 || status != QProcess::NormalExit) {
                    failNow(err.isEmpty() ? T("curl 失败") : err.left(200));
                    return;
                }
                QString content = stripThink(rs->content).trimmed();
                const QString think = rs->think.trimmed();
                QJsonArray toolCalls;
                if (rs->sawSse || rs->started || !rs->tcs.isEmpty()) {
                    for (auto it = rs->tcs.constBegin(); it != rs->tcs.constEnd(); ++it) {
                        QJsonObject t = it.value();
                        QString id = t.value(QStringLiteral("id")).toString();
                        if (id.isEmpty()) id = QStringLiteral("call_%1_%2").arg(depth).arg(it.key());
                        toolCalls.append(QJsonObject{{QStringLiteral("id"), id},
                                                     {QStringLiteral("type"), QStringLiteral("function")},
                                                     {QStringLiteral("function"), QJsonObject{{QStringLiteral("name"), t.value(QStringLiteral("name")).toString()},
                                                                                              {QStringLiteral("arguments"), t.value(QStringLiteral("arguments")).toString()}}}});
                    }
                } else {
                    const QByteArray all = rs->buf.isEmpty() ? rest : rs->buf + rest;
                    const QJsonObject r = QJsonDocument::fromJson(all).object();
                    const QJsonObject msgObj = r.value(QStringLiteral("choices")).toArray().at(0).toObject()
                        .value(QStringLiteral("message")).toObject();
                    content = stripThink(msgObj.value(QStringLiteral("content")).toString());
                    toolCalls = msgObj.value(QStringLiteral("tool_calls")).toArray();
                    rs->promptTokens = r.value(QStringLiteral("usage")).toObject().value(QStringLiteral("prompt_tokens")).toInt(-1);
                    rs->completionTokens = r.value(QStringLiteral("usage")).toObject().value(QStringLiteral("completion_tokens")).toInt(-1);
                    {
                        const QJsonObject ptd = r.value(QStringLiteral("usage")).toObject().value(QStringLiteral("prompt_tokens_details")).toObject();
                        if (ptd.contains(QStringLiteral("cached_tokens"))) rs->cachedTokens = ptd.value(QStringLiteral("cached_tokens")).toInt();
                        const QJsonObject tim = r.value(QStringLiteral("timings")).toObject();
                        if (!tim.isEmpty()) { rs->genMs = tim.value(QStringLiteral("predicted_ms")).toDouble(); rs->genN = tim.value(QStringLiteral("predicted_n")).toInt(); }
                    }
                }
                if (toolCalls.isEmpty() && rs->content.contains(QStringLiteral("<tool_call>"))) {
                    static const QRegularExpression callRe(QStringLiteral("<tool_call>\\s*<function=([A-Za-z0-9_]+)>([\\s\\S]*?)</function>\\s*</tool_call>"));
                    static const QRegularExpression paramRe(QStringLiteral("<parameter=([A-Za-z0-9_]+)>\\s*([\\s\\S]*?)\\s*</parameter>"));
                    QString cleaned = rs->content;
                    QRegularExpressionMatchIterator it = callRe.globalMatch(rs->content);
                    int ci = 0;
                    while (it.hasNext()) {
                        const QRegularExpressionMatch m = it.next();
                        const QString fname = m.captured(1);
                        QJsonObject targs;
                        QRegularExpressionMatchIterator pi = paramRe.globalMatch(m.captured(2));
                        while (pi.hasNext()) {
                            const QRegularExpressionMatch pm = pi.next();
                            const QString k = pm.captured(1);
                            const QString v = pm.captured(2).trimmed();
                            bool isNum = false;
                            const qlonglong n = v.toLongLong(&isNum);
                            targs.insert(k, isNum ? QJsonValue(n) : QJsonValue(v));
                        }
                        toolCalls.append(QJsonObject{{QStringLiteral("id"), QStringLiteral("call_txt_%1_%2").arg(depth).arg(ci++)},
                                                     {QStringLiteral("type"), QStringLiteral("function")},
                                                     {QStringLiteral("function"), QJsonObject{{QStringLiteral("name"), fname},
                                                                                              {QStringLiteral("arguments"), QString::fromUtf8(QJsonDocument(targs).toJson(QJsonDocument::Compact))}}}});
                        cleaned.remove(m.captured(0));
                    }
                    if (!toolCalls.isEmpty()) {
                        content = cleaned.trimmed();
                        if (pendingRow) pendingRow->setText(content);
                    }
                }
                if (!toolCalls.isEmpty()) {
                    if (rs->promptTokens >= 0) turnPromptTokens += rs->promptTokens;
                    if (rs->completionTokens >= 0) turnCompletionTokens += rs->completionTokens;
                    if (rs->cachedTokens >= 0) turnCachedTokens += rs->cachedTokens;
                    if (rs->genMs > 0) { turnGenMs += rs->genMs; turnGenN += rs->genN; }
                    if (rs->promptTokens >= 0) turnWindowUsed = rs->promptTokens + qMax(0, rs->completionTokens);
                    turnSteps += 1;
                    QJsonObject am{{QStringLiteral("role"), QStringLiteral("assistant")},
                                   {QStringLiteral("content"), content}};
                    am.insert(QStringLiteral("tool_calls"), toolCalls);
                    conversation->append(am);
                    for (const QJsonValue &cv : toolCalls) {
                        const QJsonObject tc = cv.toObject();
                        const QString fnName = tc.value(QStringLiteral("function")).toObject().value(QStringLiteral("name")).toString();
                        const QString argStr = tc.value(QStringLiteral("function")).toObject().value(QStringLiteral("arguments")).toString();
                        QJsonObject targs = QJsonDocument::fromJson(argStr.toUtf8()).object();
                        const QString compactArgs = QString::fromUtf8(QJsonDocument(targs).toJson(QJsonDocument::Compact)).left(2000);
                        ToolCard *tcard = addToolCard(fnName, compactArgs);
                        turnToolCards.append(tcard);
                        const QString res = performTool(fnName, targs);
                        {
                            const QJsonObject rj = QJsonDocument::fromJson(res.toUtf8()).object();
                            const QString errtxt = rj.value(QStringLiteral("error")).toString();
                            if (rj.value(QStringLiteral("ok")).toBool())
                                tcard->setResult(res, T("已完成"), Tok::Success);
                            else if (errtxt.contains(T("拒绝")))
                                tcard->setResult(res, T("已拒绝"), Tok::Error);
                            else
                                tcard->setResult(res, T("失败"), Tok::Error);
                        }
                        conversation->append(QJsonObject{{QStringLiteral("role"), QStringLiteral("tool")},
                                                         {QStringLiteral("tool_call_id"), tc.value(QStringLiteral("id")).toString()},
                                                         {QStringLiteral("content"), res}});
                    }
                    scrollToLatest();
                    /* 工具步数不设上限：经事件循环续跑（不递归累栈），一直跑到模型给出最终回复 */
                    QTimer::singleShot(0, &win, [rr, depth]() { (*rr)(depth + 1); });
                    return;
                }
                if (content.isEmpty() && !think.isEmpty() && toolCalls.isEmpty()) content = think;
                if (content.isEmpty()) {
                    failNow(T("未收到有效回复"));
                    return;
                }
                if (rs->promptTokens >= 0) turnPromptTokens += rs->promptTokens;
                if (rs->completionTokens >= 0) turnCompletionTokens += rs->completionTokens;
                if (rs->cachedTokens >= 0) turnCachedTokens += rs->cachedTokens;
                if (rs->genMs > 0) { turnGenMs += rs->genMs; turnGenN += rs->genN; }
                if (rs->promptTokens >= 0) turnWindowUsed = rs->promptTokens + qMax(0, rs->completionTokens);
                turnSteps += 1;
                const qint64 turnMs = qMax<qint64>(0, QDateTime::currentMSecsSinceEpoch() - turnStartMs);
                const double turnSec = turnMs / 1000.0;
                const double turnTps = turnSec > 0 ? turnCompletionTokens / turnSec : 0;
                assistBusy = false;
                assistHistory = QJsonArray();
                for (int i = 1; i < conversation->size(); ++i) assistHistory.append(conversation->at(i));
                QJsonObject finalMsg{{QStringLiteral("role"), QStringLiteral("assistant")}, {QStringLiteral("content"), content}};
                if (!think.isEmpty()) finalMsg.insert(QStringLiteral("reasoning"), think);
                if (!turnFileChanges.isEmpty()) finalMsg.insert(QStringLiteral("files"), turnFileChanges);
                if (turnHadShell) finalMsg.insert(QStringLiteral("shellUnknown"), true);
                finalMsg.insert(QStringLiteral("stats"), QJsonObject{{QStringLiteral("steps"), turnSteps},
                                                                     {QStringLiteral("ms"), double(turnMs)},
                                                                     {QStringLiteral("prompt"), turnPromptTokens},
                                                                     {QStringLiteral("completion"), turnCompletionTokens},
                                                                     {QStringLiteral("cached"), turnCachedTokens},
                                                                     {QStringLiteral("gen_ms"), turnGenMs},
                                                                     {QStringLiteral("gen_n"), turnGenN},
                                                                     {QStringLiteral("window"), turnWindowUsed}});
                assistHistory.append(finalMsg);
                lastAssistReply = content;
                {
                    const QString turnId = QString::number(turnStartMs);
                    if (!assistTitleManual && assistLastTitleTurn != turnId) {
                        assistSessionTitleText = assistantSessionTitle(assistHistory);
                        assistLastTitleTurn = turnId;
                    }
                }
                saveSession();
                if (pendingRow) {
                    pendingRow->setText(content);
                    if (pendingRow->thinkLabel->text().isEmpty() && !think.isEmpty()) pendingRow->setThink(think);
                    pendingRow->finishThink();
                    QVector<QWidget *> newFiles;
                    if (!turnFileChanges.isEmpty() || turnHadShell)
                        newFiles.append(addFileChangeCard(turnFileChanges, turnHadShell));
                    {
                        // v4 完成顺序：回答（含本轮统计）→ 失败 → 文件 → 成功过程（分组）
                        for (ToolCard *c : turnToolCards) assistChatLay->removeWidget(c);
                        for (QWidget *f : newFiles) assistChatLay->removeWidget(f);
                        const int idx = assistChatLay->indexOf(pendingRow);
                        if (idx >= 0) {
                            int ins = idx + 1;
                            QVector<ToolCard *> failedCards, okCards;
                            for (ToolCard *c : turnToolCards) (c->failed() ? failedCards : okCards).append(c);
                            for (ToolCard *c : failedCards) assistChatLay->insertWidget(ins++, c);
                            for (QWidget *f : newFiles) assistChatLay->insertWidget(ins++, f);
                            const bool withThink = !pendingRow->thinkLabel->text().trimmed().isEmpty();
                            if (okCards.size() >= 2) {
                                auto *g = new ProcessGroupCard(okCards.size(), withThink);
                                assistProcessCards.append(g);
                                assistChatLay->insertWidget(ins++, g);
                                for (ToolCard *c : okCards) g->addChild(c);
                            } else {
                                for (ToolCard *c : okCards) assistChatLay->insertWidget(ins++, c);
                            }
                        }
                        turnToolCards.clear();
                    }
                    turnFileChanges = QJsonArray();
                    turnHadShell = false;
                    QString meta = T("%1 步 · %2s · tokens %3 → %4 · %5 tok/s")
                                       .arg(turnSteps).arg(turnSec, 0, 'f', 1).arg(turnPromptTokens).arg(turnCompletionTokens).arg(turnTps, 0, 'f', 1);
                    if (rs->finish == QStringLiteral("length")) meta += T(" · 达到长度上限");
                    pendingRow->setMeta(meta);
                    pendingRow = nullptr;
                }
                assistCopyBtn->setEnabled(true);
                setAssistState(1, QString());
                scrollToLatest();
            });
            QObject::connect(p, &QProcess::errorOccurred, [&, p, failNow](QProcess::ProcessError err) {
                if (err != QProcess::FailedToStart) return;
                p->deleteLater();
                assistActiveProc = nullptr;
                failNow(T("无法启动 curl"));
            });
            p->start(assistantBase(), args);
            p->write(payload);
            p->closeWriteChannel();
        };
        (*rr)(0);
    };

    auto refreshModelList = [&](bool reload) {
        auto *p = new QProcess(&win);
        QStringList args{"-sS", "-m", "5", reload ? QStringLiteral("http://127.0.0.1:8080/models?reload=1") : QStringLiteral("http://127.0.0.1:8080/models")};
        QObject::connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), [&, p](int code, QProcess::ExitStatus st) {
            const QByteArray out = p->readAllStandardOutput();
            p->deleteLater();
            if (code != 0 || st != QProcess::NormalExit) return;
            const QJsonObject r = QJsonDocument::fromJson(out).object();
            const QJsonArray data = r.value(QStringLiteral("data")).toArray();
            QStringList ids;
            for (const QJsonValue &v : data) {
                const QString id = v.toObject().value(QStringLiteral("id")).toString();
                if (!id.isEmpty()) ids << id;
            }
            if (ids.isEmpty()) { assistModelCombo->setVisible(false); assistModelCard->setVisible(false); return; }
            const QString current = assistModelCombo->currentData().toString();
            QSignalBlocker b(assistModelCombo);
            assistModelCombo->clear();
            for (const QString &id : ids) {
                assistModelCombo->addItem(id, id);
                assistModelCombo->setItemData(assistModelCombo->count() - 1, id, Qt::ToolTipRole);
            }
            {
                const int w = assistModelCombo->view()->sizeHintForColumn(0);
                assistModelCombo->view()->setMinimumWidth(w > 0 ? qMin(w + 32, 680) : 0);
            }
            int idx = current.isEmpty() ? 0 : qMax(0, ids.indexOf(current));
            if (!assistModelArg.isEmpty()) { const int fi = ids.indexOf(assistModelArg); if (fi >= 0) idx = fi; }
            assistModelCombo->setCurrentIndex(idx);
            assistModelCombo->setVisible(false);
            assistModelCard->setVisible(true);
            updateModelCard();
        });
        QObject::connect(p, &QProcess::errorOccurred, [&, p](QProcess::ProcessError) { p->deleteLater(); });
        p->start(assistantBase(), args);
    };

    auto buildModelManagerBody = [&](QWidget *parent) -> QWidget * {
        auto *dlg = new QWidget(parent);
        auto *dv = new QVBoxLayout(dlg);
        const QString mdir = linghuModelsDir();
        QDir().mkpath(mdir);
        auto *dirLabel = new QLabel(T("模型目录：%1\n非 NixOS：用 `llama-server --models-dir %1` 启动 router，模型下载完成后会出现在「模型」下拉里。").arg(mdir));
        dirLabel->setWordWrap(true);
        dirLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        dv->addWidget(dirLabel);
        QFile mf(shareFile(QStringLiteral("official-models.json")));
        QJsonArray arr;
        if (mf.open(QIODevice::ReadOnly)) arr = QJsonDocument::fromJson(mf.readAll()).array();
        auto *note = new QLabel(arr.isEmpty()
            ? T("找不到官方模型清单（official-models.json）——本机未安装 share/linghu 数据。")
            : T("官方 NovaMax 模型清单（代表量化；共 %1 项）。「已下载」按文件存在且大小一致判断；下载使用 aria2 多连接续传（无 aria2 时退回 curl -C -）。").arg(arr.size()));
        note->setWordWrap(true);
        dv->addWidget(note);
        auto *list = new QListWidget;
        list->setSelectionMode(QAbstractItemView::NoSelection);
        dv->addWidget(list, 1);
        auto *closeRow = new QHBoxLayout;
        closeRow->addStretch(1);
        auto *closeBtn = new QPushButton(T("关闭"));
        closeRow->addWidget(closeBtn);
        dv->addLayout(closeRow);
        if (qobject_cast<QDialog *>(parent))
            QObject::connect(closeBtn, &QPushButton::clicked, parent, &QDialog::close);
        else closeBtn->setVisible(false);

        for (const QJsonValue &v : arr) {
            const QJsonObject m = v.toObject();
            const QJsonArray files = m.value(QStringLiteral("files")).toArray();
            if (files.isEmpty()) continue;
            const QJsonObject f0 = files.at(0).toObject();
            const QString fname = f0.value(QStringLiteral("name")).toString();
            const qint64 fsize = qint64(f0.value(QStringLiteral("size")).toDouble());
            const QString url = f0.value(QStringLiteral("url")).toString();
            const bool multi = m.value(QStringLiteral("multi")).toBool();
            const QString mname = m.value(QStringLiteral("name")).toString();
            const QString mquant = m.value(QStringLiteral("quant")).toString();
            auto *item = new QListWidgetItem(list);
            auto *w = new QWidget;
            auto *hl = new QHBoxLayout(w);
            hl->setContentsMargins(8, 4, 8, 4);
            hl->setSpacing(8);
            auto *title = new QLabel(QStringLiteral("%1 · %2").arg(mname, mquant));
            QFont tf = title->font();
            tf.setBold(true);
            title->setFont(tf);
            hl->addWidget(title, 3);
            auto *sizeLbl = new QLabel(QStringLiteral("%1 GB").arg(double(fsize) / 1e9, 0, 'f', 1));
            hl->addWidget(sizeLbl);
            auto *status = new QLabel;
            status->setMinimumWidth(150);
            hl->addWidget(status, 2);
            auto *bar = new QProgressBar;
            bar->setMaximum(100);
            bar->setFixedWidth(140);
            hl->addWidget(bar);
            auto *btn = new QPushButton;
            hl->addWidget(btn);
            auto *applyBtn = new QPushButton(T("应用"));
            applyBtn->setAutoDefault(false);
            applyBtn->setAccessibleName(T("应用官方模型预设"));
            applyBtn->setEnabled(false);
            hl->addWidget(applyBtn);
            const QString finalPath = mdir + QLatin1Char('/') + fname;
            const QString partPath = finalPath + QStringLiteral(".part");
            auto refreshState = [=]() {
                applyBtn->setEnabled(false);
                if (multi) {
                    status->setText(T("多文件（暂不支持）"));
                    btn->setText(T("未下载"));
                    btn->setEnabled(false);
                    bar->setVisible(false);
                    return;
                }
                if (QFileInfo::exists(finalPath) && QFileInfo(finalPath).size() == fsize) {
                    status->setText(T("已下载"));
                    btn->setText(T("已下载"));
                    btn->setEnabled(false);
                    bar->setVisible(false);
                    applyBtn->setEnabled(true);
                } else if (QFileInfo::exists(partPath) && QFileInfo(partPath).size() > 0) {
                    const int pct = fsize > 0 ? int(qMin<qint64>(100, 100 * QFileInfo(partPath).size() / fsize)) : 0;
                    status->setText(T("未完成 %1%（可续传）").arg(pct));
                    btn->setText(T("继续下载"));
                    btn->setEnabled(true);
                    bar->setVisible(true);
                    bar->setValue(pct);
                } else {
                    status->setText(T("未下载"));
                    btn->setText(T("下载"));
                    btn->setEnabled(true);
                    bar->setVisible(false);
                    bar->setValue(0);
                }
            };
            refreshState();
            QObject::connect(applyBtn, &QPushButton::clicked, [&, fname]() {
                const QString mid = QFileInfo(fname).completeBaseName();
                const auto ans = QMessageBox::question(&win, T("应用官方模型预设"),
                    T("切到官方模型预设（router）并重启 llama-server；会中断当前会话。继续？"),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
                if (ans != QMessageBox::Yes) return;
                const QJsonObject r = callDaemon("assistant.reset");
                if (!r.value("ok").toBool()) {
                    QMessageBox::warning(&win, T("应用官方模型预设"), T("切换失败：%1").arg(r.value("error").toString()));
                    return;
                }
                auto *at = new QTimer(&win);
                auto atries = std::make_shared<int>(0);
                QObject::connect(at, &QTimer::timeout, &win, [&, at, atries, mid]() {
                    if (++(*atries) > 30) { at->stop(); at->deleteLater(); return; }
                    const QJsonObject g = callDaemon("assistant.get");
                    const QJsonObject res = g.value("result").toObject();
                    if (res.value("active").toString() == QStringLiteral("active")) {
                        // 要按实际运行参数判断：有声明式 assistantArgs 时 reset 会回到声明式直启，而不是 router
                        bool router = false;
                        for (const QJsonValue &av : res.value("running_args").toArray())
                            if (av.toString().contains(QStringLiteral("models-preset"))) { router = true; break; }
                        if (router) {
                            at->stop();
                            at->deleteLater();
                            assistModelArg = mid;
                            refreshModelList(false);
                            QMessageBox::information(&win, T("应用官方模型预设"), T("已切到官方模型预设（router），当前模型：%1").arg(mid));
                        } else if (!res.value("configured").toBool()) {
                            at->stop();
                            at->deleteLater();
                            refreshModelList(false);
                            QMessageBox::information(&win, T("应用官方模型预设"),
                                T("已恢复声明式默认配置（不是 router 预设）；当前启动参数来自 services.linghu.assistantArgs。"));
                        }
                    }
                });
                at->start(2000);
            });
            if (!multi) {
                QObject::connect(btn, &QPushButton::clicked, [=]() {
                    btn->setEnabled(false);
                    bar->setVisible(true);
                    bar->setValue(0);
                    status->setText(T("下载中…"));
                    const QString aria2 = aria2Bin();
                    auto *p = new QProcess(dlg);
                    auto *timer = new QTimer(dlg);
                    timer->setInterval(500);
                    QObject::connect(timer, &QTimer::timeout, [=]() {
                        if (!aria2.isEmpty()) return; // aria2 预分配文件大小，进度改由 stdout 的百分比更新
                        const qint64 got = QFileInfo(partPath).size();
                        const int pct = fsize > 0 ? int(qMin<qint64>(100, 100 * got / fsize)) : 0;
                        bar->setValue(pct);
                        status->setText(fsize > 0 ? T("下载中 %1%").arg(pct)
                                                  : T("下载中 %1 MB").arg(double(got) / 1e6, 0, 'f', 1));
                    });
                    timer->start();
                    if (!aria2.isEmpty()) {
                        QObject::connect(p, &QProcess::readyReadStandardOutput, [=]() {
                            static const QRegularExpression re(QStringLiteral("\\((\\d+)%\\)"));
                            const QString out = QString::fromUtf8(p->readAllStandardOutput());
                            auto it = re.globalMatch(out);
                            int pct = -1;
                            while (it.hasNext()) pct = it.next().captured(1).toInt();
                            if (pct >= 0) { bar->setValue(pct); status->setText(T("下载中 %1%").arg(pct)); }
                        });
                    }
                    QObject::connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), [=](int code, QProcess::ExitStatus st) {
                        timer->stop();
                        timer->deleteLater();
                        if (code == 0 && st == QProcess::NormalExit && (fsize <= 0 || QFileInfo(partPath).size() == fsize)) {
                            QFile::remove(finalPath);
                            if (QFile::rename(partPath, finalPath)) {
                                status->setText(T("已下载"));
                                btn->setText(T("已下载"));
                                bar->setValue(100);
                                bar->setVisible(false);
                                refreshModelList(true);
                                refreshState();  /* 重算「应用」按钮：下载成功后不必重开页面 */
                            } else {
                                status->setText(T("重命名失败"));
                                btn->setEnabled(true);
                            }
                        } else {
                            const QString e = QString::fromUtf8(p->readAllStandardError()).trimmed();
                            status->setText(T("下载失败：%1").arg(e.left(80)));
                            btn->setText(T("重试"));
                            btn->setEnabled(true);
                        }
                        p->deleteLater();
                    });
                    QObject::connect(p, &QProcess::errorOccurred, [=](QProcess::ProcessError) {
                        timer->stop();
                        status->setText(T("无法启动下载器"));
                        btn->setEnabled(true);
                        p->deleteLater();
                    });
                    if (!aria2.isEmpty()) {
                        p->start(aria2, QStringList{"-x", "16", "-s", "16", "-k", "1M", "-c",
                            "--auto-file-renaming=false", "--allow-overwrite=true",
                            "--file-allocation=none", "--console-log-level=warn",
                            "--summary-interval=1", "--dir", mdir,
                            "--out", QFileInfo(partPath).fileName(), url});
                    } else {
                        p->start(curlBin(), QStringList{"-sS", "-L", "--fail", "-C", "-", "-o", partPath, url});
                    }
                });
            }
            list->setItemWidget(item, w);
            item->setSizeHint(w->sizeHint());
            if (!autoDownloadModel.isEmpty() && m.value(QStringLiteral("id")).toString() == autoDownloadModel && !multi) {
                QTimer::singleShot(400, btn, [btn]() { btn->click(); });
            }
        }
        return dlg;
    };
    auto showModelManager = [&] {
        auto *dlg = new QDialog(&win);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->setWindowTitle(T("模型管理（官方模型下载）"));
        dlg->resize(860, 620);
        auto *dl = new QVBoxLayout(dlg);
        dl->setContentsMargins(0, 0, 0, 0);
        dl->addWidget(buildModelManagerBody(dlg));
        dlg->show();
    };

    // —— 本地模型页（schema 驱动的多模型配置器） ——
    localModelsPage = new LocalModelsPage(shareFile(QStringLiteral("models-catalog.json")), linghuModelsDir(), pageShell);
    localModelsPage->setOfficialWidget(buildModelManagerBody(localModelsPage));
    localModelsPage->onBack = [&] { if (navigateToRow) navigateToRow(6); };

    if (lmAutotest) {
        // 自测：模拟点「应用并重启服务…」→ 自动点确认框 → 轮询到「已就绪」后输出 PASS 并退出。
        QTimer::singleShot(1500, &win, [&]() {
            if (openLocalModels) openLocalModels();
            localModelsPage->setTabIndex(1);
            QPushButton *btn = nullptr;
            for (QPushButton *b : localModelsPage->findChildren<QPushButton *>()) {
                if (b->text().startsWith(QStringLiteral("应用并重启服务"))) { btn = b; break; }
            }
            fprintf(stderr, "lm-autotest: apply button=%s enabled=%d\n", btn ? "found" : "missing", btn ? int(btn->isEnabled()) : -1);
            if (btn && btn->isEnabled()) btn->click();
        });
        auto *autoTimer = new QTimer(&win);
        autoTimer->setInterval(400);
        QObject::connect(autoTimer, &QTimer::timeout, &win, [&]() {
            for (QWidget *w : QApplication::topLevelWidgets()) {
                auto *mb = qobject_cast<QMessageBox *>(w);
                if (!mb || !mb->isVisible()) continue;
                if (mb->icon() == QMessageBox::Question) {
                    if (auto *b = mb->button(QMessageBox::Yes)) { fprintf(stderr, "lm-autotest: confirm Yes\n"); b->click(); }
                } else {
                    fprintf(stderr, "lm-autotest: message: %s\n", qPrintable(mb->text()));
                    mb->accept();
                }
            }
            if (localModelsPage->statusText().startsWith(QStringLiteral("已就绪"))) {
                fprintf(stdout, "LM_AUTOTEST_PASS %s\n", qPrintable(localModelsPage->statusText()));
                fflush(stdout);
                QApplication::exit(0);
            }
        });
        autoTimer->start();
    }

    localModelsPage->onApply = [&](const QString &modelId, const QJsonObject &state) {
        const McCatalog cat = mcLoad(shareFile(QStringLiteral("models-catalog.json")));
        const McModel *m = cat.model(modelId);
        if (!m) { QMessageBox::warning(&win, T("本地模型"), T("找不到模型适配清单条目")); return; }
        const QStringList args = mcArgs(*m, state, linghuModelsDir()) + mcSamplingArgs(*m, state);
        const auto ans = QMessageBox::question(&win, T("应用并重启服务"),
            T("这会重启 llama.cpp 服务并中断当前会话。继续？"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ans != QMessageBox::Yes) return;
        const QJsonObject r = callDaemon("assistant.apply", QJsonObject{{"model", modelId}, {"args", QJsonArray::fromStringList(args)}});
        if (!r.value("ok").toBool()) {
            QMessageBox::warning(&win, T("本地模型"), T("应用失败：%1").arg(r.value("error").toString()));
            return;
        }
        localModelsPage->setStatusText(T("已发送重启请求，等待服务就绪…"));
        auto tries = std::make_shared<int>(0);
        auto busy = std::make_shared<bool>(false);
        auto *timer = new QTimer(&win);
        QObject::connect(timer, &QTimer::timeout, &win, [&, timer, tries, busy, args]() {
            if (++(*tries) > 45) {
                timer->stop(); timer->deleteLater();
                localModelsPage->setStatusText(T("等待服务就绪超时"));
                QMessageBox::warning(&win, T("本地模型"), T("等待服务就绪超时：重启命令已返回，但配置回读不一致或服务未就绪。"));
                return;
            }
            const QJsonObject g = callDaemon("assistant.get");
            const QJsonObject res = g.value("result").toObject();
            const QString active = res.value("active").toString();
            if (active != QStringLiteral("active")) {
                localModelsPage->setStatusText(T("服务状态：%1").arg(active.isEmpty() ? T("未知") : active));
                return;
            }
            QStringList run;
            for (const QJsonValue &v : res.value("running_args").toArray()) run << v.toString();
            if (run.isEmpty() || run.mid(1) != args) {
                localModelsPage->setStatusText(T("服务已启动，等待目标配置回读…"));
                return;
            }
            if (*busy) return;
            *busy = true;
            auto *p = new QProcess(&win);
            QObject::connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), &win, [&, timer, busy, p](int code, QProcess::ExitStatus) {
                const QString out = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
                p->deleteLater();
                *busy = false;
                if (code == 0 && out == QStringLiteral("200")) {
                    timer->stop(); timer->deleteLater();
                    localModelsPage->setStatusText(T("已就绪（配置回读一致）"));
                    QMessageBox::information(&win, T("本地模型"), T("模型已应用并就绪。"));
                }
            });
            QObject::connect(p, &QProcess::errorOccurred, &win, [busy, p](QProcess::ProcessError) { *busy = false; p->deleteLater(); });
            p->start(curlBin(), QStringList{"-sS", "-m", "2", "-o", "/dev/null", "-w", "%{http_code}", "http://127.0.0.1:8080/health"});
        });
        timer->start(2000);
    };
    {
        auto *lmScroll = new QScrollArea;
        lmScroll->setAccessibleName(T("本地模型"));
        lmScroll->setFrameShape(QFrame::NoFrame);
        lmScroll->setWidgetResizable(true);
        lmScroll->setWidget(localModelsPage);
        contentStack->addWidget(lmScroll);
        openLocalModels = [&]() {
            shellStack->setCurrentWidget(pageShell);
            { QSignalBlocker b(nav); nav->setCurrentRow(6); }
            contentStack->setCurrentWidget(lmScroll);
        };
        localModelsPage->setTabIndex(lmTab);
        if (lmTab >= 0) openLocalModels();
    }

    auto assistRefreshStatus = [&] {
        setAssistState(0, QString());
        auto *p = new QProcess(&win);
        QStringList args{"-sS", "-m", "3", "-o", "/dev/null", "-w", "%{http_code}", "http://127.0.0.1:8080/health"};
        QObject::connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), [&, p](int code, QProcess::ExitStatus) {
            const QString out = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
            p->deleteLater();
            if (code == 0 && out == QStringLiteral("200")) { setAssistState(1, QString()); refreshModelList(false); refreshCtxLimit(); }
            else setAssistState(2, T("llama-server 未运行或模型未下载"));
        });
        QObject::connect(p, &QProcess::errorOccurred, [&, p](QProcess::ProcessError) {
            p->deleteLater();
            setAssistState(2, T("找不到 curl 或无法启动"));
        });
        p->start(assistantBase(), args);
    };

    QObject::connect(assistSend, &QPushButton::clicked, sendAssistant);
    QObject::connect(assistStopBtn, &QPushButton::clicked, [&] {
        assistStopRequested = true;
        if (assistActiveProc) assistActiveProc->kill();
    });
    assistInputEdit->onSubmit = sendAssistant;
    QObject::connect(assistInputEdit, &QPlainTextEdit::textChanged, [&] {
        updateSendEnabled();
        adjustInputHeight();
    });
    QObject::connect(assistRecheck, &QPushButton::clicked, assistRefreshStatus);
    QObject::connect(assistCopyBtn, &QPushButton::clicked, [&] {
        if (!lastAssistReply.isEmpty()) QGuiApplication::clipboard()->setText(lastAssistReply);
    });
    QObject::connect(assistClear, &QPushButton::clicked, [&] { newSession(); updateWelcome(); });
    std::function<void(const QString &)> assistImportFromPath;
    auto openSessionManager = [&]() {
        QEventLoop loop;
        QWidget *dlg = new QWidget(&win);
        dlg->setObjectName(QStringLiteral("sessionPanel"));
        dlg->setStyleSheet(QStringLiteral("QWidget#sessionPanel { background: %1; border: 1px solid %2; }").arg(Tok::qs(Tok::Bg1), Tok::qs(Tok::BorderSubtle)));
        const QPoint base = assistScroll->viewport()->mapTo(&win, QPoint(0, 0));
        const int hostW = assistScroll->viewport()->width();
        const int panelW = hostW <= 420 ? hostW : qMin(660, hostW - 48);
        const QRect target(base.x(), base.y(), panelW, assistScroll->viewport()->height());
        dlg->setGeometry(target.translated(-panelW, 0));
        dlg->raise();
        dlg->show();
        auto *anim = new QPropertyAnimation(dlg, "geometry", &win);
        anim->setDuration(200);
        anim->setEasingCurve(QEasingCurve::OutCubic);
        anim->setStartValue(dlg->geometry());
        anim->setEndValue(target);
        QObject::connect(anim, &QPropertyAnimation::finished, &win, [anim]() { anim->deleteLater(); });
        anim->start();
        auto *hostAnim = new QVariantAnimation(&win);
        hostAnim->setStartValue(0);
        hostAnim->setEndValue(panelW);
        hostAnim->setDuration(200);
        hostAnim->setEasingCurve(QEasingCurve::OutCubic);
        QObject::connect(hostAnim, &QVariantAnimation::valueChanged, &win, [assistHost](const QVariant &v) { assistHost->setSlide(v.toInt()); });
        QObject::connect(hostAnim, &QVariantAnimation::finished, &win, [hostAnim]() { hostAnim->deleteLater(); });
        hostAnim->start();
        auto closing = std::make_shared<bool>(false);
        auto closePanel = [&, dlg, panelW, target]() {
            if (*closing) return;
            *closing = true;
            auto *ha = new QVariantAnimation(&win);
            ha->setStartValue(panelW);
            ha->setEndValue(0);
            ha->setDuration(200);
            ha->setEasingCurve(QEasingCurve::OutCubic);
            QObject::connect(ha, &QVariantAnimation::valueChanged, &win, [assistHost](const QVariant &v) { assistHost->setSlide(v.toInt()); });
            QObject::connect(ha, &QVariantAnimation::finished, &win, [ha]() { ha->deleteLater(); });
            auto *pa = new QPropertyAnimation(dlg, "geometry", &win);
            pa->setDuration(200);
            pa->setEasingCurve(QEasingCurve::OutCubic);
            pa->setStartValue(dlg->geometry());
            pa->setEndValue(target.translated(-panelW, 0));
            QObject::connect(pa, &QPropertyAnimation::finished, &win, [dlg]() { dlg->hide(); dlg->deleteLater(); });
            QObject::connect(pa, &QPropertyAnimation::finished, &win, [pa]() { pa->deleteLater(); });
            pa->start();
            ha->start();
            QTimer::singleShot(220, &win, [&loop]() { loop.quit(); });
        };
        auto *mv = new QVBoxLayout(dlg);
        mv->setContentsMargins(16, 14, 16, 14);
        mv->setSpacing(10);
        auto *topRow = new QHBoxLayout;
        auto *backBtn = new QPushButton(T("返回对话"));
        backBtn->setAutoDefault(false);
        topRow->addWidget(backBtn);
        auto *ttl = new QLabel(T("会话管理"));
        QFont tf = ttl->font(); tf.setBold(true); ttl->setFont(tf);
        topRow->addWidget(ttl);
        topRow->addStretch(1);
        auto *importBtn = new QPushButton(T("导入"));
        importBtn->setAutoDefault(false);
        topRow->addWidget(importBtn);
        mv->addLayout(topRow);
        auto *tabRow = new QHBoxLayout;
        auto *recentBtn = new QPushButton(T("最近"));
        auto *archivedBtn = new QPushButton(T("已归档"));
        recentBtn->setCheckable(true); archivedBtn->setCheckable(true); recentBtn->setChecked(true);
        recentBtn->setAutoDefault(false); archivedBtn->setAutoDefault(false);
        tabRow->addWidget(recentBtn); tabRow->addWidget(archivedBtn); tabRow->addStretch(1);
        mv->addLayout(tabRow);
        auto *list = new QListWidget;
        list->setSelectionMode(QAbstractItemView::NoSelection);
        mv->addWidget(list, 1);
        auto *hint = new QLabel(T("点击标题切换会话；归档不是删除（按住 Shift 点「归档」或已归档页的「恢复」可删会话）。"));
        hint->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::TextMuted)));
        mv->addWidget(hint);
        bool showArchived = false;
        std::function<void()> reload;
        reload = [&]() {
            list->clear();
            QDir dir(assistantSessionsDir());
            const QStringList files = dir.entryList(QStringList{QStringLiteral("*.json")}, QDir::Files, QDir::Time);
            for (const QString &fn : files) {
                const QString id = fn.left(fn.length() - 5);
                QFile f(dir.absoluteFilePath(fn));
                if (!f.open(QIODevice::ReadOnly)) continue;
                const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
                const bool archived = o.value(QStringLiteral("archived")).toBool(false);
                if (archived != showArchived) continue;
                const QJsonArray h = o.value(QStringLiteral("history")).toArray();
                QString title = o.value(QStringLiteral("title")).toString();
                if (title.isEmpty()) title = assistantSessionTitle(h);
                const bool manual = o.value(QStringLiteral("titleMode")).toString() != QStringLiteral("auto");
                int turns = 0;
                for (const QJsonValue &hv : h) {
                    const QJsonObject ho = hv.toObject();
                    if (ho.value(QStringLiteral("role")).toString() == QStringLiteral("assistant") && !ho.contains(QStringLiteral("tool_calls"))) ++turns;
                }
                auto *item = new QListWidgetItem(list);
                auto *w = new QWidget;
                auto *hl = new QHBoxLayout(w);
                hl->setContentsMargins(6, 4, 6, 4);
                hl->setSpacing(8);
                const bool narrowRow = panelW < 560;
                auto *tb = new QPushButton((id == assistSessionId ? T("当前") + QStringLiteral(" · ") : QString()) + title);
                tb->setFlat(true); tb->setAutoDefault(false);
                tb->setStyleSheet(QStringLiteral("text-align: left; border: none; background: transparent; color: %1; font-weight: 600;").arg(Tok::qs(Tok::TextPrimary)));
                auto *meta = new QLabel(QStringLiteral("%1 %2 · %3").arg(turns).arg(T("轮")).arg(manual ? T("手动标题") : T("自动标题")));
                meta->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::TextMuted)));
                if (narrowRow) {
                    auto *nl = new QVBoxLayout;
                    nl->setSpacing(2);
                    nl->addWidget(tb);
                    nl->addWidget(meta);
                    hl->addLayout(nl, 1);
                } else {
                    hl->addWidget(tb, 1);
                    hl->addWidget(meta);
                }
                if (!archived) {
                    auto *rb = new QPushButton(T("重命名"));
                    auto *eb = new QPushButton(T("导出"));
                    auto *ab = new QPushButton(T("归档"));
                    for (QPushButton *b : {rb, eb, ab}) b->setAutoDefault(false);
                    QObject::connect(rb, &QPushButton::clicked, [&, id, title]() {
                        bool ok = false;
                        const QString nt = QInputDialog::getText(dlg, T("重命名"), T("会话标题"), QLineEdit::Normal, title, &ok).trimmed().left(80);
                        if (!ok || nt.isEmpty()) return;
                        QFile f(assistantSessionsDir() + QLatin1Char('/') + id + QStringLiteral(".json"));
                        if (!f.open(QIODevice::ReadOnly)) return;
                        QJsonObject so = QJsonDocument::fromJson(f.readAll()).object();
                        f.close();
                        so.insert(QStringLiteral("title"), nt);
                        so.insert(QStringLiteral("titleMode"), QStringLiteral("manual"));
                        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) { f.write(QJsonDocument(so).toJson(QJsonDocument::Compact)); f.close(); }
                        if (id == assistSessionId) { assistSessionTitleText = nt; assistTitleManual = true; refreshSessionCombo(); }
                        reload();
                    });
                    QObject::connect(eb, &QPushButton::clicked, [&, id]() {
                        QFile f(assistantSessionsDir() + QLatin1Char('/') + id + QStringLiteral(".json"));
                        if (!f.open(QIODevice::ReadOnly)) return;
                        const QJsonObject so = QJsonDocument::fromJson(f.readAll()).object();
                        const QJsonArray h = so.value(QStringLiteral("history")).toArray();
                        QJsonArray msgs;
                        QString pendingQ;
                        for (const QJsonValue &hv : h) {
                            const QJsonObject ho = hv.toObject();
                            const QString role = ho.value(QStringLiteral("role")).toString();
                            if (role == QStringLiteral("user")) pendingQ = ho.value(QStringLiteral("content")).toString();
                            else if (role == QStringLiteral("assistant") && !ho.contains(QStringLiteral("tool_calls"))) {
                                const QString c = ho.value(QStringLiteral("content")).toString();
                                if (!pendingQ.isEmpty() || !c.isEmpty()) { msgs.append(QJsonArray{pendingQ, c}); pendingQ.clear(); }
                            }
                        }
                        QJsonObject out{{QStringLiteral("kind"), QStringLiteral("linghu-session")}, {QStringLiteral("version"), 1},
                                        {QStringLiteral("title"), so.value(QStringLiteral("title")).toString()},
                                        {QStringLiteral("titleMode"), so.value(QStringLiteral("titleMode")).toString()},
                                        {QStringLiteral("messages"), msgs}};
                        bool compressed = false;
                        for (const QJsonValue &hv : h) {
                            const QJsonObject ho = hv.toObject();
                            if (ho.value(QStringLiteral("role")).toString() == QStringLiteral("user") &&
                                ho.value(QStringLiteral("content")).toString().startsWith(T("[此前对话摘要] "))) compressed = true;
                        }
                        QString risk = T("导出将包含标题和 %1 组问答文本（纯文本），不含统计、工具、配置。\n文件可能含私人信息，请保存到可信位置。").arg(msgs.size());
                        if (compressed) risk += QStringLiteral("\n") + T("历史已压缩：只能导出现存内容。");
                        if (QMessageBox::question(dlg, T("导出会话"), risk, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
                        const QString path = QFileDialog::getSaveFileName(dlg, T("导出会话"), QDir::homePath() + QStringLiteral("/linghu-session.json"), T("JSON 文件 (*.json)"));
                        if (path.isEmpty()) return;
                        QSaveFile sf(path);
                        if (!sf.open(QIODevice::WriteOnly) || sf.write(QJsonDocument(out).toJson(QJsonDocument::Indented)) < 0 || !sf.commit())
                            QMessageBox::warning(dlg, T("会话管理"), T("导出失败：%1").arg(sf.errorString()));
                    });
                    QObject::connect(ab, &QPushButton::clicked, [&, id, title]() {
                        // 按住 Shift 点「归档」= 删除这个会话（先弹确认框）
                        if (QGuiApplication::keyboardModifiers() & Qt::ShiftModifier) {
                            if (QMessageBox::question(dlg, T("删除会话"),
                                    T("删除会话「%1」？此操作不可撤销。").arg(title),
                                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
                            if (id == assistSessionId) newSession();
                            QFile::remove(assistantSessionsDir() + QLatin1Char('/') + id + QStringLiteral(".json"));
                            reload();
                            return;
                        }
                        // 先保存并切到新会话（newSession 内 saveSession 会重写当前会话文件），
                        // 再给要归档的那份原子打上 archived —— 旧顺序 newSession 会把 archived 顶掉
                        if (id == assistSessionId) newSession();
                        QFile f(assistantSessionsDir() + QLatin1Char('/') + id + QStringLiteral(".json"));
                        if (!f.open(QIODevice::ReadOnly)) return;
                        QJsonObject so = QJsonDocument::fromJson(f.readAll()).object();
                        f.close();
                        so.insert(QStringLiteral("archived"), true);
                        QSaveFile sf(assistantSessionsDir() + QLatin1Char('/') + id + QStringLiteral(".json"));
                        if (sf.open(QIODevice::WriteOnly) && sf.write(QJsonDocument(so).toJson(QJsonDocument::Compact)) >= 0)
                            sf.commit();
                        reload();
                    });
                    if (narrowRow) {
                        auto *mb = new QPushButton(T("管理"));
                        mb->setAutoDefault(false);
                        mb->setAccessibleName(T("管理会话"));
                        hl->addWidget(mb);
                        QObject::connect(mb, &QPushButton::clicked, [&, id, title, rb, eb, ab, dlg]() {
                            QDialog md(dlg);
                            md.setWindowTitle(T("管理会话"));
                            auto *mv2 = new QVBoxLayout(&md);
                            mv2->setContentsMargins(20, 16, 20, 16);
                            mv2->setSpacing(10);
                            auto *tl = new QLabel(title);
                            tl->setWordWrap(true);
                            mv2->addWidget(tl);
                            auto *bRename = new QPushButton(T("重命名"));
                            auto *bExport = new QPushButton(T("导出"));
                            auto *bArchive = new QPushButton(T("归档"));
                            auto *bBack = new QPushButton(T("返回"));
                            for (QPushButton *b : {bRename, bExport, bArchive, bBack}) { b->setAutoDefault(false); mv2->addWidget(b); }
                            int act = 0;
                            QObject::connect(bRename, &QPushButton::clicked, [&]() { act = 1; md.accept(); });
                            QObject::connect(bExport, &QPushButton::clicked, [&]() { act = 2; md.accept(); });
                            QObject::connect(bArchive, &QPushButton::clicked, [&]() { act = 3; md.accept(); });
                            QObject::connect(bBack, &QPushButton::clicked, &md, &QDialog::reject);
                            md.exec();
                            if (act == 1) rb->click();
                            else if (act == 2) eb->click();
                            else if (act == 3) ab->click();
                        });
                    } else {
                        hl->addWidget(rb);
                        hl->addWidget(eb);
                        hl->addWidget(ab);
                    }
                } else {
                    auto *restoreBtn = new QPushButton(T("恢复"));
                    restoreBtn->setAutoDefault(false);
                    hl->addWidget(restoreBtn);
                    QObject::connect(restoreBtn, &QPushButton::clicked, [&, id, title]() {
                        // 按住 Shift 点「恢复」= 删除这个已归档会话（先弹确认框，不单独放删除按钮）
                        if (QGuiApplication::keyboardModifiers() & Qt::ShiftModifier) {
                            if (QMessageBox::question(dlg, T("删除会话"),
                                    T("删除会话「%1」？此操作不可撤销。").arg(title),
                                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
                            QFile::remove(assistantSessionsDir() + QLatin1Char('/') + id + QStringLiteral(".json"));
                            reload();
                            return;
                        }
                        QFile f(assistantSessionsDir() + QLatin1Char('/') + id + QStringLiteral(".json"));
                        if (!f.open(QIODevice::ReadOnly)) return;
                        QJsonObject so = QJsonDocument::fromJson(f.readAll()).object();
                        f.close();
                        so.insert(QStringLiteral("archived"), false);
                        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) { f.write(QJsonDocument(so).toJson(QJsonDocument::Compact)); f.close(); }
                        reload();
                    });
                }
                QObject::connect(tb, &QPushButton::clicked, [&, id, archived]() {
                    if (archived) return;
                    if (id != assistSessionId) switchSession(id);
                    updateWelcome();
                    closePanel();
                });
                list->addItem(item);
                item->setSizeHint(w->sizeHint());
                list->setItemWidget(item, w);
            }
        };
        reload();
        QObject::connect(recentBtn, &QPushButton::clicked, [&]() { showArchived = false; recentBtn->setChecked(true); archivedBtn->setChecked(false); reload(); });
        QObject::connect(archivedBtn, &QPushButton::clicked, [&]() { showArchived = true; archivedBtn->setChecked(true); recentBtn->setChecked(false); reload(); });
        QObject::connect(backBtn, &QPushButton::clicked, [&]() { closePanel(); });
        auto importFromPath = [&](const QString &path) {
            if (path.isEmpty()) return;
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) { QMessageBox::warning(dlg, T("会话管理"), T("导入失败：%1").arg(f.errorString())); return; }
            if (f.size() > 1024 * 1024) { QMessageBox::warning(dlg, T("会话管理"), T("导入失败：%1").arg(T("文件超过 1 MiB"))); return; }
            QJsonParseError pe;
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
            if (pe.error != QJsonParseError::NoError || !doc.isObject()) { QMessageBox::warning(dlg, T("会话管理"), T("导入失败：%1").arg(T("不是合法 JSON"))); return; }
            const QJsonObject o = doc.object();
            if (o.value(QStringLiteral("kind")).toString() != QStringLiteral("linghu-session") || o.value(QStringLiteral("version")).toInt() != 1) {
                QMessageBox::warning(dlg, T("会话管理"), T("导入失败：%1").arg(T("格式或版本不支持")));
                return;
            }
            const QJsonArray msgs = o.value(QStringLiteral("messages")).toArray();
            if (msgs.size() > 1000) { QMessageBox::warning(dlg, T("会话管理"), T("导入失败：%1").arg(T("格式或版本不支持"))); return; }
            QJsonArray h;
            int pairs = 0;
            for (const QJsonValue &mvv : msgs) {
                const QJsonArray pair = mvv.toArray();
                if (pair.size() < 2) continue;
                h.append(QJsonObject{{QStringLiteral("role"), QStringLiteral("user")}, {QStringLiteral("content"), pair.at(0).toString()}});
                h.append(QJsonObject{{QStringLiteral("role"), QStringLiteral("assistant")}, {QStringLiteral("content"), pair.at(1).toString()}});
                ++pairs;
            }
            QString title = o.value(QStringLiteral("title")).toString().trimmed().left(80);
            if (title.isEmpty()) title = T("导入会话");
            const QString preview = T("将导入：%1\n标题：%2\n问答组：%3\n仅导入标题与问答文本，不含统计、工具与设置。")
                .arg(QFileInfo(path).fileName(), title).arg(pairs) + QStringLiteral("\n\n") + T("确认导入为副本？");
            if (QMessageBox::question(dlg, T("导入会话"), preview, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
            const QString id = QString::number(QDateTime::currentMSecsSinceEpoch());
            QJsonObject no{{QStringLiteral("version"), 1}, {QStringLiteral("history"), h}, {QStringLiteral("model"), QString()},
                           {QStringLiteral("role"), T("自由对话")}, {QStringLiteral("title"), title},
                           {QStringLiteral("titleMode"), o.value(QStringLiteral("titleMode")).toString() == QStringLiteral("auto") ? QStringLiteral("auto") : QStringLiteral("manual")},
                           {QStringLiteral("archived"), false}};
            QSaveFile nf(assistantSessionsDir() + QLatin1Char('/') + id + QStringLiteral(".json"));
            if (!nf.open(QIODevice::WriteOnly)) { QMessageBox::warning(dlg, T("会话管理"), T("导入失败：%1").arg(nf.errorString())); return; }
            const QByteArray bytes = QJsonDocument(no).toJson(QJsonDocument::Compact);
            if (nf.write(bytes) != bytes.size() || !nf.commit()) { QMessageBox::warning(dlg, T("会话管理"), T("导入失败：%1").arg(nf.errorString())); return; }
            QMessageBox::information(dlg, T("会话管理"), T("已导入副本。"));
            reload();
        };
        assistImportFromPath = importFromPath;
        QObject::connect(importBtn, &QPushButton::clicked, [&]() {
            const QString path = QFileDialog::getOpenFileName(dlg, T("导入会话"), QDir::homePath(), T("JSON 文件 (*.json)"));
            if (!path.isEmpty()) importFromPath(path);
        });
        loop.exec();
        assistImportFromPath = nullptr;
    };
    QObject::connect(assistSessionBtn, &QPushButton::clicked, [&]() { openSessionManager(); });
    QObject::connect(assistMode, &QComboBox::currentTextChanged, [&](const QString &) { updateWelcome(); });
    QObject::connect(assistLatestBtn, &QPushButton::clicked, [&] {
        assistChatScroll->verticalScrollBar()->setValue(assistChatScroll->verticalScrollBar()->maximum());
    });
    auto refreshLatestBtn = [&] {
        QScrollBar *sb = assistChatScroll->verticalScrollBar();
        const bool away = sb->maximum() > 0 && (sb->maximum() - sb->value()) > qMax(16, assistInputEdit->fontMetrics().lineSpacing());
        assistLatestBtn->setVisible(away);
    };
    QObject::connect(assistChatScroll->verticalScrollBar(), &QScrollBar::valueChanged, [&](int) { refreshLatestBtn(); });
    QObject::connect(assistChatScroll->verticalScrollBar(), &QScrollBar::rangeChanged, [&](int, int) { refreshLatestBtn(); });
    assistChatScroll->onResize = [&] {
        const int w = chatMaxTextWidth();
        for (ChatMessageRow *r : assistRows) if (r) r->setMaxTextWidth(w);
        adjustInputHeight();
    };
    QObject::connect(welcomeTodo, &QPushButton::clicked, [&] {
        if (!assistInputEdit->toPlainText().trimmed().isEmpty()) return;
        assistInputEdit->setPlainText(T("请把下面的笔记整理成待办，分别列出负责人和期限：\n"));
        assistInputEdit->moveCursor(QTextCursor::End);
        assistInputEdit->setFocus();
    });
    QObject::connect(welcomeErr, &QPushButton::clicked, [&] {
        if (!assistInputEdit->toPlainText().trimmed().isEmpty()) return;
        assistInputEdit->setPlainText(T("请解释下面的报错，并告诉我第一步该检查什么：\n"));
        assistInputEdit->moveCursor(QTextCursor::End);
        assistInputEdit->setFocus();
    });
    onAssistShow = [&] { refreshUserAvatar(); };
    assistModelManage->setVisible(true);
    QObject::connect(assistModelManage, &QPushButton::clicked, [&] { if (openLocalModels) openLocalModels(); });
    if (modelManagerFlag || !autoDownloadModel.isEmpty())
        QTimer::singleShot(2000, &win, [&] { if (openLocalModels) openLocalModels(); });
    loadSession();
    updateWelcome();
    adjustInputHeight();
    QTimer::singleShot(1200, &win, assistRefreshStatus);
    if (sessionManagerFlag) {
        QTimer::singleShot(2500, &win, [&]() { openSessionManager(); });
    }
    if (statsDetailFlag) {
        QTimer::singleShot(2500, &win, [&]() { if (assistStatsBtn->isEnabled()) assistStatsBtn->click(); });
    }
    if (hostlinkDialogFlag) {
        QTimer::singleShot(2500, &win, [&]() { showHostlinkDialog(); });
    }
    if (!importSessionPath.isEmpty()) {
        if (!sessionManagerFlag) QTimer::singleShot(2500, &win, [&]() { openSessionManager(); });
        QTimer::singleShot(4000, &win, [&]() { if (assistImportFromPath) assistImportFromPath(importSessionPath); });
    }
    if (!assistAsk.isEmpty()) {
        QTimer::singleShot(4000, &win, [&] {
            if (assistState != 1) return;
            assistInputEdit->setPlainText(assistAsk);
            sendAssistant();
        });
    }

    for (int i = 0; i < stack->count(); ++i) {
        auto *layout = stack->widget(i)->layout();
        layout->setContentsMargins(32, 24, 32, 24);
        layout->setSpacing(16);
    }
    // ================= 数据刷新 =================
    auto refreshDeps = [&] {
        QJsonObject si = callDaemon("sysinfo.get");
        QString sysHost = QStringLiteral("?"), sysOs = QStringLiteral("?"), sysKernel = QStringLiteral("?");
        QString sysArch = QStringLiteral("?"), sysVendor = QStringLiteral("?"), sysProduct = QStringLiteral("?");
        QString sysCpu = QStringLiteral("?");
        int sysCores = 0;
        double sysMemGb = 0;
        if (si.value("ok").toBool()) {
            const QJsonObject s = si.value("result").toObject();
            sysHost = s.value("hostname").toString();
            sysOs = s.value("os").toString();
            sysKernel = s.value("kernel").toString();
            sysArch = s.value("arch").toString();
            sysVendor = s.value("vendor").toString();
            sysProduct = s.value("product").toString();
            sysCpu = s.value("cpu").toString();
            sysCores = s.value("cores").toInt();
            sysMemGb = s.value("mem_total_kb").toDouble() / (1024.0 * 1024.0);
            const QString keyStyle = QStringLiteral("padding-right: 18px; color: %1;").arg(Tok::qs(Tok::TextMuted));
            auto kvRow = [&](const QString &k, const QString &v) {
                return QStringLiteral("<tr><td style=\"") + keyStyle + QStringLiteral("\">") + k.toHtmlEscaped()
                     + QStringLiteral("</td><td>") + v.toHtmlEscaped() + QStringLiteral("</td></tr>");
            };
            sysinfoLabel->setTextFormat(Qt::RichText);
            sysinfoLabel->setText(QStringLiteral("<table cellspacing=\"0\" cellpadding=\"2\">")
                + kvRow(T("主机名"), sysHost)
                + kvRow(T("系统"), sysOs)
                + kvRow(T("内核"), sysKernel + QStringLiteral("（") + sysArch + QStringLiteral("）"))
                + kvRow(T("设备"), sysVendor + QStringLiteral(" ") + sysProduct)
                + kvRow(QStringLiteral("CPU"), sysCpu + QStringLiteral("（") + QString::number(sysCores) + T(" 个逻辑处理器）"))
                + kvRow(T("内存"), QString::number(sysMemGb, 'f', 1) + QStringLiteral(" GiB"))
                + QStringLiteral("</table>"));
        } else {
            sysinfoLabel->setTextFormat(Qt::PlainText);
            sysinfoLabel->setText(T("系统信息读取失败：") + si.value("error").toString());
        }
        QJsonObject r = callDaemon("deps.get");
        depsList->clear();
        QStringList missing;
        int depMissingCount = 0;
        if (!r.value("ok").toBool()) {
            depsList->addItem(T("deps.get 失败：") + r.value("error").toString());
        } else {
            const QJsonArray deps = r.value("result").toObject().value("deps").toArray();
            QStringList depMissingRows, depOkRows;
            for (const QJsonValue &v : deps) {
                const QJsonObject d = v.toObject();
                const bool depOk = d.value("satisfied").toBool();
                const QString row = QString("%1 %2 — %3")
                    .arg(depOk ? "OK     " : "MISSING")
                    .arg(d.value("id").toString())
                    .arg(d.value("detail").toString());
                if (depOk) depOkRows << row; else { depMissingRows << row; depMissingCount++; }
                if (!depOk) {
                    const QString id = d.value("id").toString();
                    missing << T("### 缺失项：%1\n- id：`%1`\n- kind：`%2`\n- 影响功能：`%3`\n- 要求：%4\n- 说明：%5\n- NixOS 修复建议：%6\n")
                        .arg(id)
                        .arg(d.value("kind").toString())
                        .arg(d.value("features").toString())
                        .arg(d.value("required").toBool() ? T("必需") : T("可选"))
                        .arg(d.value("detail").toString())
                        .arg(depFixHint(id));
                }
            }
            depsList->addItems(depMissingRows);
            depsList->addItems(depOkRows);
        }
        QJsonObject sr = callDaemon("sunshine.get");
        if (sr.value("ok").toBool() && !sr.value("result").toObject().value("installed").toBool())
            missing << T("### 缺失项：sunshine\n- id：`sunshine`\n- kind：`binary`\n- 影响功能：`vdisplay`（虚拟投屏）\n- 要求：可选\n- 说明：虚拟投屏需要 Sunshine 服务端\n- NixOS 修复建议：`environment.systemPackages = [ pkgs.sunshine ];`（本仓模块：`kix.linghud.sunshine = true;`）\n");
        const bool hasMissing = !missing.isEmpty();
        depsSummary->setText(hasMissing
            ? T("依赖：缺 %1 项（已置顶显示）").arg(depMissingCount)
            : T("依赖：全部满足"));
        const int depRowH = depsList->fontMetrics().lineSpacing() * 2 + 12;
        depsList->setFixedHeight(qBound(56, qMax(1, depsList->count()) * depRowH + 8, 560));
        promptTitle->setVisible(hasMissing);
        promptHint->setVisible(hasMissing);
        promptEdit->setVisible(hasMissing);
        copyPromptBtn->setVisible(hasMissing);
        if (hasMissing) {
            QStringList p;
            p << T("# 任务：为「玲狐（Linglong Host）」补齐缺失依赖")
              << QString()
              << T("## 1. 系统信息")
              << T("- 主机名：%1").arg(sysHost)
              << T("- 系统：%1").arg(sysOs)
              << T("- 内核：%1（%2）").arg(sysKernel).arg(sysArch)
              << T("- 设备：%1 %2").arg(sysVendor).arg(sysProduct)
              << T("- CPU：%1（%2 核）").arg(sysCpu).arg(sysCores)
              << T("- 内存：%1 GiB").arg(sysMemGb, 0, 'f', 1)
              << QStringLiteral("- linghud：v0.2 · socket `%1`").arg(socketPath())
              << QString()
              << T("## 2. 缺失项（由检测结果自动生成，逐项处理）")
              << QString()
              << missing.join(QStringLiteral("\n"))
              << T("## 3. 目标与验收")
              << T("- 补齐以上全部缺失项后，`llctl deps.get` 所有项 satisfied=true；虚拟投屏另需 `llctl sunshine.get` installed=true。")
              << T("- 只修改与以上缺失项相关的配置，不动其它设置，不静默跳过任何一项。")
              << T("- 逐项输出：原因 → 可执行的 NixOS 配置片段（或命令）→ 如何验证该项。");
            promptEdit->setPlainText(p.join(QStringLiteral("\n")));
        }
    };

    auto setGroupChecked = [](QButtonGroup *g, QAbstractButton *b, bool on) {
        g->setExclusive(false);
        b->setChecked(on);
        g->setExclusive(true);
    };

    auto applyRefresh = [&](const QJsonObject &d) {
        const QJsonObject r = d.value("state.get").toObject();
        const bool online = r.value("ok").toBool();
        const QJsonObject res = r.value("result").toObject();
        const QJsonObject s = res.value("sensors").toObject();
        connection->setText(online ? QString() : T("无法读取主机性能：") + r.value("error").toString());
        for (auto *button : cardGroup->buttons()) button->setEnabled(online);
        for (auto *button : styleGroup->buttons()) button->setEnabled(online);
        auto load = [](LoadRing *ring, QJsonValue v) {
            const double pct = v.toDouble(-1);
            if (pct >= 0 && pct <= 100) ring->setValue(qRound(pct*10));
            else ring->reset();
        };
        load(cpuVal, s.value("cpu_usage_pct"));
        load(gpuVal, s.value("gpu_usage_pct"));
        powerVal(s.value("cpu_power_w"));
        tempVal(s.value("cpu_temp_c"));
        fanVal(s.value("fan_rpm"));

        const QString mode = res.value("mode").toString();
        const QString style = res.value("style").toString();
        lastStyle = style;
        smartPanel->setVisible(mode == "smart");
        expertPanel->setVisible(mode == "manual");
        if (mode == "manual" && !expertDirty) readProfile();
        setGroupChecked(cardGroup, bSmart, mode == "smart");
        setGroupChecked(cardGroup, bExpert, mode == "manual");
        setGroupChecked(cardGroup, bSystem, mode == "system");
        setGroupChecked(styleGroup, sPerf, style == "performance");
        setGroupChecked(styleGroup, sBatt, style == "battery");
        setGroupChecked(styleGroup, sQuiet, style == "quiet");
        const QJsonObject tdp = res.value("tdp").toObject();
        if (tdp.value("available").toBool())
            tdpLabel->setText(QString("TDP  STAPM %1 mW · Fast %2 mW · Slow %3 mW")
                .arg(tdp.value("stapm_mw").toInt()).arg(tdp.value("fast_mw").toInt()).arg(tdp.value("slow_mw").toInt()));
        else
            tdpLabel->setText(T("TDP  不可用"));
        {
            const QJsonObject pr = d.value("profiles.get").toObject();
            const QJsonObject prr = pr.value("result").toObject();
            auto fmt = [](const QString &name, const QString &src, const QJsonArray &a) -> QString {
                if (a.size() < 5) return name + QStringLiteral("：—");
                return T("%1（%2）：STAPM %3 W · Fast %4 W · Slow %5 W · 风扇 %6 · 温度上限 %7 ℃")
                    .arg(name, src).arg(a[0].toDouble() / 1000).arg(a[1].toDouble() / 1000).arg(a[2].toDouble() / 1000)
                    .arg(a[3].toInt() == 0 ? T("自动") : QString::number(a[3].toInt()) + QStringLiteral("%"))
                    .arg(a[4].toInt());
            };
            styleProfiles->setText(pr.value("ok").toBool()
                ? QStringList{fmt(T("高性能"), T("带电"), prr.value("perf").toArray()),
                              fmt(T("高性能"), T("离电"), prr.value("perf_dc").toArray()),
                              fmt(T("长续航"), T("带电"), prr.value("battery").toArray()),
                              fmt(T("长续航"), T("离电"), prr.value("battery_dc").toArray()),
                              fmt(T("低噪音"), T("带电"), prr.value("quiet").toArray()),
                              fmt(T("低噪音"), T("离电"), prr.value("quiet_dc").toArray())}.join(QStringLiteral("\n"))
                : T("无法读取智能模式 profile：") + pr.value("error").toString());
        }
        {
            const QJsonObject cr = d.value("calibrate.status").toObject();
            if (cr.value("ok").toBool()) {
                const QJsonObject crr = cr.value("result").toObject();
                const bool running = crr.value("running").toBool();
                const bool pending = crr.value("pending").toBool();
                const int steps = crr.value("steps").toInt();
                const QJsonObject pt = crr.value("pending_tdp").toObject();
                const QJsonArray res = crr.value("results").toArray();
                QStringList lines;
                for (const QJsonValue &v : res) {
                    const QJsonObject o = v.toObject();
                    lines << T("· %1 W：最高 %2 ℃ · 平均 %3 ℃ · 风扇 %4 RPM · 平均功耗 %5 W · 降温 %6→%7 ℃%8")
                        .arg(o.value("tdp_mw").toInt() / 1000)
                        .arg(o.value("max_temp_c").toDouble(), 0, 'f', 1)
                        .arg(o.value("avg_temp_c").toDouble(), 0, 'f', 1)
                        .arg(o.value("avg_fan_rpm").toDouble(), 0, 'f', 0)
                        .arg(o.value("avg_power_w").toDouble(), 0, 'f', 2)
                        .arg(o.value("cool_start_c").toDouble(), 0, 'f', 1)
                        .arg(o.value("cool_end_c").toDouble(), 0, 'f', 1)
                        .arg(o.value("cool_ok").toBool() ? QString() : T("（未降至稳定）"));
                }
                calResults->setText(lines.join(QStringLiteral("\n")));
                calBar->setVisible(running);
                calDoneWidget->setVisible(pending && !running);
                calBtn->setText(running ? T("取消校准") : T("开始校准"));
                if (running) {
                    calRunning = true;
                    calBar->setRange(0, qMax(1, steps));
                    calBar->setValue(qMin(steps, crr.value("step_index").toInt() + 1));
                    const QString phase = crr.value("phase").toString();
                    if (crr.value("paused").toBool()) {
                        calStatus->setText(T("校准已暂停：%1").arg(crr.value("pause_reason").toString()));
                    } else if (phase == "cool") {
                        calStatus->setText(T("降温中：%1 ℃（最低功耗 + 最大风扇，已 %2 秒）…")
                            .arg(crr.value("cool_temp_c").toDouble(), 0, 'f', 1)
                            .arg(crr.value("cool_elapsed_ms").toInt() / 1000));
                    } else {
                        calStatus->setText(T("校准中：第 %1 / %2 档（%3 W）…")
                            .arg(crr.value("step_index").toInt() + 1).arg(steps)
                            .arg(crr.value("current_tdp_mw").toInt() / 1000));
                    }
                } else if (pending) {
                    calRunning = false;
                    const QString srcName = crr.value("source").toString() == "dc" ? T("离电") : T("带电");
                    calStatus->setText(T("校准完成（%1）：新配置待确认（高性能 %2 W · 长续航 %3 W · 低噪音 %4 W）")
                        .arg(srcName)
                        .arg(pt.value("perf").toInt() / 1000).arg(pt.value("battery").toInt() / 1000).arg(pt.value("quiet").toInt() / 1000));
                } else if (calRunning) {
                    calRunning = false;
                    calStatus->setText(T("校准已完成"));
                }
            }
        }
        {
            const QJsonObject gr = d.value("gpu.get").toObject();
            if (gr.value("ok").toBool()) {
                const QJsonObject grr = gr.value("result").toObject();
                const QJsonArray profs = grr.value("profiles").toArray();
                const QJsonObject st = grr.value("state").toObject();
                const QJsonObject vf = grr.value("verify").toObject();
                const QString cur = grr.value("current_profile").toString();
                if (!gpuProfileInit && !cur.isEmpty()) {
                    const int idx = gpuIds.indexOf(cur);
                    if (idx >= 0) { QSignalBlocker b(gpuProf); gpuProf->setCurrentIndex(idx); }
                    gpuProfileInit = true;
                }
                const QString selId = gpuIds.value(gpuProf->currentIndex());
                QJsonObject sel;
                for (const QJsonValue &pv : profs) {
                    const QJsonObject o = pv.toObject();
                    if (o.value("id").toString() == selId) sel = o;
                }
                const QString vfErr = vf.value("error").toString();
                if (vf.value("running").toBool())
                    gpuVerifyLabel->setText(T("正在运行 GPU 负载验证（ffmpeg VAAPI，约 5 秒）…"));
                else if (vf.value("ok").toBool())
                    gpuVerifyLabel->setText(T("负载验证通过"));
                else if (!vfErr.isEmpty())
                    gpuVerifyLabel->setText(T("负载验证失败：") + vfErr);
                gpuActiveLabel->setText(T("正在生效：%1")
                    .arg(cur.isEmpty() ? T("系统模式（不施加 GPU 配置）") : cur));
                gpuStatus->setText(T("所选配置档「%1」：%2").arg(gpuProf->currentText(),
                         sel.value("custom").toBool() ? T("已保存自定义 GPU 配置") : T("未保存自定义 GPU 配置")));
                if (!gpuDirty) {
                    const int pl = sel.value("pl").toInt();
                    { QSignalBlocker b1(gpuAuto), b2(gpuHigh), b3(gpuLow);
                      gpuAuto->setChecked(pl == 0); gpuHigh->setChecked(pl == 1); gpuLow->setChecked(pl == 2); }
                    { QSignalBlocker b(gpuGtt); gpuGtt->setValue(qRound(sel.value("gtt_pages").toDouble() / 262144.0)); }
                    { QSignalBlocker b(gpuAutoApply); gpuAutoApply->setChecked(sel.value("auto_apply").toBool()); }
                }
                gpuAutoApply->setEnabled(sel.value("verified").toBool() || sel.value("auto_apply").toBool());
                const double vram = st.value("vram_total_bytes").toDouble() / 1073741824.0;
                const double gttb = st.value("gtt_total_bytes").toDouble() / 1073741824.0;
                gpuUma->setText(T("GPU 状态：性能级别 %1 · UMA 显存 %2 GiB（BIOS 分配，运行期只读）\nGTT 上限 %3 GiB（ttm.pages_limit %4 页）")
                    .arg(st.value("performance_level").toString())
                    .arg(vram, 0, 'f', 1).arg(gttb, 0, 'f', 1)
                    .arg(qint64(st.value("ttm_pages_limit").toDouble())));
            }
        }
        {
            auto fmt = [](QJsonValue v, const QString &unit, int prec) -> QString {
                return v.isDouble() ? QString::number(v.toDouble(), 'f', prec) + " " + unit : QStringLiteral("—");
            };
            auto freqText = [](QJsonValue v) -> QString {
                if (!v.isDouble()) return QStringLiteral("—");
                const double mhz = v.toDouble();
                return mhz >= 1000.0 ? QString::number(mhz / 1000.0, 'f', 2) + " GHz"
                                     : QString::number(mhz, 'f', 0) + " MHz";
            };
            auto pctText = [](QJsonValue v) -> QString {
                return v.isDouble() ? QString::number(v.toDouble(), 'f', 0) + "%" : QStringLiteral("—");
            };
            auto setPctBar = [](QProgressBar *bar, QJsonValue v) {
                if (!bar) return;
                const double pct = v.toDouble(-1);
                bar->setValue(pct >= 0 && pct <= 100 ? qRound(pct * 10.0) : 0);
            };
            // 温度为主值；副值 = 频率 + 利用率；条 = 利用率
            homeCpu.val->setText(fmt(s.value("cpu_temp_c"), "℃", 0));
            homeCpu.sub->setText(freqText(s.value("cpu_freq_mhz")) + "　" + pctText(s.value("cpu_usage_pct")));
            setPctBar(homeCpu.bar, s.value("cpu_usage_pct"));
            homeGpu.val->setText(fmt(s.value("gpu_temp_c"), "℃", 0));
            homeGpu.sub->setText(freqText(s.value("gpu_freq_mhz")) + "　" + pctText(s.value("gpu_usage_pct")));
            setPctBar(homeGpu.bar, s.value("gpu_usage_pct"));
            // 功耗分项：标注口径（CPU = RAPL 封装，GPU = amdgpu power1）；不相加
            homePwr.val->setText(online && s.value("cpu_power_w").isDouble()
                ? T("CPU 封装") + " " + fmt(s.value("cpu_power_w"), "W", 1) : QStringLiteral("—"));
            homePwr.sub->setText(online && s.value("gpu_power_w").isDouble()
                ? T("GPU") + " " + fmt(s.value("gpu_power_w"), "W", 1) : QStringLiteral("—"));
            homePwr.sub->setVisible(online && s.value("gpu_power_w").isDouble());
            const QJsonValue fanV = s.value("fan_rpm");
            homeFan.val->setText(fanV.isDouble() && fanV.toInt() >= 0 ? QString::number(fanV.toInt()) + " RPM" : QStringLiteral("—"));
            // 电气详情：读得到才显示（负的电池电流是合法读数，不当无效）
            {
                auto setElec = [](ElecRow &r, const QJsonValue &v, const QJsonValue &a) {
                    const bool hasV = v.isDouble(), hasA = a.isDouble();
                    r.name->setVisible(hasV || hasA);
                    r.volt->setVisible(hasV);
                    r.amp->setVisible(hasA);
                    r.volt->setText(hasV ? QString::number(v.toDouble(), 'f', 2) + " V" : QStringLiteral("—"));
                    r.amp->setText(hasA ? QString::number(a.toDouble(), 'f', 2) + " A" : QStringLiteral("—"));
                };
                setElec(elecGpu, s.value("gpu_voltage_v"), s.value("gpu_current_a"));
                setElec(elecCpu, s.value("cpu_voltage_v"), s.value("cpu_current_a"));
                setElec(elecBat, s.value("battery_voltage_v"), s.value("battery_current_a"));
                const bool any = s.value("gpu_voltage_v").isDouble() || s.value("gpu_current_a").isDouble()
                    || s.value("cpu_voltage_v").isDouble() || s.value("cpu_current_a").isDouble()
                    || s.value("battery_voltage_v").isDouble() || s.value("battery_current_a").isDouble();
                homeElecBtn->setVisible(online && any);
                if (!any) homeElecBtn->setChecked(false);
                homeElec->setVisible(online && any && homeElecBtn->isChecked());
            }
            {
                // 内存与 GTT 一条槽：底 = 总内存，青 = 已用，紫 = GTT 占用（同一分母 mem_total）
                const double memU = s.value("mem_used_bytes").toDouble(-1), memT = s.value("mem_total_bytes").toDouble(-1);
                const double gttU = s.value("gtt_used_bytes").toDouble(-1), gttT = s.value("gtt_total_bytes").toDouble(-1);
                const bool zramOn = s.value("zram_enabled").toBool();
                homeMemBar->setData(memU, memT, gttU, zramOn ? s.value("zram_mem_bytes").toDouble(-1) : -1);
                if (memU < 0 || memT <= 0) {
                    homeMemText->setText(T("暂无读数"));
                } else {
                    const QString gttText = (gttU >= 0 && gttT > 0)
                        ? T(" · GTT %1 / %2 GiB").arg(gttU / 1073741824.0, 0, 'f', 1).arg(gttT / 1073741824.0, 0, 'f', 1)
                        : QString();
                    homeMemText->setText(T("%1 / %2 GiB").arg(memU / 1073741824.0, 0, 'f', 1).arg(memT / 1073741824.0, 0, 'f', 1) + gttText);
                }
            }
            {
                // zram：槽总长 = disksize（逻辑容量），填充 = 压缩前原始数据量；实际物理占用/压缩比写文字
                auto capText = [](double v) -> QString {
                    if (v < 0) return QStringLiteral("—");
                    if (v == 0) return QStringLiteral("0.0 GiB");
                    if (v < 1048576.0) return QStringLiteral("<1 MiB");
                    if (v < 1073741824.0) return QString::number(qRound64(v / 1048576.0)) + " MiB";
                    return QString::number(v / 1073741824.0, 'f', 1) + " GiB";
                };
                const QJsonValue zEnV = s.value("zram_enabled");
                const bool zState = zEnV.isBool();
                const bool zOn = zEnV.toBool();
                const double zTotal = s.value("zram_total_bytes").toDouble(-1);
                const double zOrig = s.value("zram_orig_bytes").toDouble(-1);
                const double zCompr = s.value("zram_compr_bytes").toDouble(-1);
                const double zMem = s.value("zram_mem_bytes").toDouble(-1);
                const bool zOff = zState && (!zOn || (zOn && zTotal == 0 && !(zOrig > 0)));
                const bool zShow = online && zState && zOn && !zOff;
                homeZramOff->setVisible(online && (zOff || !zState));
                if (online) homeZramOff->setText(zState ? T("未启用 zram") : T("zram 状态未知"));
                homeZramRow->setVisible(zShow);
                homeZramDetail->setVisible(zShow);
                if (zShow) {
                    const bool hasBar = zTotal > 0 && zOrig >= 0;
                    homeZramBar->setVisible(hasBar);
                    homeZramBar->setValue(hasBar ? int(qBound(0.0, 1000.0 * zOrig / zTotal, 1000.0)) : 0);
                    homeZramText->setText(zTotal > 0 && zOrig >= 0
                        ? capText(zOrig) + " / " + capText(zTotal)
                        : (zOrig >= 0 ? T("原始") + " " + capText(zOrig) : QStringLiteral("—")));
                    const QString ratio = (zOrig > 0 && zCompr > 0)
                        ? QString::number(zOrig / zCompr, 'f', 1) + QStringLiteral("×") : QStringLiteral("—");
                    homeZramDetail->setText(T("实际占用") + " " + capText(zMem) + "　" + T("压缩比") + " " + ratio
                        + "　" + T("实际占用已计入系统内存统计"));
                }
            }
            const QString m = res.value("mode").toString();
            QString modeText;
            if (m == "smart") {
                const QString st = res.value("style").toString();
                modeText = T("智能 · ") + (st == "performance" ? T("高性能") : (st == "quiet" ? T("低噪音") : T("长续航")));
            } else if (m == "manual") modeText = T("专家 · 自定义配置");
            else modeText = T("系统 · 由系统管理");
            homeMode->setText(online ? modeText : QStringLiteral("—"));
            const bool ac = s.value("ac_online").toBool();
            const double pct = s.value("battery_pct").toDouble(-1);
            QString sup = QStringLiteral("—");
            if (online) {
                if (ac) {
                    QString st;
                    QFile bf(QStringLiteral("/sys/class/power_supply/BAT0/status"));
                    if (bf.open(QIODevice::ReadOnly)) st = QString::fromUtf8(bf.readAll()).trimmed();
                    sup = T("外接电源");
                    if (st == QLatin1String("Charging")) sup += T(" · 充电中");
                    else if (st == QLatin1String("Full")) sup += T(" · 已充满");
                } else sup = T("电池供电");
                if (pct >= 0) sup += T(" · 电池 %1%").arg(qRound(pct));
            }
            homeSupply->setText(sup);
            homeConn->setText(online ? T("服务已连接") : T("服务离线"));
        }
        if (!online) return;

        const QJsonObject hr = d.value("hotspot.get").toObject();
        const bool hActive = hr.value("result").toObject().value("active").toBool();
        wifiCurrent->setText(hr.value("ok").toBool()
            ? (hActive ? T("当前状态：热点已开启") : T("当前状态：热点未开启"))
            : T("当前状态：读取失败"));
        if (!wifiDirty && hr.value("ok").toBool()) {
            QSignalBlocker blk(wifiOn);
            wifiOn->setChecked(hActive);
        }
        const QJsonObject vr = d.value("vdisplay.get").toObject();
        if (vr.value("ok").toBool()) {
            const QJsonObject vd = vr.value("result").toObject();
            const bool vAct = vd.value("active").toBool();
            const bool vDes = vd.value("desired").toBool();
            const bool vAuto = vd.value("auto").toBool();
            const bool vOther = vd.value("other_enabled").toBool();
            {
                QSignalBlocker blk(vkmsOn);
                vkmsOn->setChecked(vDes);   // 开关表示用户期望状态
            }
            if (vAct && vAuto) {
                vdState->setText(T("● 已自动开启"));
                vdState->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Cyan)));
            } else if (vAct && vDes) {
                vdState->setText(T("● 已开启"));
                vdState->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Success)));
            } else if (vAct && !vDes) {
                vdState->setText(T("● 仍在运行"));
                vdState->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Warning)));
            } else if (!vAct && vDes) {
                vdState->setText(T("正在开启…"));
                vdState->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Cyan)));
            } else {
                vdState->setText(T("○ 已关闭"));
                vdState->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::TextSecondary)));
            }
            const bool autoNote = vAct && vAuto && !vDes;
            vdAutoNote->setVisible(autoNote);
            if (autoNote) vdAutoNote->setText(T("启动时未检测到物理显示器，玲狐已自动开启虚拟显示器。"));
            const bool blocked = vAct && !vDes && !vOther;
            vdBlocked->setVisible(blocked);
            if (blocked) vdBlocked->setText(T("暂时无法关闭虚拟显示器：当前没有其他可用的显示输出，KDE 不允许关闭最后一个显示输出，因此虚拟显示器仍在运行。请先接入并启用物理显示器。"));
        }
        const QJsonObject co = d.value("castout.get").toObject();
        if (co.value("ok").toBool()) {
            const QJsonObject cr = co.value("result").toObject();
            const QString cst = cr.value("state").toString();
            const bool scanning = cst == QLatin1String("scanning");
            const bool conn = cst == QLatin1String("connecting") || cst == QLatin1String("negotiating")
                              || cst == QLatin1String("ready") || cst == QLatin1String("streaming");
            mirScanning = scanning;
            mirScanBtn->setText(scanning ? T("停止查找") : T("查找设备"));
            mirScanBtn->setEnabled(scanning || cst == QLatin1String("stopped") || cst == QLatin1String("peers")
                                   || cst == QLatin1String("error"));
            mirDisconnectBtn->setVisible(conn || cst == QLatin1String("error"));
            if (scanning) {
                mirStateLbl->setText(T("正在查找附近的 Miracast 设备…"));
                mirStateLbl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Cyan)));
            } else if (cst == QLatin1String("connecting")) {
                mirStateLbl->setText(T("正在连接…"));
                mirStateLbl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Cyan)));
            } else if (cst == QLatin1String("negotiating")) {
                mirStateLbl->setText(T("已连上，正在协商会话…"));
                mirStateLbl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Cyan)));
            } else if (cst == QLatin1String("ready")) {
                mirStateLbl->setText(T("已连接（尚未开始投屏）"));
                mirStateLbl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Success)));
            } else if (cst == QLatin1String("streaming")) {
                mirStateLbl->setText(T("正在投屏"));
                mirStateLbl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Success)));
            } else if (cst == QLatin1String("error")) {
                mirStateLbl->setText(T("查找出错：") + cr.value("error").toString());
                mirStateLbl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Error)));
            } else {
                mirStateLbl->setText(T("未在查找"));
                mirStateLbl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::TextSecondary)));
            }
        }
        const QJsonObject po = d.value("castout.peers").toObject();
        if (po.value("ok").toBool()) {
            const QJsonArray arr = po.value("result").toArray();
            QStringList keys;
            for (const QJsonValue &v : arr) {
                const QJsonObject p = v.toObject();
                keys << p.value("mac").toString() + QLatin1Char('|') + p.value("name").toString()
                        + QLatin1Char('|') + (p.value("wfd").toBool() ? QStringLiteral("1") : QStringLiteral("0"));
            }
            if (keys != mirPeerKeys) {
                mirPeerKeys = keys;
                while (QLayoutItem *it = mirPeersBox->takeAt(0)) {
                    if (QWidget *w = it->widget()) w->deleteLater();
                    delete it;
                }
                for (const QJsonValue &v : arr) {
                    const QJsonObject p = v.toObject();
                    const QString nm = p.value("name").toString();
                    auto *rowW = new QWidget;
                    auto *rl = new QHBoxLayout(rowW);
                    rl->setContentsMargins(0, 0, 0, 0);
                    auto *row = mkLabel(nm.isEmpty() ? T("（未命名设备）") : nm, "dim");
                    row->setWordWrap(true);
                    row->setText(row->text() + QStringLiteral(" · ") + p.value("mac").toString()
                                 + (p.value("wfd").toBool() ? QStringLiteral(" · Wi-Fi Display") : QString()));
                    rl->addWidget(row, 1);
                    const QString mac = p.value("mac").toString();
                    auto *connBtn = new QPushButton(T("连接"));
                    QObject::connect(connBtn, &QPushButton::clicked, [&, mac] {
                        const QJsonObject r = callDaemon(QStringLiteral("castout.connect"), {{"mac", mac}});
                        if (!r.value("ok").toBool()) {
                            mirStateLbl->setText(T("连接失败：") + r.value("error").toString());
                            mirStateLbl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Error)));
                        } else {
                            mirStateLbl->setText(T("正在连接…"));
                            mirStateLbl->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Cyan)));
                        }
                    });
                    rl->addWidget(connBtn);
                    mirPeersBox->addWidget(rowW);
                }
            }
            if (arr.isEmpty()) {
                mirEmpty->setText(mirScanning ? T("正在查找…") : T("附近没有发现支持 Miracast 的设备。"));
                mirEmpty->setVisible(true);
            } else {
                mirEmpty->setVisible(false);
            }
        }
        const QJsonObject sr = d.value("sunshine.get").toObject();
        if (sr.value("ok").toBool()) {
            const QJsonObject srr = sr.value("result").toObject();
            const bool sInst = srr.value("installed").toBool();
            const bool sRun = srr.value("running").toBool();
            if (!sInst) {
                sunshineStatus->setText(T("Sunshine：未安装（虚拟投屏需要 Sunshine 服务端）"));
                sunshineStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Error)));
                sunshinePath->setVisible(false);
            } else if (sRun) {
                sunshineStatus->setText(T("Sunshine：已安装 · 运行中"));
                sunshineStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Tok::qs(Tok::Success)));
                sunshinePath->setText(T("路径：") + srr.value("path").toString());
                sunshinePath->setVisible(true);
            } else {
                sunshineStatus->setText(T("Sunshine：已安装 · 未运行"));
                sunshineStatus->setStyleSheet(QString());
                sunshinePath->setText(T("路径：") + srr.value("path").toString());
                sunshinePath->setVisible(true);
            }
        } else {
            sunshineStatus->setText(T("Sunshine：检测失败（") + sr.value("error").toString() + QStringLiteral("）"));
            sunshinePath->setVisible(false);
        }

        // Fn 键状态（守护 / 最近按下 / 每个功能的当前状态）
        const QJsonObject hotkeys = res.value("hotkeys").toObject();
        const bool hkEnabled = hotkeys.value("enabled").toBool();
        const bool hkAvail = hotkeys.value("available").toBool();
        hotkeyGuardLabel->setText(QString(T("Fn 键守护：%1%2")).arg(hkEnabled ? T("已启用") : T("已关闭"))
            .arg(hkAvail ? "" : T("（evdev 不可用）")));
        const QJsonObject hkLast = hotkeys.value("last").toObject();
        if (hkLast.value("key").toString().isEmpty())
            lastHotkey->setText(T("最近按下：—"));
        else
            lastHotkey->setText(QString(T("最近按下：Fn+%1 → %2（%3）")).arg(hkLast.value("key").toString())
                .arg(hkLast.value("msg").toString()).arg(hkLast.value("ok").toBool() ? T("成功") : T("失败")));
        fnState[0]->setText(hkLast.value("action").toString() == "window_toggle" ? T("已触发") : "—");
        fnState[1]->setText(hr.value("ok").toBool() ? (hr.value("result").toObject().value("active").toBool() ? T("已开启") : T("关闭")) : "—");
        const QJsonObject br = d.value("btkeyboard.get").toObject();
        QString btState = "—";
        if (br.value("ok").toBool()) {
            const QString st = br.value("result").toObject().value("state").toString();
            btState = st == "connected" ? T("已连接") : (st == "listening" ? T("监听中") : T("关闭"));
            btModeStatus->setText(T("蓝牙键盘：") + btState);
btModeStatus->setVisible(true);
            QSignalBlocker blk(btModeCb);
            btModeCb->setChecked(st == "listening" || st == "connected");
        } else {
            btModeStatus->setText(T("蓝牙键盘服务未运行"));
btModeStatus->setVisible(true);
            QSignalBlocker blk(btModeCb);
            btModeCb->setChecked(false);
        }
        fnState[2]->setText(btState);
        fnState[3]->setText(vr.value("ok").toBool() ? (vr.value("result").toObject().value("active").toBool() ? T("已开启") : T("关闭")) : "—");
        fnState[4]->setText(mode == "smart" && style == "quiet" ? T("当前") : "—");
        fnState[5]->setText(mode == "smart" && style == "performance" ? T("当前") : "—");
        fnState[6]->setText(mode == "manual" ? T("当前") : "—");
        const QJsonObject tpr = d.value("touchpad.get").toObject();
        if (tpr.value("ok").toBool()) {
            const bool en = tpr.value("result").toObject().value("enabled").toBool();
            fnState[7]->setText(en ? T("已启用") : T("已禁用"));
            QSignalBlocker blk(touchpadCb);
            touchpadCb->setChecked(en);
        } else fnState[7]->setText("—");
    };

    std::atomic_bool refreshBusy{false};
    auto refresh = [&] {
        if (refreshBusy.exchange(true)) return;  /* 上一轮还没回来就跳过 */
        QThreadPool::globalInstance()->start(QRunnable::create([&]() {
            QJsonObject d;
            const char *ms[] = {"state.get", "profiles.get", "calibrate.status", "gpu.get",
                                "hotspot.get", "vdisplay.get", "sunshine.get", "btkeyboard.get", "touchpad.get",
                                "castout.get", "castout.peers"};
            for (const char *m : ms) d.insert(QString::fromLatin1(m), callDaemon(QString::fromLatin1(m)));
            QMetaObject::invokeMethod(&win, [&, d]() {
                refreshBusy.store(false);
                applyRefresh(d);
            }, Qt::QueuedConnection);
        }));
    };


    auto switchMode = [&](const QString &mode) {
        auto r = callDaemon("mode.set", {{"mode", mode}});
        modeStatus->setText(r.value("ok").toBool() ? QString() : T("切换失败：") + r.value("error").toString());
        refresh();
    };
    auto switchStyle = [&](const QString &style) {
        auto r = callDaemon("style.set", {{"style", style}});
        modeStatus->setText(r.value("ok").toBool() ? QString() : T("切换失败：") + r.value("error").toString());
        refresh();
    };
    QObject::connect(bSmart, &QPushButton::clicked, [&] { switchMode("smart"); });
    QObject::connect(bExpert, &QPushButton::clicked, [&] { switchMode("manual"); });
    QObject::connect(bSystem, &QPushButton::clicked, [&] { switchMode("system"); });
    QObject::connect(sPerf, &QPushButton::clicked, [&] { switchStyle("performance"); });
    QObject::connect(sBatt, &QPushButton::clicked, [&] { switchStyle("battery"); });
    QObject::connect(sQuiet, &QPushButton::clicked, [&] { switchStyle("quiet"); });
    QObject::connect(gpuProf, QOverload<int>::of(&QComboBox::currentIndexChanged), [&](int) { gpuDirty = false; refresh(); });
    QObject::connect(gpuAuto, &QRadioButton::toggled, [&] { gpuDirty = true; });
    QObject::connect(gpuHigh, &QRadioButton::toggled, [&] { gpuDirty = true; });
    QObject::connect(gpuLow, &QRadioButton::toggled, [&] { gpuDirty = true; });
    QObject::connect(gpuGtt, QOverload<int>::of(&QSpinBox::valueChanged), [&](int) { gpuDirty = true; });
    auto gpuSaveCfg = [&]() -> bool {
        const QString id = gpuIds.value(gpuProf->currentIndex());
        const int pl = gpuHigh->isChecked() ? 1 : (gpuLow->isChecked() ? 2 : 0);
        QJsonObject p;
        p["profile"] = id;
        p["pl"] = pl;
        p["gtt_pages"] = qRound(gpuGtt->value() * 262144.0);
        QJsonObject r = callDaemon("gpu.set", p);
        if (!r.value("ok").toBool()) {
            gpuVerifyLabel->setText(T("保存失败：") + r.value("error").toString());
            return false;
        }
        gpuDirty = false;
        return true;
    };
    QObject::connect(gpuSave, &QPushButton::clicked, [&] {
        if (gpuSaveCfg()) gpuVerifyLabel->setText(T("已保存到配置档"));
    });
    QObject::connect(gpuApplyBtn, &QPushButton::clicked, [&] {
        if (!gpuSaveCfg()) return;
        QJsonObject p;
        p["profile"] = gpuIds.value(gpuProf->currentIndex());
        QJsonObject r = callDaemon("gpu.verify", p);
        if (r.value("ok").toBool()) gpuVerifyLabel->setText(T("已开始 GPU 负载验证（约 5 秒）…"));
        else gpuVerifyLabel->setText(T("验证启动失败：") + r.value("error").toString());
    });
    QObject::connect(gpuClear, &QPushButton::clicked, [&] {
        const QString id = gpuIds.value(gpuProf->currentIndex());
        const auto ans = QMessageBox::question(&win, T("清除自定义配置"),
            T("清除「%1」的自定义 GPU 配置？").arg(gpuProf->currentText()),
            QMessageBox::Cancel | QMessageBox::Yes, QMessageBox::Cancel);
        if (ans != QMessageBox::Yes) return;
        QJsonObject p;
        p["profile"] = id;
        p["pl"] = 0;
        p["gtt_pages"] = 0;
        p["auto_apply"] = false;
        QJsonObject r = callDaemon("gpu.set", p);
        if (r.value("ok").toBool()) {
            QJsonObject a;
            a["profile"] = id;
            const QJsonObject ar = callDaemon("gpu.apply", a);
            gpuDirty = false;
            if (ar.value("ok").toBool())
                gpuVerifyLabel->setText(T("已清除该配置档的自定义 GPU 配置"));
            else
                gpuVerifyLabel->setText(T("已清除配置；应用失败：") + ar.value("error").toString());
        } else {
            gpuVerifyLabel->setText(T("清除失败：") + r.value("error").toString());
        }
    });
    QObject::connect(gpuAutoApply, &QCheckBox::toggled, [&](bool on) {
        QJsonObject p;
        p["profile"] = gpuIds.value(gpuProf->currentIndex());
        p["auto_apply"] = on;
        QJsonObject r = callDaemon("gpu.set", p);
        if (!r.value("ok").toBool()) {
            QSignalBlocker b(gpuAutoApply);
            gpuAutoApply->setChecked(!on);
            gpuVerifyLabel->setText(T("开机自动应用：") + r.value("error").toString());
        }
    });

    if (probeState) {
        QTimer::singleShot(1500, &win, [&] {
            const QJsonObject r = callDaemon(QStringLiteral("state.get"));
            const QByteArray out = QJsonDocument(r).toJson(QJsonDocument::Compact);
            fprintf(stdout, "%s\n", out.constData());
            fflush(stdout);
            QCoreApplication::exit(r.value(QStringLiteral("ok")).toBool() ? 0 : 1);
        });
    }
    if (probeMin) {
        QTimer::singleShot(1500, &win, [&] {
            QString out = QStringLiteral("win width=%1 minHint=%2\n").arg(win.width()).arg(win.minimumSizeHint().width());
            for (int i = 0; i < stack->count(); ++i)
                out += QStringLiteral("stack page %1 minW=%2 hintW=%3\n").arg(i).arg(stack->widget(i)->minimumSizeHint().width()).arg(stack->widget(i)->sizeHint().width());
            out += QStringLiteral("contentStack minW=%1 assistPage minW=%2 home minW=%3 pageShell minW=%4\n")
                .arg(contentStack->minimumSizeHint().width()).arg(assistPage->minimumSizeHint().width())
                .arg(homePage->minimumSizeHint().width()).arg(pageShell->minimumSizeHint().width());
            for (QScrollBar *sb : win.findChildren<QScrollBar *>()) {
                if (sb->orientation() == Qt::Horizontal && sb->isVisible()) {
                    QObject *o = sb; QString chain;
                    while (o) {
                        chain += QString::fromLatin1(o->metaObject()->className());
                        if (!o->objectName().isEmpty()) chain += QStringLiteral("#") + o->objectName();
                        chain += QStringLiteral(" <- ");
                        o = o->parent();
                    }
                    out += QStringLiteral("HSCROLLBAR range %1..%2 page %3 chain: %4\n").arg(sb->minimum()).arg(sb->maximum()).arg(sb->pageStep()).arg(chain);
                }
            }
            out += QStringLiteral("p1 dashboard %1x%2 minH=%3 maxH=%4 | cpuRing %5x%6 minW=%7 minH=%8\n")
                .arg(dashboard->width()).arg(dashboard->height()).arg(dashboard->minimumHeight()).arg(dashboard->maximumHeight())
                .arg(cpuVal->width()).arg(cpuVal->height()).arg(cpuVal->minimumWidth()).arg(cpuVal->minimumHeight());
            out += QStringLiteral("vscroll max=%1 pageStep=%2 stackHint=%3x%4 minHint=%5x%6 viewport=%7x%8 page=%9\n")
                .arg(scroll->verticalScrollBar()->maximum()).arg(scroll->verticalScrollBar()->pageStep())
                .arg(stack->sizeHint().width()).arg(stack->sizeHint().height())
                .arg(stack->minimumSizeHint().width()).arg(stack->minimumSizeHint().height())
                .arg(scroll->viewport()->width()).arg(scroll->viewport()->height())
                .arg(stack->currentIndex());
            if (stack->currentWidget()) {
                out += QStringLiteral("stackActual=%1x%2 curPage=%3x%4 curHint=%5x%6\n")
                    .arg(stack->width()).arg(stack->height())
                    .arg(stack->currentWidget()->width()).arg(stack->currentWidget()->height())
                    .arg(stack->currentWidget()->sizeHint().width()).arg(stack->currentWidget()->sizeHint().height());
            }
            out += QStringLiteral("curStackPage=%1 assistVisible=%2 assistSize=%3x%4\n").arg(stack->currentIndex()).arg(assistPage->isVisible() ? 1 : 0).arg(assistPage->width()).arg(assistPage->height());
            {
                QVector<QPair<int, QString>> big;
                for (QWidget *w : assistPage->findChildren<QWidget *>()) {
                    if (w->isHidden()) continue;
                    const int mw = w->minimumSizeHint().width();
                    if (mw > 80)
                        big.append({mw, QStringLiteral("%1#%2|%3|%4").arg(QString::fromLatin1(w->metaObject()->className()), w->objectName(), w->accessibleName(), w->property("text").toString().left(30))});
                }
                std::sort(big.begin(), big.end(), [](const QPair<int, QString> &a, const QPair<int, QString> &b) { return a.first > b.first; });
                for (int i = 0; i < qMin<int>(20, big.size()); ++i)
                    out += QStringLiteral("ASSISTBIG %1 %2\n").arg(big[i].first).arg(big[i].second);
            }
            QFile df(QStringLiteral("/tmp/linghu-min.log"));
            if (df.open(QIODevice::WriteOnly | QIODevice::Truncate)) df.write(out.toUtf8());
        });
    }
    if (probeFocus) {
        QTimer::singleShot(1500, &win, [&] {
            QString out;
            auto accName = [](QWidget *w) -> QString {
                if (!w) return QString();
                if (QAccessibleInterface *f = QAccessible::queryAccessibleInterface(w)) {
                    const QString n = f->text(QAccessible::Name);
                    if (!n.isEmpty()) return n;
                }
                return w->accessibleName();
            };
            QWidget *start = QApplication::focusWidget();
            out += QStringLiteral("start: %1 %2\n").arg(start ? QString::fromLatin1(start->metaObject()->className()) : QStringLiteral("null"),
                                                         start ? accName(start) : QString());
            QWidget *cur = start;
            for (int i = 0; i < 80 && cur; ++i) {
                QKeyEvent press(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
                QCoreApplication::sendEvent(cur, &press);
                QKeyEvent rel(QEvent::KeyRelease, Qt::Key_Tab, Qt::NoModifier);
                QCoreApplication::sendEvent(cur, &rel);
                QWidget *next = QApplication::focusWidget();
                if (!next || next == start) { out += QStringLiteral("loop back after %1\n").arg(i + 1); break; }
                out += QStringLiteral("%1. %2 %3\n").arg(i + 1)
                    .arg(QString::fromLatin1(next->metaObject()->className()))
                    .arg(accName(next));
                cur = next;
            }
            QFile df(QStringLiteral("/tmp/linghu-focus.log"));
            if (df.open(QIODevice::WriteOnly | QIODevice::Truncate)) df.write(out.toUtf8());
        });
    }
    refreshDeps();
    refresh();
    // 页面都建好之后再跳转（太早 setCurrentRow 时 stack 还是空的）
    if (startPage > 0 && startPage < nav->count()) navigateToRow(startPage);
    auto *timer = new QTimer(&win);
    QObject::connect(timer, &QTimer::timeout, refresh);
    timer->start(2000);
    auto *depTimer = new QTimer(&win);
    QObject::connect(depTimer, &QTimer::timeout, refreshDeps);
    depTimer->start(10000);

    // ================= Fn 键 OSD =================
    FnOsd osd;
    if (osdDemo == QStringLiteral("preview")) {
        QTimer::singleShot(2200, &win, [&] {
            osd.showKey(T("Fn+F6 · 智能档预览"), T("智能 · 长续航"), T("示例：仅用于界面预览"));
        });
    }
    auto fnPreview = [](const QString &key) -> QPair<QString, QString> {
        if (key == "F1") return {T("显隐玲狐窗口"), T("显示或隐藏玲狐主窗口")};
        if (key == "F2") return {T("Wi-Fi 热点"), T("开启或关闭 Wi-Fi 热点")};
        if (key == "F3") return {T("蓝牙键盘模式"), T("切换蓝牙键盘监听 / 停止")};
        if (key == "F4") return {T("虚拟显示器"), T("开启或关闭 vkms 虚拟显示器")};
        if (key == "F5") return {T("低噪音档"), T("切换为智能模式 · 低噪音档")};
        if (key == "F6") return {T("智能档"), T("切换为智能模式 · 性能档")};
        if (key == "F7") return {T("专家档"), T("切换为专家模式（自定义参数）")};
        if (key == "F8") return {T("触控板开关"), T("启用或禁用触摸板")};
        return {QStringLiteral("Fn+") + key, QString()};
    };
    auto fnDetail = [&](const QString &key, const QJsonObject &last) -> QString {
        const QString msg = last.value("msg").toString();
        const bool ok = last.value("ok").toBool();
        if (key == "F1") return win.isVisible() ? T("玲狐窗口：已显示") : T("玲狐窗口：已隐藏");
        if (key == "F2") {
            const QJsonObject hs = callDaemon("state.get").value("result").toObject().value("hotspot").toObject();
            const QString ssid = hs.value("ssid").toString();
            // 热点密码不进 state.get：需要显示时按需单独读取（hotspot.psk）
            const QString psk = callDaemon("hotspot.psk").value("result").toObject().value("psk").toString();
            QString s = T("Wi-Fi 热点：") + (hs.value("active").toBool() ? T("已开启") : T("已关闭"));
            if (!ssid.isEmpty())
                s += QStringLiteral("\nSSID：") + ssid + T("    密码：") + (psk.isEmpty() ? T("（无）") : psk);
            else
                s += QStringLiteral("\n") + (msg.isEmpty() ? T("未配置热点") : msg);
            return s;
        }
        if (key == "F3") {
            const QJsonObject br = callDaemon("btkeyboard.get").value("result").toObject();
            if (br.isEmpty()) return T("蓝牙键盘服务未运行");
            const QString st = br.value("state").toString();
            QString s = T("蓝牙键盘：") + (st == QStringLiteral("connected") ? T("已连接")
                : st == QStringLiteral("listening") ? T("监听中") : T("关闭"));
            if (br.value("allow_through").toBool()) s += T("（已放行本机键盘）");
            else if (st == QStringLiteral("connected")) s += T("（转发本机键盘）");
            return s;
        }
        if (key == "F4") {
            const QJsonObject vr = callDaemon("vdisplay.get").value("result").toObject();
            return T("虚拟显示器：") + (vr.value("active").toBool() ? T("已开启") : T("已关闭"));
        }
        if (key == "F5" || key == "F6" || key == "F7") {
            const QJsonObject r = callDaemon("state.get").value("result").toObject();
            const QString mode = r.value("mode").toString();
            const QString style = r.value("style").toString();
            const QString modeName = mode == "smart" ? T("智能模式") : mode == "manual" ? T("专家模式") : T("系统模式");
            const QString styleName = style == "performance" ? T("性能档") : style == "quiet" ? T("低噪音档")
                : style == "battery" ? T("长续航档") : style;
            QString s;
            if (mode == "manual") {
                const QJsonObject tdp = r.value("tdp").toObject();
                const QJsonObject fan = r.value("fan").toObject();
                s = T("专家模式：已应用\nSTAPM %1 W · Fast %2 W · Slow %3 W · 风扇 %4")
                    .arg(tdp.value("stapm_mw").toInt() / 1000).arg(tdp.value("fast_mw").toInt() / 1000)
                    .arg(tdp.value("slow_mw").toInt() / 1000)
                    .arg(fan.value("manual").toBool() ? QString::number(fan.value("percent").toInt()) + QStringLiteral("%") : T("自动"));
            } else {
                s = QStringLiteral("%1 · %2").arg(modeName, styleName);
            }
            if (!ok && !msg.isEmpty()) s += QStringLiteral("\n") + msg;
            return s;
        }
        if (key == "F8") {
            const QJsonObject tr = callDaemon("touchpad.get").value("result").toObject();
            return T("触控板：") + (tr.value("enabled").toBool() ? T("已启用") : T("已禁用"));
        }
        return msg;
    };
    GridOsd bigOsd, customOsd;
    const QList<QPair<QString, QString>> bigItems{
        {"F1", T("显隐玲狐窗口")}, {"F2", T("Wi-Fi 热点")}, {"F3", T("蓝牙键盘模式")}, {"F4", T("虚拟显示器")},
        {"F5", T("低噪音档")}, {"F6", T("智能档")}, {"F7", T("专家档")}, {"F8", T("触控板开关")},
        {"F9", T("静音")}, {"F10", T("音量−")}, {"F11", T("音量+")}, {"F12", T("自定义键 L1~L4")}};
    const QList<QPair<QString, QString>> customItems{
        {"L1", T("自定义按键 1")}, {"L2", T("自定义按键 2")}, {"L3", T("自定义按键 3")}, {"L4", T("自定义按键 4")}};
    // ================= LinghuCast 监看：/dev/video10 → 输入页预览 + 全屏监看窗 =================
    auto *castPrev = new V4l2Preview;
    auto *fsWin = new QWidget(&win, Qt::Window | Qt::FramelessWindowHint);
    fsWin->setWindowTitle(T("全屏监看"));
    auto *fsLay = new QVBoxLayout(fsWin);
    fsLay->setContentsMargins(0, 0, 0, 0);
    auto *fsLabel = new QLabel(fsWin);
    fsLabel->setAlignment(Qt::AlignCenter);
    fsLabel->setText(T("等待监看画面…"));
    fsLabel->setStyleSheet(QStringLiteral("background: #000; color: #888;"));
    fsLay->addWidget(fsLabel);
    auto *fsEsc = new QShortcut(QKeySequence(Qt::Key_Escape), fsWin);
    QObject::connect(fsEsc, &QShortcut::activated, [fsWin] { fsWin->hide(); });
    auto *castV4lTimer = new QTimer(&win);
    QObject::connect(castV4lTimer, &QTimer::timeout, [&]() {
        if (!castLive && fsWin->isVisible()) fsWin->hide();
        const bool need = castLive || fsWin->isVisible();
        if (!need) {
            if (castPrev->isOpen()) castPrev->close();
            return;
        }
        if (!castPrev->isOpen()) {
            const QString dev = qEnvironmentVariableIsSet("LINGHU_CAST_V4L2")
                ? qEnvironmentVariable("LINGHU_CAST_V4L2") : QStringLiteral("/dev/video10");
            if (!castPrev->open(dev)) return;
        }
        const QImage img = castPrev->grab();
        if (img.isNull()) return;
        const QPixmap pm = QPixmap::fromImage(img);
        if (fsWin->isVisible()) {
            fsLabel->setPixmap(pm.scaled(fsLabel->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        } else {
            castPreview->setPixmap(pm.scaled(castPreview->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            castPreview->setText(QString());
            castHasFrame = true;
        }
    });
    castV4lTimer->start(100);

    qint64 lastEvSeq = -1;
    QSystemTrayIcon *trayPtr = nullptr;
    auto *hkTimer = new QTimer(&win);
    QObject::connect(hkTimer, &QTimer::timeout, [&] {
        QJsonObject r = callDaemon("events.get");
        if (!r.value("ok").toBool()) return;
        const QJsonObject res = r.value("result").toObject();
        const qint64 topSeq = res.value("seq").toVariant().toLongLong();
        // linghud 重启后事件 seq 从 1 重新开始；不重置会把新事件全部当成旧的跳过
        if (lastEvSeq >= 0 && topSeq < lastEvSeq) lastEvSeq = 0;
        if (lastEvSeq < 0) { lastEvSeq = topSeq; return; }
        const QJsonArray events = res.value("events").toArray();
        for (const QJsonValue &v : events) {
            const QJsonObject e = v.toObject();
            const qint64 seq = e.value("seq").toVariant().toLongLong();
            if (seq <= lastEvSeq) continue;
            lastEvSeq = seq;
            const QString kind = e.value("kind").toString();
            const QString key = e.value("key").toString();
            const QString action = e.value("action").toString();
            if (kind == "notify") {
                if (trayPtr && trayPtr->isVisible())
                    trayPtr->showMessage(key, e.value("msg").toString(), QSystemTrayIcon::Information, 5000);
            } else if (kind == "cast_fullscreen_enter") {
                fsWin->showFullScreen();
                fsWin->raise();
                fsWin->activateWindow();
            } else if (kind == "cast_fullscreen_toggle") {
                if (fsWin->isVisible()) fsWin->hide(); else {
                    fsWin->showFullScreen();
                    fsWin->raise();
                    fsWin->activateWindow();
                }
            } else if (kind == "osd_big_open") {
                bigOsd.open(T("Fn 快捷键总览"), bigItems, 4, T("按住 Meta：按 Fn 键（松开触发）；松开 Meta 取消"));
            } else if (kind == "osd_big_close") {
                bigOsd.closeOsd();
            } else if (kind == "osd_custom_open") {
                customOsd.open(T("自定义按键 L1~L4"), customItems, 2, T("按住 F12：按 L1~L4（松开触发）；松开 F12 取消"));
            } else if (kind == "osd_custom_close") {
                customOsd.closeOsd();
            } else if (kind == "highlight") {
                if (bigOsd.active()) bigOsd.highlight(key);
                if (customOsd.active()) customOsd.highlight(key);
            } else if (kind == "cancel") {
                if (bigOsd.active()) bigOsd.clearHighlight();
                if (customOsd.active()) customOsd.clearHighlight();
            } else if (kind == "result") {
                if (action == "window_toggle") {
                    if (win.isVisible()) win.hide(); else { win.show(); win.raise(); win.activateWindow(); }
                }
                if (action == "custom") {
                    if (customOsd.active()) customOsd.result(key + T(" 已触发"));
                    continue;
                }
                const auto pv = fnPreview(key);
                const QString detail = fnDetail(key, e);
                if (bigOsd.active()) {
                    bigOsd.result(QStringLiteral("Fn+") + key + QStringLiteral(" · ") + pv.first + QStringLiteral(" — ") + detail);
                } else {
                    osd.showKey(QStringLiteral("Fn+") + key + QStringLiteral(" · ") + pv.first, pv.second, detail);
                }
            }
        }
    });
    hkTimer->start(80);

    if (!startTray) win.show();
    // ================= 启动闸门：服务检测 / 启动 / 失败处理 =================
    auto runCmd = [](const QString &prog, const QStringList &args, int ms, bool *ok = nullptr) {
        QProcess p;
        p.start(prog, args);
        if (!p.waitForStarted(500)) {
            if (ok) *ok = false;
            return T("无法启动 %1").arg(prog);
        }
        if (!p.waitForFinished(ms)) {
            p.kill(); p.waitForFinished(200);
            if (ok) *ok = false;
            return T("超时");
        }
        if (p.exitStatus() != QProcess::NormalExit) {
            if (ok) *ok = false;
            return T("异常退出");
        }
        if (ok) *ok = (p.exitCode() == 0);
        return QString::fromUtf8(p.readAllStandardOutput());
    };
    const QString systemctlBin = QFileInfo::exists(QStringLiteral("/run/current-system/sw/bin/systemctl"))
        ? QStringLiteral("/run/current-system/sw/bin/systemctl") : QStringLiteral("systemctl");
    const QString journalctlBin = QFileInfo::exists(QStringLiteral("/run/current-system/sw/bin/journalctl"))
        ? QStringLiteral("/run/current-system/sw/bin/journalctl") : QStringLiteral("journalctl");
    std::function<void()> StartupRetry;
    auto showInstallDialog = [&] {
        const QString appImage = qEnvironmentVariable("APPIMAGE");
        QDialog dlg(&win);
        dlg.setWindowTitle(T("安装玲狐服务"));
        dlg.resize(560, 300);
        auto *v = new QVBoxLayout(&dlg);
        auto *t = new QPlainTextEdit;
        t->setReadOnly(true);
        auto *row = new QHBoxLayout;
        if (!appImage.isEmpty()) {
            t->setPlainText(T("玲狐 AppImage 内置 linghud 后台服务。\n\n点击「安装后台服务」会请求管理员授权（pkexec）：把服务复制到 /opt/linghu，创建 linghu 组，并启用 systemd 服务 linghud.service。\n\n安装完成后，重新登录一次（让 linghu 组生效），再点击「重新检测」。"));
            v->addWidget(t, 1);
            auto *install = new QPushButton(T("安装后台服务"));
            auto *recheck = new QPushButton(T("重新检测"));
            auto *close = new QPushButton(T("关闭"));
            row->addWidget(install); row->addStretch(1); row->addWidget(recheck); row->addWidget(close);
            v->addLayout(row);
            QObject::connect(install, &QPushButton::clicked, [&] {
                install->setEnabled(false);
                install->setText(T("正在安装…"));
                // 异步 QProcess：pkexec 弹图形授权框期间 GUI 不能卡住（waitForFinished 会冻结界面）
                auto *p = new QProcess(&dlg);
                QObject::connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), [&, install, t, p](int code, QProcess::ExitStatus st) {
                    const QString out = QString::fromUtf8(p->readAllStandardOutput()) + QString::fromUtf8(p->readAllStandardError());
                    if (st == QProcess::NormalExit && code == 0) {
                        t->setPlainText(T("后台服务已安装并启动。\n\n重新登录后，linghu 组权限生效；随后点击「重新检测」。\n\n") + out);
                    } else {
                        t->setPlainText(T("安装失败（退出码 %1）：\n\n").arg(code) + out);
                    }
                    install->setEnabled(true);
                    install->setText(T("安装后台服务"));
                    p->deleteLater();
                });
                QObject::connect(p, &QProcess::errorOccurred, [&, install, t, p](QProcess::ProcessError) {
                    t->setPlainText(T("无法启动 pkexec（未安装或没有图形授权）。"));
                    install->setEnabled(true);
                    install->setText(T("安装后台服务"));
                    p->deleteLater();
                });
                // --disable-internal-agent：GUI 进程没有 controlling tty；不带它 pkexec 会试图用文本
                // 认证器并失败（实测 "Error opening current controlling terminal"），而不是走 polkit 图形代理。
                p->start(QStringLiteral("pkexec"), QStringList{QStringLiteral("--disable-internal-agent"), appImage, QStringLiteral("--install-service")});
            });
            // 调试 / 截图用：自动点一次「安装后台服务」（验证 pkexec 调用链）
            if (qEnvironmentVariableIsSet("LINGHU_DEMO_INSTALL_CLICK"))
                QTimer::singleShot(600, install, [install] { install->click(); });
            QObject::connect(recheck, &QPushButton::clicked, &dlg, &QDialog::accept);
            QObject::connect(close, &QPushButton::clicked, &dlg, &QDialog::reject);
            if (dlg.exec() == QDialog::Accepted && StartupRetry) StartupRetry();
            return;
        }
        t->setPlainText(T("玲狐需要 linghud 服务才能正常使用。\n\nNixOS（声明式）：\n  services.linghu.enable = true;\n  sudo nixos-rebuild switch --flake <flake路径>#linglong\n\n其他 Linux：\n  请按项目安装文档安装并启动 linghud 服务（需要 /run/linghud.sock）。\n\n安装完成后点击「重新检测」。"));
        v->addWidget(t, 1);
        auto *copy = new QPushButton(T("复制命令"));
        auto *recheck = new QPushButton(T("重新检测"));
        auto *close = new QPushButton(T("关闭"));
        row->addWidget(copy); row->addStretch(1); row->addWidget(recheck); row->addWidget(close);
        v->addLayout(row);
        QObject::connect(copy, &QPushButton::clicked, [&] {
            QGuiApplication::clipboard()->setText(T("sudo nixos-rebuild switch --flake <配置目录>#<主机名>"));
            copy->setText(T("已复制"));
            QTimer::singleShot(1500, copy, [copy] { copy->setText(T("复制命令")); });
        });
        QObject::connect(recheck, &QPushButton::clicked, &dlg, &QDialog::accept);
        QObject::connect(close, &QPushButton::clicked, &dlg, &QDialog::reject);
        if (dlg.exec() == QDialog::Accepted && StartupRetry) StartupRetry();
    };
    auto showLogDialog = [&] {
        bool logOk = false;
        const QString logOut = runCmd(journalctlBin, {QStringLiteral("-u"), QStringLiteral("linghud.service"), QStringLiteral("-b"), QStringLiteral("-n"), QStringLiteral("100"), QStringLiteral("--no-pager")}, 1500, &logOk);
        const QString text = logOk ? logOut
            : T("当前用户无法读取系统服务日志，以下仅显示客户端诊断：\n") + logOut;
        QDialog dlg(&win);
        dlg.setWindowTitle(T("服务日志"));
        dlg.resize(640, 420);
        auto *v = new QVBoxLayout(&dlg);
        auto *te = new QPlainTextEdit;
        te->setReadOnly(true);
        te->setPlainText(text);
        te->setStyleSheet(QStringLiteral("QPlainTextEdit{background:%1;color:%2;border:1px solid %3;font-family:monospace;font-size:13px;}")
            .arg(Tok::qs(Tok::Bg1), Tok::qs(Tok::TextPrimary), Tok::qs(Tok::BorderSubtle)));
        v->addWidget(te, 1);
        auto *row = new QHBoxLayout;
        auto *copy = new QPushButton(T("复制诊断信息"));
        auto *close = new QPushButton(T("关闭"));
        row->addWidget(copy); row->addStretch(1); row->addWidget(close);
        v->addLayout(row);
        QObject::connect(copy, &QPushButton::clicked, [&] { QGuiApplication::clipboard()->setText(text); });
        QObject::connect(close, &QPushButton::clicked, &dlg, &QDialog::reject);
        dlg.exec();
    };
    auto *pollTimer = new QTimer(&win);
    auto *slowTimer = new QTimer(&win);
    auto *timeoutTimer = new QTimer(&win);
    slowTimer->setSingleShot(true); slowTimer->setInterval(3000);
    timeoutTimer->setSingleShot(true); timeoutTimer->setInterval(10000);
    quint64 attemptId = 0;
    auto connectOk = [&] { return callDaemon("state.get").value("ok").toBool(); };
    auto finishReady = [&] {
        ++attemptId;
        pollTimer->stop(); slowTimer->stop(); timeoutTimer->stop();
        gate->installCb = nullptr; gate->helpCb = nullptr; gate->retryCb = nullptr; gate->logCb = nullptr;
        rootStack->setCurrentWidget(shell);
    };
    auto beginPoll = [&] {
        const quint64 my = ++attemptId;
        pollTimer->stop(); slowTimer->stop(); timeoutTimer->stop();
        slowTimer->disconnect(); timeoutTimer->disconnect(); pollTimer->disconnect();
        gate->showStarting(false);
        if (connectOk()) { finishReady(); return; }
        QObject::connect(slowTimer, &QTimer::timeout, &win, [&, my] { if (attemptId == my) gate->showStarting(true); });
        QObject::connect(timeoutTimer, &QTimer::timeout, &win, [&, my] {
            if (attemptId != my) return;
            pollTimer->stop();
            gate->showFailed(T("玲狐服务启动超时"), T("等待 10 秒后仍未连接到服务。"));
        });
        QObject::connect(pollTimer, &QTimer::timeout, &win, [&, my] {
            if (attemptId != my) return;
            if (connectOk()) finishReady();
        });
        slowTimer->start(); timeoutTimer->start(); pollTimer->start(300);
    };
    StartupRetry = [&] {
        ++attemptId;
        pollTimer->stop(); slowTimer->stop(); timeoutTimer->stop();
        gate->showChecking();
        // 调试 / 截图用：强制显示「未检测到玲狐服务」的 Gate（验证安装引导与 AppImage 安装分支）
        if (qEnvironmentVariableIsSet("LINGHU_DEMO_MISSING")) {
            gate->showMissing();
            if (qEnvironmentVariableIsSet("LINGHU_DEMO_INSTALL_DIALOG"))
                QTimer::singleShot(1200, &win, [&] { showInstallDialog(); });
            return;
        }
        if (connectOk()) { finishReady(); return; }
        bool unitOk = false;
        const QString unitOut = runCmd(systemctlBin, {QStringLiteral("show"), QStringLiteral("linghud.service"), QStringLiteral("--property=LoadState"), QStringLiteral("--property=ActiveState"), QStringLiteral("--property=SubState"), QStringLiteral("--property=Result")}, 1200, &unitOk);
        if (!unitOk || unitOut.trimmed().isEmpty()) {
            gate->showFailed(T("无法检测玲狐服务"), T("无法读取系统服务状态，请检查系统服务管理器。"));
            return;
        }
        QMap<QString, QString> props;
        for (const QString &line : unitOut.split('\n', Qt::SkipEmptyParts)) {
            const int i = line.indexOf('=');
            if (i > 0) props.insert(line.left(i).trimmed(), line.mid(i + 1).trimmed());
        }
        const QString load = props.value(QStringLiteral("LoadState"));
        const QString active = props.value(QStringLiteral("ActiveState"));
        if (load == QStringLiteral("masked")) { gate->showFailed(T("玲狐服务已被屏蔽"), T("请解除服务屏蔽后重试。")); return; }
        if (load == QStringLiteral("not-found")) { gate->showMissing(); return; }
        if (load.isEmpty()) { gate->showFailed(T("无法检测玲狐服务"), T("无法读取系统服务状态，请检查系统服务管理器。")); return; }
        if (active == QStringLiteral("active") || active == QStringLiteral("activating")) { beginPoll(); return; }
        const quint64 my = ++attemptId;
        gate->showStarting(false);
        auto *sp = new QProcess(&win);
        QObject::connect(sp, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), [&, sp, my](int code, QProcess::ExitStatus st) {
            const QString err = QString::fromUtf8(sp->readAllStandardError()).trimmed();
            sp->deleteLater();
            if (attemptId != my) return;
            if ((st != QProcess::NormalExit || code != 0) &&
                (err.contains(QStringLiteral("Access denied")) || err.contains(QStringLiteral("Interactive authentication required")))) {
                gate->showFailed(T("无法访问玲狐服务"), T("当前用户没有权限启动服务，请在系统授权窗口确认或检查权限设置。"));
                return;
            }
            beginPoll();
        });
        QObject::connect(sp, &QProcess::errorOccurred, [&, sp, my](QProcess::ProcessError) {
            sp->deleteLater();
            if (attemptId == my) beginPoll();
        });
        sp->start(systemctlBin, {QStringLiteral("start"), QStringLiteral("linghud.service")});
    };
    gate->installCb = showInstallDialog;
    gate->helpCb = showInstallDialog;
    gate->retryCb = [&] { StartupRetry(); };
    gate->logCb = showLogDialog;
    QTimer::singleShot(0, &win, [&] { StartupRetry(); });
    if (scrollBottom)
        QTimer::singleShot(400, &win, [&] { scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum()); });

    QSystemTrayIcon tray;
    trayPtr = &tray;
    tray.setIcon(QIcon(shareFile(QStringLiteral("linghu-mark-app.svg"))));
    tray.setToolTip(T("玲狐"));
    QMenu trayMenu;
    trayMenu.addAction(T("显示窗口"), &win, &QWidget::show);
    trayMenu.addAction(T("退出"), &app, &QApplication::quit);
    tray.setContextMenu(&trayMenu);
    tray.show();

    return app.exec();
}

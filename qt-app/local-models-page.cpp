// SPDX-License-Identifier: LicenseRef-MITNC-1.1
#include "local-models-page.h"
#include "i18n.h"
#include "models-catalog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <memory>

static QLabel *lmLabel(const QString &t, const char *cls = nullptr)
{
    auto *l = new QLabel(t);
    l->setTextFormat(Qt::PlainText);
    if (cls) l->setObjectName(cls);
    return l;
}

static QString trs(const QString &s)
{
    return s.isEmpty() ? s : T(s.toUtf8().constData());
}

static QString lmSize(qint64 bytes)
{
    if (bytes >= 1073741824LL) return QStringLiteral("%1 GiB").arg(double(bytes) / 1073741824.0, 0, 'f', 2);
    return QStringLiteral("%1 MiB").arg(double(bytes) / 1048576.0, 0, 'f', 0);
}

static QString lmAria2Bin()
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

static void lmStartDownload(QWidget *parent, const QString &fullPath, const QString &url, qint64 want,
                            QLabel *stL, QPushButton *btn, const std::shared_ptr<std::function<void()>> &refresh)
{
    if (url.isEmpty()) { stL->setText(T("没有可用的下载源")); return; }
    QDir().mkpath(QFileInfo(fullPath).absolutePath());
    btn->setEnabled(false);
    btn->setText(T("下载中…"));
    stL->setText(T("下载中…"));
    auto *proc = new QProcess(parent);
    auto *timer = new QTimer(parent);
    timer->setInterval(500);
    const QString aria2 = lmAria2Bin();
    const QString dir = QFileInfo(fullPath).absolutePath();
    const QString name = QFileInfo(fullPath).fileName();
    if (!aria2.isEmpty()) {
        QObject::connect(proc, &QProcess::readyReadStandardOutput, stL, [proc, stL]() {
            static const QRegularExpression re(QStringLiteral("\\((\\d+)%\\)"));
            const QString out = QString::fromUtf8(proc->readAllStandardOutput());
            auto it = re.globalMatch(out);
            int pct = -1;
            while (it.hasNext()) pct = it.next().captured(1).toInt();
            if (pct >= 0) stL->setText(T("下载中 %1%").arg(pct));
        });
    } else {
        QObject::connect(timer, &QTimer::timeout, stL, [fullPath, want, stL]() {
            const qint64 got = QFileInfo(fullPath).size();
            if (want > 0) stL->setText(T("下载中 %1%").arg(int(qMin<qint64>(100, 100 * got / want))));
        });
    }
    timer->start();
    QObject::connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), stL,
                     [=](int code, QProcess::ExitStatus st) {
                         timer->stop();
                         timer->deleteLater();
                         const qint64 have = QFileInfo(fullPath).size();
                         if (code == 0 && st == QProcess::NormalExit && (want <= 0 || have == want)) {
                             stL->setText(T("已校验"));
                             btn->setVisible(false);
                         } else {
                             stL->setText(T("下载失败"));
                             btn->setText(T("重试"));
                             btn->setEnabled(true);
                         }
                         if (refresh && *refresh) (*refresh)();
                         proc->deleteLater();
                     });
    QObject::connect(proc, &QProcess::errorOccurred, stL, [=](QProcess::ProcessError) {
        timer->stop();
        stL->setText(T("无法启动下载器"));
        btn->setText(T("重试"));
        btn->setEnabled(true);
        proc->deleteLater();
    });
    if (!aria2.isEmpty()) {
        proc->start(aria2, QStringList{"-x", "16", "-s", "16", "-k", "1M", "-c",
            "--auto-file-renaming=false", "--allow-overwrite=true",
            "--file-allocation=none", "--console-log-level=warn",
            "--summary-interval=1", "--dir", dir, "--out", name, url});
    } else {
        const QString curl = QFileInfo::exists(QStringLiteral("/run/current-system/sw/bin/curl"))
                                 ? QStringLiteral("/run/current-system/sw/bin/curl") : QStringLiteral("curl");
        proc->start(curl, QStringList{"-sS", "-L", "--fail", "-C", "-", "-o", fullPath, url});
    }
}

QString LocalModelsPage::sourceName(const QString &id) const
{
    for (const McSource &s : m_sources)
        if (s.id == id) return s.name;
    return id;
}

QString LocalModelsPage::sourceUrl(const McModel &m, const QString &rel) const
{
    for (const McSource &s : m_sources) {
        if (s.id != m_sourceId) continue;
        const QJsonObject ro = m.repos.value(s.id).toObject();
        QString u = s.urlTemplate;
        u.replace(QStringLiteral("{repo}"), ro.value(QStringLiteral("repo")).toString());
        u.replace(QStringLiteral("{ref}"), ro.value(QStringLiteral("ref")).toString());
        u.replace(QStringLiteral("{path}"), rel);
        return u;
    }
    return QString();
}

LocalModelsPage::LocalModelsPage(const QString &catalogPath, const QString &modelsDir, QWidget *parent)
    : QWidget(parent), m_modelsDir(modelsDir)
{
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(30, 16, 30, 16);
    lay->setSpacing(12);

    const McCatalog cat = mcLoad(catalogPath);
    m_sources = cat.sources;

    auto *head = new QHBoxLayout;
    auto *back = new QPushButton(T("返回"));
    QObject::connect(back, &QPushButton::clicked, this, [this]() { if (onBack) onBack(); });
    head->addWidget(back);
    head->addWidget(lmLabel(T("本地模型"), "title"));
    head->addStretch(1);
    if (!m_sources.isEmpty()) {
        auto *srcCombo = new QComboBox;
        for (const McSource &s : m_sources) srcCombo->addItem(s.name, s.id);
        QSettings st(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("linghu"), QStringLiteral("models"));
        m_sourceId = st.value(QStringLiteral("source")).toString();
        if (srcCombo->findData(m_sourceId) < 0) m_sourceId = m_sources.first().id;
        srcCombo->setCurrentIndex(srcCombo->findData(m_sourceId));
        head->addWidget(lmLabel(T("下载源"), "dim"));
        head->addWidget(srcCombo);
        QObject::connect(srcCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, srcCombo](int idx) {
            const QString id = srcCombo->itemData(idx).toString();
            if (id == m_sourceId) return;
            m_sourceId = id;
            QSettings st2(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("linghu"), QStringLiteral("models"));
            st2.setValue(QStringLiteral("source"), id);
            for (auto &f : m_subpageRefresh)
                if (f) f();
        });
    }
    m_status = lmLabel(T("本地模型配置"), "dim");
    head->addWidget(m_status);
    lay->addLayout(head);

    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    lay->addWidget(m_tabs, 1);

    auto *official = new QWidget;
    auto *ol = new QVBoxLayout(official);
    ol->setContentsMargins(0, 8, 0, 0);
    ol->addWidget(lmLabel(T("正在读取官方预设…"), "dim"));
    m_tabs->addTab(official, T("玲珑官方模型预设"));

    if (!cat.ok()) {
        auto *w = new QWidget;
        auto *wl = new QVBoxLayout(w);
        auto *err = lmLabel(T("无法读取模型适配清单：%1").arg(cat.error), "dim");
        err->setWordWrap(true);
        wl->addWidget(err);
        m_tabs->addTab(w, T("模型清单不可用"));
        return;
    }
    for (const McModel &m : cat.models) {
        if (m.demo) continue;
        m_tabs->addTab(buildModelPage(cat, m), m.name);
    }
}

QString LocalModelsPage::statusText() const
{
    return m_status ? m_status->text() : QString();
}

void LocalModelsPage::setStatusText(const QString &t)
{
    if (m_status) m_status->setText(t);
}

void LocalModelsPage::setTabIndex(int i)
{
    if (m_tabs && i >= 0 && i < m_tabs->count()) m_tabs->setCurrentIndex(i);
}

void LocalModelsPage::setOfficialWidget(QWidget *w)
{
    QWidget *first = m_tabs ? m_tabs->widget(0) : nullptr;
    if (!first || !w) return;
    auto *lay = qobject_cast<QVBoxLayout *>(first->layout());
    if (!lay) return;
    while (QLayoutItem *it = lay->takeAt(0)) {
        if (it->widget()) it->widget()->deleteLater();
        delete it;
    }
    lay->addWidget(w);
}

QWidget *LocalModelsPage::buildModelPage(const McCatalog &cat, const McModel &inModel)
{
    Q_UNUSED(cat);
    auto mp = std::make_shared<McModel>(inModel);
    const McModel &m = *mp;
    auto state = std::make_shared<QJsonObject>(mcDefaultState(m));

    auto *page = new QWidget;
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 8, 0, 0);
    lay->setSpacing(8);

    auto *cfg = new QWidget;
    auto *cfl = new QVBoxLayout(cfg);
    cfl->setContentsMargins(0, 0, 0, 0);
    cfl->setSpacing(6);
    lay->addWidget(cfg);

    auto visRows = std::make_shared<QVector<QPair<McOption, QWidget *>>>();
    auto refresh = std::make_shared<std::function<void()>>();

    for (const McOption &o : m.options) {
        auto *wrow = new QWidget;
        auto *rl = new QHBoxLayout(wrow);
        rl->setContentsMargins(0, 0, 0, 0);
        rl->setSpacing(8);
        rl->addWidget(lmLabel(trs(o.label), "dim"));
        if (o.kind == QStringLiteral("switch")) {
            auto *cb = new QCheckBox;
            cb->setChecked(state->value(o.id).toBool());
            cb->setAccessibleName(o.label);
            QObject::connect(cb, &QCheckBox::toggled, page, [state, o, refresh](bool on) {
                state->insert(o.id, on);
                if (*refresh) (*refresh)();
            });
            rl->addWidget(cb);
            if (!o.hint.isEmpty()) rl->addWidget(lmLabel(trs(o.hint), "dim"));
        } else {
            auto *combo = new QComboBox;
            for (const QJsonValue &cv : o.choices) {
                const QJsonObject c = cv.toObject();
                const QString val = c.value(QStringLiteral("value")).toString();
                const QString lbl = c.value(QStringLiteral("label")).toString(val);
                combo->addItem(trs(lbl), val);
            }
            combo->setCurrentIndex(combo->findData(state->value(o.id).toString()));
            QObject::connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), page,
                             [state, o, combo, refresh](int idx) {
                                 state->insert(o.id, combo->itemData(idx).toString());
                                 if (*refresh) (*refresh)();
                             });
            rl->addWidget(combo);
            if (!o.hint.isEmpty()) rl->addWidget(lmLabel(o.hint, "dim"));
        }
        rl->addStretch(1);
        cfl->addWidget(wrow);
        visRows->append({o, wrow});
    }

    auto *sum = new QHBoxLayout;
    auto *sizeL = lmLabel(QString(), "dim");
    auto *gpuL = lmLabel(QString(), "dim");
    auto *speedL = lmLabel(QString(), "dim");
    sum->addWidget(sizeL);
    sum->addWidget(gpuL);
    sum->addWidget(speedL);
    sum->addStretch(1);
    lay->addLayout(sum);

    struct AssetRow {
        QString id;
        QLabel *size = nullptr;
        QLabel *source = nullptr;
        QLabel *state = nullptr;
        QPushButton *btn = nullptr;
        QWidget *w = nullptr;
    };
    auto arows = std::make_shared<QVector<AssetRow>>();
    auto *assetBoxW = new QWidget;
    auto *assetBox = new QVBoxLayout(assetBoxW);
    assetBox->setContentsMargins(0, 0, 0, 0);
    assetBox->setSpacing(6);
    for (const McAsset &a : m.assets) {
        auto *w = new QWidget;
        auto *hl = new QHBoxLayout(w);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->setSpacing(8);
        hl->addWidget(lmLabel(a.label.isEmpty() ? a.id : trs(a.label)), 2);
        auto *sizeL2 = lmLabel(QString(), "dim");
        hl->addWidget(sizeL2, 1);
        auto *srcL2 = lmLabel(QString(), "dim");
        hl->addWidget(srcL2, 1);
        auto *stL = lmLabel(QString(), "dim");
        hl->addWidget(stL, 2);
        auto *btn = new QPushButton(T("下载"));
        hl->addWidget(btn);
        assetBox->addWidget(w);
        QObject::connect(btn, &QPushButton::clicked, page, [this, page, mp, state, a, btn, stL, refresh]() {
            const McModel &mm = *mp;
            const QString rel = mcAssetRelPath(mm, a, *state);
            const QString full = QDir(m_modelsDir).filePath(rel);
            lmStartDownload(page, full, sourceUrl(mm, rel), mcAssetBytes(mm, a, *state), stL, btn, refresh);
        });
        arows->append({a.id, sizeL2, srcL2, stL, btn, w});
    }
    lay->addWidget(assetBoxW);

    auto *status = lmLabel(QString(), "dim");
    status->setWordWrap(true);
    auto *apply = new QPushButton(T("应用并重启服务…"));
    apply->setEnabled(false);
    auto *footer = new QHBoxLayout;
    footer->addWidget(status, 2);
    footer->addStretch(1);
    footer->addWidget(apply);
    lay->addLayout(footer);

    *refresh = [this, mp, state, visRows, arows, assetBoxW, sizeL, gpuL, speedL, status, apply]() {
        const McModel &mm = *mp;
        for (const auto &pr : *visRows)
            pr.second->setVisible(mcOptionVisible(pr.first, *state));

        const McDeny *d = mcDenyFor(mm, *state);
        // 黑名单组合：不显示资产列表，整块换成不可用原因与建议。
        assetBoxW->setVisible(!d);

        qint64 total = 0;
        for (const McAsset &a : mcActiveAssets(mm, *state)) {
            if (!a.modelPart) continue;
            total += mcAssetBytes(mm, a, *state);
        }
        sizeL->setText(T("模型文件 %1").arg(lmSize(total)));
        const McRun *r = mcRunFor(mm, *state);
        gpuL->setText(r && r->hasGpu ? QStringLiteral("GPU %1").arg(QString::number(r->gpuGiB, 'f', 1) + QStringLiteral(" GiB"))
                                     : T("GPU 占用未测"));
        speedL->setText(r && r->hasSpeed ? QStringLiteral("1M %1 / %2 t/s").arg(r->prompt, 0, 'f', 1).arg(r->gen, 0, 'f', 1)
                                         : T("1M 速度未测"));

        if (!d) {
            for (AssetRow &ar : *arows) {
                bool active = false;
                for (const McAsset &a : mcActiveAssets(mm, *state)) {
                    if (a.id != ar.id) continue;
                    active = true;
                    const qint64 want = mcAssetBytes(mm, a, *state);
                    const QFileInfo fi(QDir(m_modelsDir).filePath(mcAssetRelPath(mm, a, *state)));
                    ar.size->setText(lmSize(want));
                    ar.source->setText(sourceName(m_sourceId));
                    if (fi.exists() && fi.size() == want) {
                        ar.state->setText(T("已校验"));
                        ar.btn->setVisible(false);
                    } else if (ar.btn->isEnabled()) {
                        ar.state->setText(fi.exists() ? T("大小不符") : T("未下载"));
                        ar.btn->setVisible(true);
                        ar.btn->setText(T("下载"));
                    }
                    break;
                }
                ar.w->setVisible(active);  /* 活动行也要重新显示：取消「禁用视觉塔」后要能回来 */
            }
        }

        if (d) {
            status->setText(trs(d->reason) + (d->advice.isEmpty() ? QString() : QStringLiteral(" — ") + trs(d->advice)));
            apply->setEnabled(false);
            return;
        }
        if (!r) {
            status->setText(trs(mm.unverifiedReason) + (mm.unverifiedAdvice.isEmpty() ? QString() : QStringLiteral(" — ") + trs(mm.unverifiedAdvice)));
            apply->setEnabled(false);
            return;
        }
        int missing = 0;
        for (const McAsset &a : mcActiveAssets(mm, *state)) {
            const QFileInfo fi(QDir(m_modelsDir).filePath(mcAssetRelPath(mm, a, *state)));
            if (!fi.exists() || fi.size() != mcAssetBytes(mm, a, *state)) ++missing;
        }
        if (missing > 0) {
            status->setText(T("资产未就绪：还缺 %1 个文件").arg(missing));
            apply->setEnabled(false);
            return;
        }
        status->setText(T("可以应用"));
        apply->setEnabled(true);
    };
    m_subpageRefresh.append([refresh]() { if (refresh && *refresh) (*refresh)(); });

    QObject::connect(apply, &QPushButton::clicked, page, [this, mp, state]() {
        if (onApply) onApply(mp->id, *state);
    });

    (*refresh)();
    return page;
}

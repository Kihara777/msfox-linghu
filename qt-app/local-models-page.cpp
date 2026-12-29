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
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>
#include <memory>

static QLabel *lmLabel(const QString &t, const char *cls = nullptr)
{
    auto *l = new QLabel(t);
    l->setTextFormat(Qt::PlainText);
    if (cls) l->setObjectName(cls);
    return l;
}

static QString lmGiB(qint64 bytes)
{
    return QStringLiteral("%1 GiB").arg(double(bytes) / 1073741824.0, 0, 'f', 2);
}

LocalModelsPage::LocalModelsPage(const QString &catalogPath, const QString &modelsDir, QWidget *parent)
    : QWidget(parent), m_modelsDir(modelsDir)
{
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(30, 16, 30, 16);
    lay->setSpacing(12);

    auto *head = new QHBoxLayout;
    auto *back = new QPushButton(T("返回"));
    QObject::connect(back, &QPushButton::clicked, this, [this]() { if (onBack) onBack(); });
    head->addWidget(back);
    head->addWidget(lmLabel(T("本地模型"), "title"));
    head->addStretch(1);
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

    const McCatalog cat = mcLoad(catalogPath);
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
        rl->addWidget(lmLabel(o.label, "dim"));
        if (o.kind == QStringLiteral("switch")) {
            auto *cb = new QCheckBox;
            cb->setChecked(state->value(o.id).toBool());
            cb->setAccessibleName(o.label);
            QObject::connect(cb, &QCheckBox::toggled, page, [state, o, refresh](bool on) {
                state->insert(o.id, on);
                if (*refresh) (*refresh)();
            });
            rl->addWidget(cb);
            if (!o.hint.isEmpty()) rl->addWidget(lmLabel(o.hint, "dim"));
        } else {
            auto *combo = new QComboBox;
            for (const QJsonValue &cv : o.choices) {
                const QJsonObject c = cv.toObject();
                const QString val = c.value(QStringLiteral("value")).toString();
                const QString lbl = c.value(QStringLiteral("label")).toString(val);
                combo->addItem(lbl, val);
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
        QLabel *state = nullptr;
        QWidget *w = nullptr;
    };
    auto arows = std::make_shared<QVector<AssetRow>>();
    auto *assetBox = new QVBoxLayout;
    for (const McAsset &a : m.assets) {
        auto *w = new QWidget;
        auto *hl = new QHBoxLayout(w);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->addWidget(lmLabel(a.label.isEmpty() ? a.id : a.label), 2);
        auto *st = lmLabel(QString(), "dim");
        hl->addWidget(st, 1);
        hl->addStretch(1);
        assetBox->addWidget(w);
        arows->append({a.id, st, w});
    }
    lay->addLayout(assetBox);

    auto *status = lmLabel(QString(), "dim");
    status->setWordWrap(true);
    auto *apply = new QPushButton(T("应用并重启服务…"));
    apply->setEnabled(false);
    auto *footer = new QHBoxLayout;
    footer->addWidget(status, 2);
    footer->addStretch(1);
    footer->addWidget(apply);
    lay->addLayout(footer);

    *refresh = [mp, state, visRows, arows, sizeL, gpuL, speedL, status, apply, modelsDir = m_modelsDir]() {
        const McModel &m = *mp;
        for (const auto &pr : *visRows)
            pr.second->setVisible(mcOptionVisible(pr.first, *state));

        qint64 total = 0;
        for (const McAsset &a : mcActiveAssets(m, *state)) {
            if (!a.modelPart) continue;
            total += mcAssetBytes(m, a, *state);
        }
        sizeL->setText(T("模型文件 %1").arg(lmGiB(total)));
        const McRun *r = mcRunFor(m, *state);
        gpuL->setText(r && r->hasGpu ? QStringLiteral("GPU %1").arg(QString::number(r->gpuGiB, 'f', 1) + QStringLiteral(" GiB"))
                                     : T("GPU 占用未测"));
        speedL->setText(r && r->hasSpeed ? QStringLiteral("1M %1 / %2 t/s").arg(r->prompt, 0, 'f', 1).arg(r->gen, 0, 'f', 1)
                                         : T("1M 速度未测"));

        for (AssetRow &ar : *arows) {
            bool active = false;
            QString stxt;
            for (const McAsset &a : mcActiveAssets(m, *state)) {
                if (a.id != ar.id) continue;
                active = true;
                const QFileInfo fi(QDir(modelsDir).filePath(mcAssetRelPath(m, a, *state)));
                const qint64 want = mcAssetBytes(m, a, *state);
                if (fi.exists() && fi.size() == want) stxt = T("已校验");
                else if (fi.exists()) stxt = T("大小不符");
                else stxt = T("未下载");
                break;
            }
            ar.w->setVisible(active);
            if (active && ar.state) ar.state->setText(stxt);
        }

        const McDeny *d = mcDenyFor(m, *state);
        if (d) {
            status->setText(d->reason + (d->advice.isEmpty() ? QString() : QStringLiteral(" — ") + d->advice));
            apply->setEnabled(false);
            return;
        }
        if (!r) {
            status->setText(m.unverifiedReason + (m.unverifiedAdvice.isEmpty() ? QString() : QStringLiteral(" — ") + m.unverifiedAdvice));
            apply->setEnabled(false);
            return;
        }
        int missing = 0;
        for (const McAsset &a : mcActiveAssets(m, *state)) {
            const QFileInfo fi(QDir(modelsDir).filePath(mcAssetRelPath(m, a, *state)));
            if (!fi.exists() || fi.size() != mcAssetBytes(m, a, *state)) ++missing;
        }
        if (missing > 0) {
            status->setText(T("资产未就绪：还缺 %1 个文件").arg(missing));
            apply->setEnabled(false);
            return;
        }
        status->setText(T("可以应用"));
        apply->setEnabled(true);
    };

    QObject::connect(apply, &QPushButton::clicked, page, [this, mp, state]() {
        if (onApply) onApply(mp->id, *state);
    });

    (*refresh)();
    return page;
}

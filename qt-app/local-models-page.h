// SPDX-License-Identifier: LicenseRef-MITNC-1.1
// 「本地模型」页：schema 驱动的多模型配置器（官方预设 + models-catalog 动态标签）。
#pragma once
#include "models-catalog.h"

#include <QJsonObject>
#include <QWidget>
#include <functional>

class QLabel;
class QTabWidget;

class LocalModelsPage : public QWidget {
public:
    LocalModelsPage(const QString &catalogPath, const QString &modelsDir, QWidget *parent = nullptr);
    std::function<void()> onBack;
    // 应用当前组合（由 main 接后端重启服务）。
    std::function<void(const QString &modelId, const QJsonObject &state)> onApply;
    void setOfficialWidget(QWidget *w);
    void setTabIndex(int i);
    void setStatusText(const QString &t);
    QString statusText() const;

private:
    QWidget *buildModelPage(const McCatalog &cat, const McModel &m);
    QString sourceName(const QString &id) const;
    QString sourceUrl(const McModel &m, const QString &rel) const;

    QTabWidget *m_tabs = nullptr;
    QLabel *m_status = nullptr;
    QString m_modelsDir;
    QString m_sourceId;
    QVector<McSource> m_sources;
    QVector<std::function<void()>> m_subpageRefresh; // 下载源变更时刷新各模型页
};

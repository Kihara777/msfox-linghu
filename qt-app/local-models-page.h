// SPDX-License-Identifier: LicenseRef-MITNC-1.1
// 「本地模型」页：schema 驱动的多模型配置器（官方预设 + models-catalog 动态标签）。
#pragma once
#include <QJsonObject>
#include <QWidget>
#include <functional>

class QLabel;
class QTabWidget;
struct McCatalog;
struct McModel;

class LocalModelsPage : public QWidget {
public:
    LocalModelsPage(const QString &catalogPath, const QString &modelsDir, QWidget *parent = nullptr);
    std::function<void()> onBack;
    // 应用当前组合（由 main 接后端重启服务）。
    std::function<void(const QString &modelId, const QJsonObject &state)> onApply;
    void setOfficialWidget(QWidget *w);
    void setTabIndex(int i);

private:
    QWidget *buildModelPage(const McCatalog &cat, const McModel &m);
    QTabWidget *m_tabs = nullptr;
    QLabel *m_status = nullptr;
    QString m_modelsDir;
};

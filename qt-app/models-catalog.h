// SPDX-License-Identifier: LicenseRef-MITNC-1.1
// 模型适配清单（models-catalog.json）的加载与组合求值。
// schema 见 docs / design-output/linghu-models-v2.json（schemaVersion 1）。
#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QVector>

struct McSource {
    QString id, name, urlTemplate;
};

struct McAsset {
    QString id, label, path, bytesFrom, key;
    qint64 bytes = 0;          // bytesFrom 为空时使用
    bool modelPart = false;
    QJsonObject when;          // 为空 = 始终需要
};

struct McDeny {
    QJsonObject when;
    QString reason, advice, error;
};

struct McOption {
    QString id, label, hint, kind, exclusive;
    QJsonValue defaultVal;
    QJsonObject visibleIf;
    QJsonArray choices;
    QStringList args, onArgs, offArgs;
};

struct McPreset {
    QString label;
    QJsonObject set;
};

struct McRun {                  // 一条 1M 实测（when 匹配即视为已验证可加载）
    QJsonObject when;
    bool hasGpu = false;
    double gpuGiB = 0;
    bool hasSpeed = false;
    double prompt = 0, gen = 0;
};

struct McModel {
    QString id, name, description, provenance;
    bool demo = false;
    QJsonObject repos;          // sourceId -> {repo, ref, missing{}}
    QStringList baseArgs;
    QVector<McOption> options;
    QVector<McPreset> presets;
    QVector<McDeny> deny;
    QString unverifiedReason, unverifiedAdvice;
    QVector<McAsset> assets;
    QString measureTitle, measureNote;
    QVector<McRun> runs;
    QJsonObject samplingPresets; // name -> argv array（thinking / instruct）
    QJsonArray shortBench;      // [[quant, pp128, tg32], ...]
};

struct McCatalog {
    int schemaVersion = 0;
    QString locale;
    QVector<McSource> sources;
    QVector<McModel> models;
    QString error;
    bool ok() const { return error.isEmpty(); }

    const McModel *model(const QString &id) const;
    const McSource *source(const QString &id) const;
};

// 读取并解析；失败时 cat.error 非空。
McCatalog mcLoad(const QString &path);

// 某模型的默认状态（option id -> 默认值，QJsonValue 类型为 bool / string）。
QJsonObject mcDefaultState(const McModel &m);

// 条件匹配：when 里每个 key 都要在 state 中存在且相等（when 值为数组时任意一个相等即可）。
bool mcWhenMatches(const QJsonObject &when, const QJsonObject &state);

// 选项在该状态下是否可见（visibleIf 为空 = 始终可见）。
bool mcOptionVisible(const McOption &opt, const QJsonObject &state);

// 当前状态下需要的资产（when 为空或匹配）。
QVector<McAsset> mcActiveAssets(const McModel &m, const QJsonObject &state);

// 把 path 模板里的 {optionId} 替换为状态值（bool 用 "true"/"false"）。
QString mcAssetRelPath(const McModel &m, const McAsset &a, const QJsonObject &state);

// 资产字节数：bytesFrom 指定 option 时取该 option 选中项里的 bytes 字段，否则用 a.bytes。
qint64 mcAssetBytes(const McModel &m, const McAsset &a, const QJsonObject &state);

// 命中黑名单时返回第一条；none = nullptr。
const McDeny *mcDenyFor(const McModel &m, const QJsonObject &state);

// 命中实测记录时返回第一条；无记录 = nullptr（调用方按「未验证」处理）。
const McRun *mcRunFor(const McModel &m, const QJsonObject &state);

// 资产 URL：按 source 的 url 模板 + repos[sourceId].repo/ref 拼出来。
QString mcSourceUrl(const McCatalog &cat, const McModel &m, const QString &sourceId, const QString &relPath);

// 生成 llama.cpp 参数数组（不含采样参数）。modelsDir 为本地模型根目录，用于 {asset:xxx} 整条路径。
QStringList mcArgs(const McModel &m, const QJsonObject &state, const QString &modelsDir);

// 采样参数：按当前选择的 option 的 choice.sampling 去查 samplingPresets[name]。
QStringList mcSamplingArgs(const McModel &m, const QJsonObject &state);

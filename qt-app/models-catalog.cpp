// SPDX-License-Identifier: LicenseRef-MITNC-1.1
#include "models-catalog.h"

#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <functional>

const McModel *McCatalog::model(const QString &id) const
{
    for (const McModel &m : models)
        if (m.id == id) return &m;
    return nullptr;
}

const McSource *McCatalog::source(const QString &id) const
{
    for (const McSource &s : sources)
        if (s.id == id) return &s;
    return nullptr;
}

static QStringList mcToStringList(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &x : v.toArray()) out.append(x.toString());
    return out;
}

McCatalog mcLoad(const QString &path)
{
    McCatalog cat;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        cat.error = QStringLiteral("cannot open %1").arg(path);
        return cat;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        cat.error = QStringLiteral("parse error: %1").arg(pe.errorString());
        return cat;
    }
    const QJsonObject root = doc.object();
    cat.schemaVersion = root.value(QStringLiteral("schemaVersion")).toInt();
    cat.locale = root.value(QStringLiteral("locale")).toString();

    for (const QJsonValue &sv : root.value(QStringLiteral("sources")).toArray()) {
        const QJsonObject o = sv.toObject();
        McSource s;
        s.id = o.value(QStringLiteral("id")).toString();
        s.name = o.value(QStringLiteral("name")).toString();
        s.urlTemplate = o.value(QStringLiteral("url")).toString();
        if (!s.id.isEmpty()) cat.sources.append(s);
    }

    for (const QJsonValue &mv : root.value(QStringLiteral("models")).toArray()) {
        const QJsonObject o = mv.toObject();
        McModel m;
        m.id = o.value(QStringLiteral("id")).toString();
        m.name = o.value(QStringLiteral("name")).toString();
        m.description = o.value(QStringLiteral("description")).toString();
        m.provenance = o.value(QStringLiteral("provenance")).toString();
        m.demo = o.value(QStringLiteral("demo")).toBool(false);
        m.repos = o.value(QStringLiteral("repos")).toObject();
        m.baseArgs = mcToStringList(o.value(QStringLiteral("baseArgs")));

        for (const QJsonValue &ov : o.value(QStringLiteral("options")).toArray()) {
            const QJsonObject oo = ov.toObject();
            McOption opt;
            opt.id = oo.value(QStringLiteral("id")).toString();
            opt.label = oo.value(QStringLiteral("label")).toString();
            opt.hint = oo.value(QStringLiteral("hint")).toString();
            opt.kind = oo.value(QStringLiteral("kind")).toString();
            opt.exclusive = oo.value(QStringLiteral("exclusive")).toString();
            opt.defaultVal = oo.value(QStringLiteral("default"));
            opt.visibleIf = oo.value(QStringLiteral("visibleIf")).toObject();
            opt.choices = oo.value(QStringLiteral("choices")).toArray();
            opt.args = mcToStringList(oo.value(QStringLiteral("args")));
            opt.onArgs = mcToStringList(oo.value(QStringLiteral("on")));
            opt.offArgs = mcToStringList(oo.value(QStringLiteral("off")));
            if (!opt.id.isEmpty()) m.options.append(opt);
        }
        for (const QJsonValue &pv : o.value(QStringLiteral("presets")).toArray()) {
            const QJsonObject po = pv.toObject();
            McPreset pr;
            pr.label = po.value(QStringLiteral("label")).toString();
            pr.set = po.value(QStringLiteral("set")).toObject();
            m.presets.append(pr);
        }
        for (const QJsonValue &dv : o.value(QStringLiteral("deny")).toArray()) {
            const QJsonObject d = dv.toObject();
            McDeny dny;
            dny.when = d.value(QStringLiteral("when")).toObject();
            dny.reason = d.value(QStringLiteral("reason")).toString();
            dny.advice = d.value(QStringLiteral("advice")).toString();
            dny.error = d.value(QStringLiteral("error")).toString();
            m.deny.append(dny);
        }
        const QJsonObject uv = o.value(QStringLiteral("unverified")).toObject();
        m.unverifiedReason = uv.value(QStringLiteral("reason")).toString();
        m.unverifiedAdvice = uv.value(QStringLiteral("advice")).toString();

        for (const QJsonValue &av : o.value(QStringLiteral("assets")).toArray()) {
            const QJsonObject ao = av.toObject();
            McAsset a;
            a.id = ao.value(QStringLiteral("id")).toString();
            a.label = ao.value(QStringLiteral("label")).toString();
            a.path = ao.value(QStringLiteral("path")).toString();
            a.bytesFrom = ao.value(QStringLiteral("bytesFrom")).toString();
            a.key = ao.value(QStringLiteral("key")).toString();
            a.bytes = qint64(ao.value(QStringLiteral("bytes")).toDouble());
            a.modelPart = ao.value(QStringLiteral("modelPart")).toBool(false);
            a.when = ao.value(QStringLiteral("when")).toObject();
            if (!a.id.isEmpty()) m.assets.append(a);
        }

        const QJsonObject meas = o.value(QStringLiteral("measurements")).toObject();
        m.measureTitle = meas.value(QStringLiteral("title")).toString();
        m.measureNote = meas.value(QStringLiteral("note")).toString();
        for (const QJsonValue &rv : meas.value(QStringLiteral("runs")).toArray()) {
            const QJsonObject ro = rv.toObject();
            McRun r;
            r.when = ro.value(QStringLiteral("when")).toObject();
            if (ro.contains(QStringLiteral("gpuGiB"))) {
                r.hasGpu = true;
                r.gpuGiB = ro.value(QStringLiteral("gpuGiB")).toDouble();
            }
            if (ro.contains(QStringLiteral("prompt")) || ro.contains(QStringLiteral("gen"))) {
                r.hasSpeed = true;
                r.prompt = ro.value(QStringLiteral("prompt")).toDouble();
                r.gen = ro.value(QStringLiteral("gen")).toDouble();
            }
            m.runs.append(r);
        }
        m.shortBench = meas.value(QStringLiteral("short")).toArray();
        m.samplingPresets = o.value(QStringLiteral("samplingPresets")).toObject();
        cat.models.append(m);
    }
    return cat;
}

QJsonObject mcDefaultState(const McModel &m)
{
    QJsonObject s;
    for (const McOption &o : m.options) s.insert(o.id, o.defaultVal);
    return s;
}

static bool mcValueMatches(const QJsonValue &want, const QJsonValue &have)
{
    if (want.isArray()) {
        for (const QJsonValue &v : want.toArray())
            if (mcValueMatches(v, have)) return true;
        return false;
    }
    return want == have;
}

bool mcWhenMatches(const QJsonObject &when, const QJsonObject &state)
{
    for (auto it = when.begin(); it != when.end(); ++it) {
        if (!state.contains(it.key())) return false;
        if (!mcValueMatches(it.value(), state.value(it.key()))) return false;
    }
    return true;
}

bool mcOptionVisible(const McOption &opt, const QJsonObject &state)
{
    return opt.visibleIf.isEmpty() || mcWhenMatches(opt.visibleIf, state);
}

QVector<McAsset> mcActiveAssets(const McModel &m, const QJsonObject &state)
{
    QVector<McAsset> out;
    for (const McAsset &a : m.assets)
        if (a.when.isEmpty() || mcWhenMatches(a.when, state)) out.append(a);
    return out;
}

static QString mcSubst(const QString &tpl, const QJsonObject &state,
                       const std::function<QString(const QString &)> &assetLookup)
{
    static const QRegularExpression re(QStringLiteral("\\{([^}]*)\\}"));
    QString out;
    int last = 0;
    auto it = re.globalMatch(tpl);
    while (it.hasNext()) {
        const QRegularExpressionMatch mm = it.next();
        out += tpl.mid(last, mm.capturedStart() - last);
        const QString key = mm.captured(1);
        if (key.startsWith(QStringLiteral("asset:"))) {
            out += assetLookup(key.mid(6));
        } else {
            const QJsonValue v = state.value(key);
            if (v.isString()) out += v.toString();
            else if (v.isBool()) out += v.toBool() ? QStringLiteral("true") : QStringLiteral("false");
            else if (v.isDouble()) out += QString::number(v.toDouble());
            else out += mm.captured(0);
        }
        last = mm.capturedEnd();
    }
    out += tpl.mid(last);
    return out;
}

QString mcAssetRelPath(const McModel &m, const McAsset &a, const QJsonObject &state)
{
    return mcSubst(a.path, state, [&](const QString &) { return QString(); });
}

qint64 mcAssetBytes(const McModel &m, const McAsset &a, const QJsonObject &state)
{
    if (!a.bytesFrom.isEmpty()) {
        const QString sel = state.value(a.bytesFrom).toString();
        for (const McOption &o : m.options) {
            if (o.id != a.bytesFrom) continue;
            for (const QJsonValue &cv : o.choices) {
                const QJsonObject co = cv.toObject();
                if (co.value(QStringLiteral("value")).toString() == sel)
                    return qint64(co.value(QStringLiteral("bytes")).toDouble());
            }
        }
        return 0;
    }
    return a.bytes;
}

const McDeny *mcDenyFor(const McModel &m, const QJsonObject &state)
{
    for (const McDeny &d : m.deny)
        if (mcWhenMatches(d.when, state)) return &d;
    return nullptr;
}

const McRun *mcRunFor(const McModel &m, const QJsonObject &state)
{
    for (const McRun &r : m.runs)
        if (mcWhenMatches(r.when, state)) return &r;
    return nullptr;
}

QString mcSourceUrl(const McCatalog &cat, const McModel &m, const QString &sourceId, const QString &relPath)
{
    const McSource *s = cat.source(sourceId);
    if (!s) return QString();
    const QJsonObject ro = m.repos.value(sourceId).toObject();
    QString u = s->urlTemplate;
    u.replace(QStringLiteral("{repo}"), ro.value(QStringLiteral("repo")).toString());
    u.replace(QStringLiteral("{ref}"), ro.value(QStringLiteral("ref")).toString());
    u.replace(QStringLiteral("{path}"), relPath);
    return u;
}

QStringList mcArgs(const McModel &m, const QJsonObject &state, const QString &modelsDir)
{
    QStringList raw = m.baseArgs;
    for (const McOption &o : m.options) {
        const QJsonValue v = state.value(o.id);
        if (o.kind == QStringLiteral("switch")) {
            raw += v.toBool() ? o.onArgs : o.offArgs;
        } else {
            raw += o.args;
            for (const QJsonValue &cv : o.choices) {
                const QJsonObject c = cv.toObject();
                if (c.value(QStringLiteral("value")) != v) continue;
                raw += mcToStringList(c.value(QStringLiteral("args")));
                break;
            }
        }
    }
    auto assetLookup = [&](const QString &id) -> QString {
        for (const McAsset &a : mcActiveAssets(m, state)) {
            if (a.id != id) continue;
            const QString rel = mcAssetRelPath(m, a, state);
            return modelsDir.endsWith(QLatin1Char('/')) ? modelsDir + rel : modelsDir + QLatin1Char('/') + rel;
        }
        return QString();
    };
    QStringList out;
    for (const QString &a : raw) out.append(mcSubst(a, state, assetLookup));
    return out;
}

QStringList mcSamplingArgs(const McModel &m, const QJsonObject &state)
{
    for (const McOption &o : m.options) {
        const QJsonValue v = state.value(o.id);
        if (!v.isString()) continue;
        for (const QJsonValue &cv : o.choices) {
            const QJsonObject c = cv.toObject();
            if (c.value(QStringLiteral("value")) != v) continue;
            const QString s = c.value(QStringLiteral("sampling")).toString();
            if (!s.isEmpty()) {
                QStringList out;
                for (const QJsonValue &a : m.samplingPresets.value(s).toArray()) out << a.toString();
                return out;
            }
            break;
        }
    }
    return QStringList();
}

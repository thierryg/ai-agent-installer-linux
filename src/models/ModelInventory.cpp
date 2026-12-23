// SPDX-License-Identifier: MIT
#include "models/ModelInventory.h"

#include "core/FileUtil.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>

namespace aam {
namespace {
QString isoTime(const QFileInfo& info) { return info.lastModified().toUTC().toString(Qt::ISODate); }
} // namespace

void ModelInventory::scanOllama(const QString& root, std::vector<LocalModel>& out) const {
    // manifests/<registry>/<namespace>/<model>/<tag>
    const QDir manifests(root + "/manifests");
    QDirIterator it(manifests.path(), QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info(it.next());
        const QStringList parts = manifests.relativeFilePath(info.filePath()).split(u'/');
        const auto manifest = readJsonObject(info.filePath());
        if (parts.size() < 3 || !manifest)
            continue;
        qint64 size = 0;
        for (const QJsonValue& layer : manifest->value("layers").toArray())
            size += static_cast<qint64>(layer.toObject().value("size").toDouble());
        const QString space = parts[parts.size() - 3];
        const QString model = parts[parts.size() - 2];
        out.push_back({"Ollama", space == u"library" ? model : space + u'/' + model, parts.last(), isoTime(info), size, info.filePath()});
    }
}

void ModelInventory::scanHuggingFace(const QString& root, std::vector<LocalModel>& out) const {
    for (const QFileInfo& repo : QDir(root).entryInfoList({"models--*"}, QDir::Dirs)) {
        const QString name = repo.fileName().mid(8).replace(QStringLiteral("--"), QStringLiteral("/"));
        for (const QFileInfo& snapshot : QDir(repo.filePath() + "/snapshots").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            qint64 size = 0;
            QDirIterator it(snapshot.filePath(), QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                it.next();
                size += QFileInfo(it.fileInfo().canonicalFilePath()).size();
            }
            if (size > 0)
                out.push_back({"Hugging Face", name, snapshot.fileName().left(12), isoTime(snapshot), size, snapshot.filePath()});
        }
    }
}

void ModelInventory::scanGguf(const QString& root, const QString& engine, std::vector<LocalModel>& out) const {
    static const QRegularExpression quantization(QStringLiteral("(?i)[-.](i?q\\d[\\w]*|f16|f32|bf16)$"));
    QDirIterator it(root, {"*.gguf"}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info(it.next());
        const QString base = info.completeBaseName();
        const auto match = quantization.match(base);
        out.push_back({engine, match.hasMatch() ? base.left(match.capturedStart()) : base, match.captured(1), isoTime(info), info.size(), info.filePath()});
    }
}

std::vector<LocalModel> ModelInventory::scan() const {
    std::vector<LocalModel> models;
    const QString ollama = qEnvironmentVariable("OLLAMA_MODELS");
    for (const QString& root : {ollama, m_home + "/.ollama/models", QStringLiteral("/usr/share/ollama/.ollama/models")})
        if (!root.isEmpty())
            scanOllama(root, models);
    const QString hub = qEnvironmentVariable("HF_HOME");
    scanHuggingFace(hub.isEmpty() ? m_home + "/.cache/huggingface/hub" : hub + "/hub", models);
    scanGguf(m_home + "/.lmstudio/models", "LM Studio", models);
    scanGguf(m_home + "/.cache/llama.cpp", "llama.cpp", models);
    scanGguf(m_home + "/models", "GGUF file", models);
    std::ranges::sort(models, [](const LocalModel& a, const LocalModel& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return models;
}

} // namespace aam

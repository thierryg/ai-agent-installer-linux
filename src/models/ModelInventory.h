// SPDX-License-Identifier: MIT
/// @file ModelInventory.h
/// @brief Lists the model weights stored on this computer.
#pragma once

#include "core/Error.h"

#include <QString>
#include <vector>

namespace aam {

struct LocalModel {
    QString engine;      ///< "Ollama", "Hugging Face", "LM Studio" or "GGUF file".
    QString name;
    QString version;     ///< Tag, revision or quantization.
    QString installedAt; ///< ISO 8601, UTC.
    qint64 sizeBytes{0};
    QString path;
};

class ModelInventory {
public:
    explicit ModelInventory(QString home) : m_home(std::move(home)) {}

    /// Reads the on-disk stores directly: the engines do not need to run.
    [[nodiscard]] std::vector<LocalModel> scan() const;

private:
    void scanOllama(const QString& root, std::vector<LocalModel>& out) const;
    void scanHuggingFace(const QString& root, std::vector<LocalModel>& out) const;
    void scanGguf(const QString& root, const QString& engine, std::vector<LocalModel>& out) const;
    QString m_home;
};

} // namespace aam

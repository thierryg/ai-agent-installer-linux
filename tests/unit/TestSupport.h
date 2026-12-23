// SPDX-License-Identifier: MIT
/// @file TestSupport.h
/// @brief Fakes and helpers. No test touches the network, the keyring or the real home directory.
#pragma once

#include "agents/AgentManager.h"
#include "core/FileUtil.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <functional>
#include <gtest/gtest.h>

namespace aam {
inline void PrintTo(const Error& error, std::ostream* os) { *os << error.describe().toStdString(); }
} // namespace aam
inline void PrintTo(const QString& text, std::ostream* os) { *os << '"' << text.toStdString() << '"'; }

namespace aam::test {

#define ASSERT_OK(expression)                                                                      \
    do {                                                                                           \
        const auto& result_ = (expression);                                                        \
        ASSERT_TRUE(result_.has_value()) << result_.error().describe().toStdString();              \
    } while (false)
#define EXPECT_ERROR(expression, expected)                                                         \
    do {                                                                                           \
        const auto& result_ = (expression);                                                        \
        ASSERT_FALSE(result_.has_value());                                                         \
        EXPECT_EQ(result_.error().code, expected) << result_.error().describe().toStdString();     \
    } while (false)

/// Records the commands and answers through a handler.
class FakeRunner final : public IProcessRunner {
public:
    using Handler = std::function<Result<ProcessOutput>(const Command&)>;
    Handler handler = [](const Command&) { return ProcessOutput{}; };
    QHash<QString, QString> executables;
    std::vector<Command> commands;

    Result<ProcessOutput> run(const Command& command, const TaskContext& = {}) override {
        commands.push_back(command);
        return handler(command);
    }
    QString findExecutable(const QString& program, const QStringList& extra = {}) const override {
        for (const QString& directory : extra)
            if (QFileInfo(directory + u'/' + program).isExecutable())
                return directory + u'/' + program;
        return executables.value(program);
    }
    [[nodiscard]] bool ran(const QString& fragment) const {
        for (const Command& command : commands)
            if (command.display().contains(fragment))
                return true;
        return false;
    }
};

/// Serves canned documents by URL prefix.
class FakeHttp final : public IHttpClient {
public:
    QHash<QString, QByteArray> documents;
    std::vector<QUrl> requests;
    Headers lastHeaders;

    Result<QByteArray> get(const QUrl& url, const TaskContext& = {}, const Headers& headers = {}) override {
        requests.push_back(url);
        lastHeaders = headers;
        for (auto it = documents.cbegin(); it != documents.cend(); ++it)
            if (url.toString().startsWith(it.key()))
                return *it;
        return fail(ErrorCode::NotFound, "no such document", url.toString());
    }
    Status download(const QUrl& url, const QString& path, const QString&, const TaskContext& = {}) override {
        const auto data = get(url);
        return data ? writeFile(path, *data) : Status(std::unexpected(data.error()));
    }
};

inline void makeExecutable(const QString& path, const QByteArray& content = "#!/bin/sh\n") {
    ASSERT_TRUE(writeFile(path, content).has_value());
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}

/// Temporary home directory with the production catalog.
class HomeTest : public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(directory.isValid());
        paths = Paths::under(directory.path());
        auto loaded = Catalog::load(QStringLiteral(AAM_SOURCE_DIR "/catalog"));
        ASSERT_OK(loaded);
        catalog = std::move(*loaded);
    }
    [[nodiscard]] QString home(const QString& relative = {}) const { return directory.path() + (relative.isEmpty() ? QString() : u'/' + relative); }
    void put(const QString& relative, const QByteArray& content) const { ASSERT_OK(writeFile(home(relative), content)); }
    [[nodiscard]] QByteArray get(const QString& relative) const { return readFile(home(relative)).value_or("<missing>"); }
    [[nodiscard]] const Product& product(const char* id) const { return *catalog.product(QLatin1String(id)); }

    QTemporaryDir directory;
    Paths paths;
    Catalog catalog;
};

} // namespace aam::test

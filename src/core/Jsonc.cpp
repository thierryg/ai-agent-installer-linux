// SPDX-License-Identifier: MIT
#include "core/Jsonc.h"

#include "core/FileUtil.h"

#include <QFileInfo>
#include <QJsonDocument>

namespace aam::jsonc {
namespace {

/// Blanks comments and trailing commas with spaces, so that offsets stay identical.
QByteArray toStrictJson(const QByteArray& text) {
    QByteArray out = text;
    if (out.startsWith("\xEF\xBB\xBF"))
        out.replace(0, 3, "   ");
    qsizetype lastComma = -1;
    for (qsizetype i = 0; i < out.size(); ++i) {
        const char c = out[i];
        if (c == '"') {
            for (++i; i < out.size() && out[i] != '"'; ++i)
                if (out[i] == '\\')
                    ++i;
            lastComma = -1;
        } else if (c == '/' && i + 1 < out.size() && out[i + 1] == '/') {
            for (; i < out.size() && out[i] != '\n'; ++i)
                out[i] = ' ';
        } else if (c == '/' && i + 1 < out.size() && out[i + 1] == '*') {
            const qsizetype end = out.indexOf("*/", i + 2);
            const qsizetype stop = end < 0 ? out.size() : end + 2;
            for (; i < stop; ++i)
                if (out[i] != '\n')
                    out[i] = ' ';
            --i;
        } else if (c == ',') {
            lastComma = i;
        } else if (c == '}' || c == ']') {
            if (lastComma >= 0)
                out[lastComma] = ' ';
            lastComma = -1;
        } else if (!isspace(static_cast<unsigned char>(c))) {
            lastComma = -1;
        }
    }
    return out;
}

struct Member {
    QString key;
    qsizetype keyStart;
    qsizetype valueStart;
    qsizetype valueEnd; ///< One past the last byte.
};

/// Locates the top-level members of a valid strict document.
std::vector<Member> topLevelMembers(const QByteArray& json) {
    std::vector<Member> members;
    const auto skipString = [&](qsizetype i) {
        for (++i; i < json.size() && json[i] != '"'; ++i)
            if (json[i] == '\\')
                ++i;
        return i + 1;
    };
    const auto skipSpace = [&](qsizetype i) {
        while (i < json.size() && isspace(static_cast<unsigned char>(json[i])))
            ++i;
        return i;
    };
    qsizetype i = json.indexOf('{') + 1;
    while (true) {
        i = skipSpace(i);
        if (i >= json.size() || json[i] != '"')
            return members;
        Member member;
        member.keyStart = i;
        i = skipString(i);
        member.key = QJsonDocument::fromJson('[' + json.mid(member.keyStart, i - member.keyStart) + ']').array().at(0).toString();
        i = skipSpace(skipSpace(i) + 1); // Skips the colon.
        member.valueStart = i;
        int depth = 0;
        for (; i < json.size(); ++i) {
            const char c = json[i];
            if (c == '"') {
                i = skipString(i) - 1;
            } else if (c == '{' || c == '[') {
                ++depth;
            } else if (c == '}' || c == ']') {
                if (depth == 0)
                    break;
                --depth;
            } else if (c == ',' && depth == 0) {
                break;
            }
        }
        member.valueEnd = i;
        while (member.valueEnd > member.valueStart && isspace(static_cast<unsigned char>(json[member.valueEnd - 1])))
            --member.valueEnd;
        members.push_back(member);
        if (i >= json.size() || json[i] != ',')
            return members;
        ++i;
    }
}

/// Serialises @p value, indented to sit at depth one.
QByteArray render(const QJsonValue& value) {
    QByteArray text = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Indented).trimmed();
    text = text.mid(1, text.size() - 2).trimmed(); // Removes the wrapping array; content is at depth one.
    return text;
}

} // namespace

Result<QJsonObject> parse(const QByteArray& text) {
    const QByteArray strict = toStrictJson(text);
    if (strict.trimmed().isEmpty())
        return QJsonObject{};
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(strict, &error);
    if (error.error != QJsonParseError::NoError) {
        const auto line = strict.left(error.offset).count('\n') + 1;
        return fail(ErrorCode::Parse, QStringLiteral("Invalid JSON at line %1").arg(line), error.errorString());
    }
    if (!document.isObject())
        return fail(ErrorCode::Parse, QStringLiteral("A JSON object was expected"));
    return document.object();
}

Result<QByteArray> setMember(const QByteArray& text, const QString& key, const QJsonValue& value) {
    const auto parsed = parse(text);
    if (!parsed)
        return std::unexpected(parsed.error());
    const QByteArray strict = toStrictJson(text);
    const QByteArray quotedKey = render(key);
    if (strict.trimmed().isEmpty())
        return value.isUndefined() ? text : "{\n    " + quotedKey + ": " + render(value) + "\n}\n";

    const std::vector<Member> members = topLevelMembers(strict);
    QByteArray result = text;
    for (std::size_t i = 0; i < members.size(); ++i) {
        const Member& member = members[i];
        if (member.key != key)
            continue;
        if (!value.isUndefined())
            return result.replace(member.valueStart, member.valueEnd - member.valueStart, render(value));
        // Removal: also drop one separator, the following one or, for the last member, the previous one.
        if (i + 1 < members.size())
            return result.remove(member.keyStart, members[i + 1].keyStart - member.keyStart);
        const qsizetype start = i > 0 ? members[i - 1].valueEnd : member.keyStart;
        return result.remove(start, member.valueEnd - start);
    }
    if (value.isUndefined())
        return text;
    const QByteArray entry = "\n    " + quotedKey + ": " + render(value);
    if (members.empty())
        return result.insert(strict.indexOf('{') + 1, entry + '\n');
    return result.insert(members.back().valueEnd, ',' + entry);
}

Result<QJsonObject> readFileOrEmpty(const QString& path) {
    if (!QFileInfo::exists(path))
        return QJsonObject{};
    const auto data = readFile(path);
    if (!data)
        return std::unexpected(data.error());
    auto object = parse(*data);
    if (!object)
        object.error().detail.prepend(path + ": ");
    return object;
}

Status updateFile(const QString& path, const QString& key, const QJsonValue& value) {
    QByteArray text;
    if (QFileInfo::exists(path)) {
        const auto data = readFile(path);
        if (!data)
            return std::unexpected(data.error());
        text = *data;
    }
    const auto updated = setMember(text, key, value);
    if (!updated)
        return fail(updated.error().code, updated.error().message, path + ": " + updated.error().detail,
                    QStringLiteral("Fix the file in the editor, then retry"));
    if (*updated == text)
        return {};
    const bool ownerOnly = QFileInfo::exists(path) && !(QFileInfo(path).permissions() & QFile::ReadGroup);
    return writeFile(path, *updated, ownerOnly);
}

} // namespace aam::jsonc

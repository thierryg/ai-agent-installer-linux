// SPDX-License-Identifier: MIT
/// @file Session.h
/// @brief Vendor-neutral session model.
#pragma once

#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <vector>

namespace aam {

/// Token counters. `known` distinguishes "zero" from "not provided by the agent".
struct TokenUsage {
    qint64 input{0};      ///< Uncached input.
    qint64 output{0};     ///< Includes the reasoning tokens.
    qint64 cacheRead{0};
    qint64 cacheWrite{0};
    qint64 reasoning{0};  ///< Part of `output`.
    bool known{false};

    [[nodiscard]] qint64 total() const { return input + output + cacheRead + cacheWrite; }
    TokenUsage& operator+=(const TokenUsage& other) {
        input += other.input;
        output += other.output;
        cacheRead += other.cacheRead;
        cacheWrite += other.cacheWrite;
        reasoning += other.reasoning;
        known |= other.known;
        return *this;
    }
};

struct SessionMessage {
    QString role; ///< "user", "assistant" or "tool".
    QString text;
    qint64 timestamp{0}; ///< Milliseconds since the epoch, 0 when unknown.
};

/// One model response, or the closest unit the agent records.
struct SessionTurn {
    qint64 timestamp{0};
    QString model;
    QString effort; ///< Empty when the agent does not record it.
    TokenUsage usage;
};

struct Session {
    QString id;
    QString productId;
    QString parentId; ///< Set for a subagent.
    QString file;
    QString title;
    QString directory;
    QString branch;
    QString agentVersion;
    qint64 startedAt{0};
    qint64 endedAt{0};
    qint64 activeMs{0}; ///< Time between consecutive events, pauses above five minutes excluded.
    std::vector<SessionMessage> messages;
    std::vector<SessionTurn> turns;
    QHash<QString, int> tools;
    QSet<QString> files; ///< Files modified by the agent.

    /// Extends the session interval with an event.
    void touch(qint64 timestamp);
    [[nodiscard]] TokenUsage usage() const;
    [[nodiscard]] QStringList models() const;
    [[nodiscard]] QStringList efforts() const;
};

} // namespace aam

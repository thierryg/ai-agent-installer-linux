// SPDX-License-Identifier: MIT
/// @file SessionSearch.h
/// @brief Search inside one conversation.
#pragma once

#include "sessions/Session.h"

#include <vector>

namespace aam {

/// Position of a match, in UTF-16 units of the original text.
struct TextMatch {
    int message{0}; ///< Index in the list of messages.
    int start{0};
    int length{0};
};

/// Finds every occurrence of @p query, in order. Case, accents and the kind of white space are
/// ignored; the words must follow each other. @p role restricts the search when not empty.
[[nodiscard]] std::vector<TextMatch> findInMessages(const std::vector<SessionMessage>& messages, const QString& query, const QString& role = {});

} // namespace aam

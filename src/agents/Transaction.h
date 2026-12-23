// SPDX-License-Identifier: MIT
/// @file Transaction.h
/// @brief Undo stack: a failed multi-step operation leaves nothing behind.
#pragma once

#include <functional>
#include <vector>

namespace aam {

/// Runs the registered undo actions in reverse order unless commit() was called.
class Transaction {
public:
    Transaction() = default;
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    ~Transaction() {
        for (auto it = m_undo.rbegin(); it != m_undo.rend(); ++it)
            (*it)();
    }

    void onRollback(std::function<void()> undo) { m_undo.push_back(std::move(undo)); }
    void commit() { m_undo.clear(); }

private:
    std::vector<std::function<void()>> m_undo;
};

} // namespace aam

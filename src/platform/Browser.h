// SPDX-License-Identifier: MIT
/// @file Browser.h
/// @brief Opens web pages in the browser chosen by the user.
#pragma once

#include "platform/Process.h"

#include <QUrl>

namespace aam {

/// Finds the installed web browsers and builds their command line.
class BrowserLauncher {
public:
    explicit BrowserLauncher(const IProcessRunner& runner) : m_runner(runner) {}

    /// Known browsers present on this system.
    [[nodiscard]] std::vector<Application> available() const;

    /// Builds the command that opens @p url, limited to HTTP and HTTPS.
    /// @param browser Program chosen in the settings; it must be one of the known browsers.
    [[nodiscard]] Result<Command> command(const QUrl& url, const QString& browser) const;

private:
    const IProcessRunner& m_runner;
};

} // namespace aam

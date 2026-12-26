// SPDX-License-Identifier: MIT
#include "platform/Browser.h"

#include <algorithm>
#include <array>

namespace aam {
namespace {

struct Browser {
    const char* program;
    const char* name;
};

constexpr std::array kBrowsers = {
    Browser{"firefox", "Firefox"},
    Browser{"firefox-esr", "Firefox ESR"},
    Browser{"google-chrome", "Google Chrome"},
    Browser{"google-chrome-stable", "Google Chrome"}, // Name of the program on Arch Linux.
    Browser{"chromium", "Chromium"},
    Browser{"chromium-browser", "Chromium"},
    Browser{"brave-browser", "Brave"},
    Browser{"brave", "Brave"},
    Browser{"microsoft-edge", "Microsoft Edge"},
    Browser{"microsoft-edge-stable", "Microsoft Edge"},
    Browser{"vivaldi", "Vivaldi"},
    Browser{"vivaldi-stable", "Vivaldi"},
    Browser{"opera", "Opera"},
    Browser{"librewolf", "LibreWolf"},
    Browser{"epiphany", "GNOME Web"},
    Browser{"falkon", "Falkon"},
    Browser{"konqueror", "Konqueror"},
};

} // namespace

std::vector<Application> BrowserLauncher::available() const {
    std::vector<Application> found;
    for (const Browser& browser : kBrowsers) {
        const QString name = QLatin1String(browser.name);
        // The same browser is often installed under two program names.
        if (std::ranges::any_of(found, [&](const Application& other) { return other.name == name; }))
            continue;
        if (!m_runner.findExecutable(QLatin1String(browser.program)).isEmpty())
            found.push_back({QLatin1String(browser.program), name});
    }
    return found;
}

Result<Command> BrowserLauncher::command(const QUrl& url, const QString& browser) const {
    if (!url.isValid() || (url.scheme() != u"https" && url.scheme() != u"http"))
        return fail(ErrorCode::InvalidArgument, QStringLiteral("Not a web address"), url.toDisplayString());
    const bool known = std::ranges::any_of(kBrowsers, [&](const Browser& candidate) { return browser == QLatin1String(candidate.program); });
    const QString program = known ? m_runner.findExecutable(browser) : QString();
    if (program.isEmpty())
        return fail(ErrorCode::DependencyMissing, QStringLiteral("The chosen browser is not installed"), browser);
    return Command{program, {QString::fromLatin1(url.toEncoded())}};
}

} // namespace aam

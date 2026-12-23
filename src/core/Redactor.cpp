// SPDX-License-Identifier: MIT
#include "core/Redactor.h"

#include <QRegularExpression>
#include <vector>

namespace aam {
namespace {

struct Rule {
    QRegularExpression pattern;
    QString replacement;
};

const std::vector<Rule>& rules() {
    static const QString mask = QStringLiteral("[REDACTED]");
    static const std::vector<Rule> instance = {
        {QRegularExpression(QStringLiteral(
             "-----BEGIN [A-Z ]*PRIVATE KEY-----.*?-----END [A-Z ]*PRIVATE KEY-----"),
             QRegularExpression::DotMatchesEverythingOption), mask},
        // Vendor prefixes: Anthropic/OpenAI/DeepSeek, Google, GitHub, xAI, AWS, Slack, GitLab.
        {QRegularExpression(QStringLiteral(
             "\\b(?:sk-[A-Za-z0-9_-]{16,}|AIza[A-Za-z0-9_-]{30,}|gh[pousr]_[A-Za-z0-9]{20,}|"
             "github_pat_[A-Za-z0-9_]{20,}|xai-[A-Za-z0-9]{20,}|AKIA[A-Z0-9]{16}|"
             "xox[abprs]-[A-Za-z0-9-]{10,}|glpat-[A-Za-z0-9_-]{16,})")), mask},
        {QRegularExpression(QStringLiteral("(?i)\\b(bearer\\s+)[A-Za-z0-9._~+/=-]{16,}")),
         QStringLiteral("\\1") + mask},
        {QRegularExpression(QStringLiteral(
             "(?i)\\b([A-Z0-9_]*(?:API_?KEY|SECRET|TOKEN|PASSWORD)[\"']?\\s*[=:]\\s*[\"']?)"
             "(?!\\[REDACTED\\])[A-Za-z0-9._~+/-]{12,}")),
         QStringLiteral("\\1") + mask},
        // user:password@host in URLs (proxies, Git remotes).
        {QRegularExpression(QStringLiteral("(://[^/\\s:@\"'\\\\]+:)[^/\\s@\"'\\\\]+(@)")),
         QStringLiteral("\\1") + mask + QStringLiteral("\\2")},
    };
    return instance;
}

} // namespace

QString redactSecrets(const QString& text) {
    QString result = text;
    for (const Rule& rule : rules())
        result.replace(rule.pattern, rule.replacement);
    return result;
}

bool containsSecret(const QString& text) {
    return redactSecrets(text) != text;
}

} // namespace aam

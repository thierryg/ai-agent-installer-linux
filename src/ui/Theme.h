// SPDX-License-Identifier: MIT
/// @file Theme.h
/// @brief Flat design tokens, style sheet and tinted SVG icons.
#pragma once

#include <QColor>
#include <QIcon>
#include <QString>

class QApplication;

namespace aam {

/// Color tokens of one theme. Widgets never use a literal color.
struct Theme {
    bool dark{false};
    QColor window, sidebar, surface, surfaceAlt, border, text, muted, accent, accentText, accentSoft, success, warning, danger, info;

    [[nodiscard]] static const Theme& current();
    /// Applies "light", "dark" or "system" to the whole application.
    static void apply(QApplication& application, const QString& name);
    /// Color of a semantic state: "ok", "info", "warning", "failure", or anything else for neutral.
    [[nodiscard]] QColor state(const QString& name) const;
};

/// Icon of assets/ui, drawn in @p color (the text color by default).
[[nodiscard]] QIcon icon(const QString& name, const QColor& color = {});
/// Provider logo, with the generic one as a fallback.
[[nodiscard]] QPixmap logo(const QString& fileName, int size);

} // namespace aam

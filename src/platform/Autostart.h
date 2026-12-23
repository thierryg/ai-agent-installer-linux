// SPDX-License-Identifier: MIT
/// @file Autostart.h
/// @brief Start with the desktop session, through the XDG autostart specification.
#pragma once

#include "core/Error.h"

namespace aam::autostart {

/// `$XDG_CONFIG_HOME/autostart/ai-agent-manager.desktop`
[[nodiscard]] QString file(const QString& configHome);
[[nodiscard]] bool isEnabled(const QString& configHome);
/// Creates or deletes the desktop entry.
/// @param program Absolute path of the application.
[[nodiscard]] Status setEnabled(const QString& configHome, const QString& program, bool enabled);

} // namespace aam::autostart

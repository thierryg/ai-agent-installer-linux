// SPDX-License-Identifier: MIT
/// @file FirstRunWizard.h
/// @brief First launch: language, profile, analysis of the computer and preferences.
#pragma once

#include "ui/MainWindow.h"

#include <QDialog>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QStackedWidget;

namespace aam {

class FirstRunWizard final : public QDialog {
public:
    explicit FirstRunWizard(MainWindow& window);
    /// Index of the visible step: 0 welcome, 1 result of the analysis, 2 preferences.
    [[nodiscard]] int step() const;
    void next();

private:
    QWidget* welcomeStep();
    QWidget* resultStep();
    QWidget* preferencesStep();
    void rebuild(int step);
    void showResult(const QStringList& repositories);

    MainWindow& m_window;
    Settings m_settings;
    QStackedWidget* m_steps;
    QButtonGroup* m_profile{nullptr};
    QVBoxLayout* m_result{nullptr};
    DataTable* m_repositories{nullptr};
    QCheckBox *m_autostart{nullptr}, *m_updates{nullptr}, *m_notifications{nullptr};
    QPushButton* m_next;
};

} // namespace aam

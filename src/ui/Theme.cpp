// SPDX-License-Identifier: MIT
#include "ui/Theme.h"

#include "core/FileUtil.h"
#include "core/Paths.h"

#include <QApplication>
#include <QGuiApplication>
#include <QPainter>
#include <QPalette>
#include <QPixmapCache>
#include <QStyleFactory>
#include <QSvgRenderer>

namespace aam {
namespace {

Theme& mutableTheme() {
    static Theme theme;
    return theme;
}

Theme lightTheme() {
    return {false, "#f5f7f8", "#ffffff", "#ffffff", "#eef2f3", "#dce3e5", "#15252a", "#5b6c72", "#13707a", "#ffffff", "#dff0f1", "#1f7a4d", "#96600a", "#b3372f", "#2c63a8"};
}

Theme darkTheme() {
    return {true, "#12191c", "#172024", "#1b262a", "#233035", "#2f3e44", "#e6edef", "#98a9af", "#4fb8c1", "#07191b", "#1d3a3e", "#62c592", "#e0ab52", "#ee8279", "#82b1ec"};
}

QPixmap render(const QByteArray& svg, int size) {
    const qreal ratio = qApp->devicePixelRatio();
    QPixmap pixmap(QSize(size, size) * ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    QSvgRenderer renderer(svg);
    renderer.setAspectRatioMode(Qt::KeepAspectRatio);
    renderer.render(&painter);
    painter.end();
    pixmap.setDevicePixelRatio(ratio);
    return pixmap;
}

const char* const kStyle = R"(
* { outline: none; }
QWidget { font-size: 10pt; }
QMainWindow, QDialog, QMessageBox, #page, #pageBody { background: @window; }
QScrollArea, QScrollArea > QWidget > QWidget#pageBody { border: none; background: @window; }
QToolTip { background: @surface; color: @text; border: 1px solid @border; padding: 6px; }
#sidebar { background: @sidebar; border-right: 1px solid @border; }
#sidebar QToolButton { background: transparent; border: none; border-radius: 8px; padding: 6px 10px; text-align: left; color: @muted; }
#sidebar QToolButton:hover { background: @surfaceAlt; color: @text; }
#sidebar QToolButton:checked { background: @accentSoft; color: @accent; font-weight: 600; }
#sidebar QToolButton:focus { border: 1px solid @accent; padding: 5px 9px; }
#navGroup { color: @muted; font-size: 8pt; font-weight: 600; padding: 12px 10px 2px 10px; }
#brand { font-size: 12pt; font-weight: 700; }
#pageTitle { font-size: 18pt; font-weight: 700; }
#sectionTitle { font-size: 12pt; font-weight: 600; }
#muted { color: @muted; }
#statValue { font-size: 20pt; font-weight: 700; }
#card { background: @surface; border: 1px solid @border; border-radius: 12px; }
#card[hoverable="true"]:hover { border-color: @accent; }
#toast { background: @text; border-radius: 10px; }
#toast QLabel { color: @window; }
#changes { background: @accentSoft; border-bottom: 1px solid @border; }
#notice { background: @accentSoft; border-radius: 10px; }
QPushButton { background: @surface; border: 1px solid @border; border-radius: 8px; padding: 7px 14px; }
QPushButton:hover { background: @surfaceAlt; }
QPushButton:pressed { background: @border; }
QPushButton:focus { border-color: @accent; }
QPushButton:disabled { color: @muted; background: @surfaceAlt; border-color: @surfaceAlt; }
QPushButton[kind="primary"] { background: @accent; color: @accentText; border-color: @accent; font-weight: 600; }
QPushButton[kind="primary"]:hover { background: @accentHover; border-color: @accentHover; }
QPushButton[kind="primary"]:disabled { background: @surfaceAlt; color: @muted; border-color: @surfaceAlt; }
QPushButton[kind="danger"] { color: @danger; }
QPushButton[kind="quiet"] { background: transparent; border-color: transparent; color: @accent; padding: 7px 8px; }
QPushButton[kind="quiet"]:hover { background: @accentSoft; }
QPushButton[kind="quiet"]:focus { border-color: @accent; }
QLineEdit, QComboBox, QSpinBox, QDateEdit, QPlainTextEdit, QTextEdit, QTextBrowser { background: @surface; border: 1px solid @border; border-radius: 8px; padding: 6px 8px; selection-background-color: @accent; selection-color: @accentText; }
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDateEdit:focus, QPlainTextEdit:focus, QTextEdit:focus { border-color: @accent; }
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDateEdit:disabled { color: @muted; background: @surfaceAlt; }
QComboBox::drop-down, QDateEdit::drop-down { border: none; width: 24px; }
QComboBox::down-arrow, QDateEdit::down-arrow { image: url(@chevron); width: 12px; height: 12px; }
QSpinBox::up-button, QSpinBox::down-button { border: none; background: transparent; width: 22px; }
QSpinBox::up-arrow { image: url(@chevronUp); width: 10px; height: 10px; }
QSpinBox::down-arrow { image: url(@chevron); width: 10px; height: 10px; }
QTabBar QToolButton { background: @surface; border: 1px solid @border; border-radius: 6px; }
QComboBox QAbstractItemView { background: @surface; border: 1px solid @border; selection-background-color: @accentSoft; selection-color: @text; }
QTableView, QTreeView, QListView { background: @surface; border: 1px solid @border; border-radius: 10px; gridline-color: @surfaceAlt; alternate-background-color: @surface; selection-background-color: @accentSoft; selection-color: @text; }
QTableView::item, QTreeView::item, QListView::item { padding: 6px 8px; border: none; }
QTableView::item:hover, QTreeView::item:hover, QListView::item:hover { background: @surfaceAlt; }
QTableView::item:selected, QTreeView::item:selected, QListView::item:selected { background: @accentSoft; color: @text; }
QHeaderView { background: @surface; border: none; border-radius: 10px; }
QHeaderView::section { background: @surface; color: @muted; border: none; border-bottom: 1px solid @border; padding: 8px; font-weight: 600; }
QTableCornerButton::section { background: @surface; border: none; }
QTabWidget::pane { border: none; margin-top: 8px; }
QTabBar { background: transparent; }
QTabBar::tab { background: transparent; border: none; border-bottom: 2px solid transparent; padding: 8px 14px; color: @muted; }
QTabBar::tab:selected { color: @accent; border-bottom-color: @accent; font-weight: 600; }
QTabBar::tab:hover { color: @text; }
QTabBar::tab:focus { color: @accent; }
QProgressBar { background: @surfaceAlt; border: none; border-radius: 4px; max-height: 8px; min-height: 8px; text-align: center; }
QProgressBar::chunk { background: @accent; border-radius: 4px; }
QCheckBox, QRadioButton { spacing: 8px; background: transparent; }
QCheckBox::indicator, QTableView::indicator, QTreeView::indicator, QListView::indicator { width: 16px; height: 16px; border: 1px solid @muted; border-radius: 4px; background: @surface; }
QRadioButton::indicator { width: 15px; height: 15px; border: 1px solid @muted; border-radius: 8px; background: @surface; }
QCheckBox::indicator:checked, QTableView::indicator:checked, QTreeView::indicator:checked, QListView::indicator:checked { background: @accent; border-color: @accent; image: url(@check); }
QTreeView::indicator:indeterminate { background: @accentSoft; border: 2px solid @accent; }
QRadioButton::indicator:checked { background: @surface; border: 5px solid @accent; width: 7px; height: 7px; }
QCheckBox:focus, QRadioButton:focus { color: @accent; }
QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 0; }
QScrollBar::handle { background: @border; border-radius: 4px; min-height: 30px; min-width: 30px; margin: 1px; }
QScrollBar::handle:hover { background: @muted; }
QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, QScrollBar::sub-page { background: none; border: none; width: 0; height: 0; }
QSplitter::handle { background: transparent; }
QSplitter::handle:horizontal { width: 12px; }
QSplitter::handle:vertical { height: 12px; }
QMenu { background: @surface; border: 1px solid @border; padding: 6px; }
QMenu::item { padding: 7px 22px; border-radius: 6px; }
QMenu::item:selected { background: @accentSoft; }
QMenu::separator { height: 1px; background: @border; margin: 4px 8px; }
QLabel { background: transparent; }
)";

} // namespace

const Theme& Theme::current() { return mutableTheme(); }

QColor Theme::state(const QString& name) const {
    if (name == u"ok") return success;
    if (name == u"info") return info;
    if (name == u"warning") return warning;
    if (name == u"failure") return danger;
    return muted;
}

void Theme::apply(QApplication& application, const QString& name) {
    static const QPalette systemPalette = application.palette();
    const bool dark = name == u"dark" || (name != u"light" && systemPalette.color(QPalette::Window).lightness() < 128);
    Theme& theme = mutableTheme();
    theme = dark ? darkTheme() : lightTheme();
    application.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QPalette palette;
    palette.setColor(QPalette::Window, theme.window);
    palette.setColor(QPalette::Base, theme.surface);
    palette.setColor(QPalette::AlternateBase, theme.surfaceAlt);
    palette.setColor(QPalette::Button, theme.surface);
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText})
        palette.setColor(role, theme.text);
    palette.setColor(QPalette::PlaceholderText, theme.muted);
    palette.setColor(QPalette::Highlight, theme.accent);
    palette.setColor(QPalette::HighlightedText, theme.accentText);
    palette.setColor(QPalette::Link, theme.accent);
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        palette.setColor(QPalette::Disabled, role, theme.muted);
    application.setPalette(palette);
    QPixmapCache::clear();

    QString style = QString::fromLatin1(kStyle);
    // Longest names first: "@accent" is a prefix of "@accentSoft".
    const std::vector<std::pair<QString, QString>> tokens = {
        {"@accentHover", (dark ? theme.accent.lighter(112) : theme.accent.darker(115)).name()}, {"@accentSoft", theme.accentSoft.name()}, {"@accentText", theme.accentText.name()}, {"@accent", theme.accent.name()},
        {"@surfaceAlt", theme.surfaceAlt.name()}, {"@surface", theme.surface.name()}, {"@sidebar", theme.sidebar.name()}, {"@window", theme.window.name()}, {"@border", theme.border.name()},
        {"@text", theme.text.name()}, {"@muted", theme.muted.name()}, {"@danger", theme.danger.name()},
        {"@check", findAppData(dark ? "assets/ui/check-dark.svg" : "assets/ui/check-light.svg")}, {"@chevronUp", findAppData("assets/ui/chevron-up.svg")}, {"@chevron", findAppData("assets/ui/chevron.svg")}};
    for (const auto& [token, value] : tokens)
        style.replace(token, value);
    application.setStyleSheet(style);
}

QIcon icon(const QString& name, const QColor& requested) {
    const QColor color = requested.isValid() ? requested : Theme::current().text;
    const QString key = QStringLiteral("aam-%1-%2").arg(name, color.name());
    QPixmap pixmap;
    if (!QPixmapCache::find(key, &pixmap)) {
        QByteArray svg = readFile(findAppData("assets/ui/" + name + ".svg")).value_or(QByteArray());
        svg.replace("currentColor", color.name().toLatin1());
        pixmap = render(svg, 20);
        QPixmapCache::insert(key, pixmap);
    }
    QIcon result(pixmap);
    return result;
}

QPixmap logo(const QString& fileName, int size) {
    const QString key = QStringLiteral("aam-logo-%1-%2").arg(fileName).arg(size);
    QPixmap pixmap;
    if (QPixmapCache::find(key, &pixmap))
        return pixmap;
    QString path = findAppData("assets/logos/" + fileName);
    if (fileName.isEmpty() || path.isEmpty())
        path = findAppData("assets/logos/generic.svg");
    QByteArray svg = readFile(path).value_or(QByteArray());
    svg.replace("currentColor", Theme::current().text.name().toLatin1());
    pixmap = render(svg, size);
    QPixmapCache::insert(key, pixmap);
    return pixmap;
}

} // namespace aam

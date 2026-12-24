// SPDX-License-Identifier: MIT
/// @file Widgets.h
/// @brief Reusable flat widgets.
#pragma once

#include "core/Error.h"
#include "ui/I18n.h"
#include "ui/Theme.h"

#include <QBoxLayout>
#include <QFrame>
#include <QLabel>
#include <QLayout>
#include <QPushButton>
#include <QTableWidget>
#include <functional>

namespace aam {

[[nodiscard]] QLabel* makeLabel(const QString& text, const char* role = nullptr); ///< Wrapping label; role: "muted", "sectionTitle", ...
[[nodiscard]] QLabel* makeLink(const QString& text, const QString& url);
/// @param kind "primary", "danger", "quiet" or empty.
[[nodiscard]] QPushButton* makeButton(const QString& text, const QString& iconName, const char* kind, std::function<void()> action);
/// Short state label. The text always carries the meaning; the color only reinforces it.
[[nodiscard]] QLabel* makeBadge(const QString& text, const QString& state);
/// Shows @p error with its hint and technical details. A cancellation is not an error.
void showError(QWidget* parent, const Error& error);
[[nodiscard]] bool confirm(QWidget* parent, const QString& title, const QString& text, const QString& action, bool danger = false);

/// Rounded surface with a vertical layout.
class Card : public QFrame {
public:
    explicit Card(const QString& title = {}, QWidget* parent = nullptr);
    [[nodiscard]] QVBoxLayout* body() const { return m_body; }
    /// Called on click or Enter; makes the card focusable.
    void setAction(std::function<void()> action);

protected:
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    QVBoxLayout* m_body;
    std::function<void()> m_action;
};

/// Label and large figure.
class StatTile final : public Card {
public:
    StatTile(const QString& label, const QString& value, const QString& note = {});
};

/// Equal-width columns that reflow with the available width.
class GridFlow final : public QLayout {
public:
    enum class Fill {
        Balanced, ///< Few items: they share the whole width, without orphans.
        Fixed,    ///< Long lists: the same column width in every grid of the page.
    };
    explicit GridFlow(int minimumColumnWidth, Fill fill = Fill::Balanced) : m_minimum(minimumColumnWidth), m_fill(fill) { setContentsMargins(0, 0, 0, 0); setSpacing(14); }
    ~GridFlow() override;
    void addItem(QLayoutItem* item) override { m_items.append(item); }
    [[nodiscard]] int count() const override { return static_cast<int>(m_items.size()); }
    [[nodiscard]] QLayoutItem* itemAt(int index) const override { return m_items.value(index); }
    QLayoutItem* takeAt(int index) override { return index >= 0 && index < m_items.size() ? m_items.takeAt(index) : nullptr; }
    [[nodiscard]] QSize sizeHint() const override { return {m_minimum, heightForWidth(m_minimum)}; }
    [[nodiscard]] QSize minimumSize() const override;
    [[nodiscard]] bool hasHeightForWidth() const override { return true; }
    [[nodiscard]] Qt::Orientations expandingDirections() const override { return Qt::Horizontal; }
    [[nodiscard]] int heightForWidth(int width) const override { return arrange({0, 0, width, 0}, false); }
    void setGeometry(const QRect& rect) override;

private:
    int arrange(const QRect& rect, bool apply) const;
    QList<QLayoutItem*> m_items;
    int m_minimum;
    Fill m_fill;
};

/// Horizontal row whose items wrap.
class WrapRow final : public QLayout {
public:
    explicit WrapRow(QWidget* parent = nullptr) : QLayout(parent) { setContentsMargins(0, 0, 0, 0); setSpacing(8); }
    ~WrapRow() override;
    void addItem(QLayoutItem* item) override { m_items.append(item); }
    [[nodiscard]] int count() const override { return static_cast<int>(m_items.size()); }
    [[nodiscard]] QLayoutItem* itemAt(int index) const override { return m_items.value(index); }
    QLayoutItem* takeAt(int index) override { return index >= 0 && index < m_items.size() ? m_items.takeAt(index) : nullptr; }
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSize() const override;
    [[nodiscard]] bool hasHeightForWidth() const override { return true; }
    [[nodiscard]] Qt::Orientations expandingDirections() const override { return Qt::Horizontal; }
    [[nodiscard]] int heightForWidth(int width) const override { return arrange({0, 0, width, 0}, false); }
    void setGeometry(const QRect& rect) override;

private:
    int arrange(const QRect& rect, bool apply) const;
    QList<QLayoutItem*> m_items;
};

/// Deletes every item of @p layout, recursively.
void clearLayout(QLayout* layout);

struct Cell {
    QString text;
    QVariant sort;  ///< Sort key; the text when invalid.
    QString state;  ///< Semantic color.
    QIcon icon;
    QString tip;
};

/// Sortable read-only table with an empty state. Each row carries an identifier.
class DataTable final : public QTableWidget {
public:
    /// @param stretch Column that takes the remaining width.
    DataTable(const QStringList& headers, int stretch, const QString& emptyText);
    void beginRows();
    void addRow(const QVariant& id, const std::vector<Cell>& cells);
    void endRows();
    [[nodiscard]] QVariant currentId() const;
    [[nodiscard]] QVariantList checkedIds() const;
    void setCheckable(int row, bool checked);
    /// Hides the rows that do not contain @p text.
    void filter(const QString& text);
    [[nodiscard]] QString toCsv() const;
    /// Height adapted to the content, between @p minimumRows and @p maximumRows.
    void fitHeight(int minimumRows, int maximumRows);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void stretch();
    QString m_empty;
    int m_stretch;
    int m_scroll{0};       ///< Position to restore once the rows are replaced.
    int m_stretchWidth{0}; ///< Width needed by the content of the stretched column.
};

struct ChartPoint {
    QString label;
    double value{0};
    QString tip; ///< Shown on hover.
};

/// Vertical columns over time, one series.
class ColumnChart final : public QWidget {
public:
    explicit ColumnChart(QWidget* parent = nullptr);
    void setPoints(std::vector<ChartPoint> points);
    [[nodiscard]] QSize sizeHint() const override { return {480, 220}; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    [[nodiscard]] QRectF plot() const;
    std::vector<ChartPoint> m_points;
    int m_hover{-1};
};

/// Ranked horizontal bars, one series, with the value at the tip.
class BarChart final : public QWidget {
public:
    explicit BarChart(QWidget* parent = nullptr);
    void setPoints(std::vector<ChartPoint> points);
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override { return {200, sizeHint().height()}; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;

private:
    static constexpr int kRow = 34;
    std::vector<ChartPoint> m_points;
};

/// Rounded upper bound for an axis: 1, 2 or 5 times a power of ten.
[[nodiscard]] double niceCeiling(double value);

} // namespace aam

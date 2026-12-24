// SPDX-License-Identifier: MIT
#include "ui/Widgets.h"

#include "enterprise/AuditLog.h"

#include <QHeaderView>
#include <QKeyEvent>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QStyle>
#include <QToolTip>
#include <algorithm>
#include <cmath>

namespace aam {
namespace {

constexpr int kIdRole = Qt::UserRole + 1;
constexpr int kSortRole = Qt::UserRole + 2;

class SortItem final : public QTableWidgetItem {
public:
    using QTableWidgetItem::QTableWidgetItem;
    bool operator<(const QTableWidgetItem& other) const override {
        const QVariant a = data(kSortRole), b = other.data(kSortRole);
        if (a.isValid() && b.isValid() && a.userType() != QMetaType::QString)
            return a.toDouble() < b.toDouble();
        return QString::localeAwareCompare(text(), other.text()) < 0;
    }
};

} // namespace

QLabel* makeLabel(const QString& text, const char* role) {
    auto* label = new QLabel(text);
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    if (role)
        label->setObjectName(QLatin1String(role));
    return label;
}

QLabel* makeLink(const QString& text, const QString& url) {
    auto* label = new QLabel(QStringLiteral("<a style=\"color:%3;text-decoration:none\" href=\"%1\">%2</a>").arg(url.toHtmlEscaped(), text.toHtmlEscaped(), Theme::current().accent.name()));
    label->setOpenExternalLinks(true);
    label->setTextInteractionFlags(Qt::TextBrowserInteraction | Qt::LinksAccessibleByKeyboard);
    label->setToolTip(url);
    return label;
}

QPushButton* makeButton(const QString& text, const QString& iconName, const char* kind, std::function<void()> action) {
    auto* button = new QPushButton(text);
    const Theme& theme = Theme::current();
    const QLatin1String name(kind);
    if (kind)
        button->setProperty("kind", name);
    if (!iconName.isEmpty()) {
        const QColor color = name == u"primary" ? theme.accentText : name == u"danger" ? theme.danger : name == u"quiet" ? theme.accent : theme.text;
        // The style draws the text right after the icon: the margin is part of the picture.
        const QPixmap source = icon(iconName, color).pixmap(20, 20);
        QPixmap padded(QSize(25, 20) * source.devicePixelRatio());
        padded.setDevicePixelRatio(source.devicePixelRatio());
        padded.fill(Qt::transparent);
        QPainter(&padded).drawPixmap(0, 0, source);
        button->setIcon(QIcon(padded));
        button->setIconSize({21, 17});
    }
    if (text.isEmpty())
        button->setAccessibleName(iconName);
    button->setCursor(Qt::PointingHandCursor);
    QObject::connect(button, &QPushButton::clicked, button, [action = std::move(action)] { if (action) action(); });
    return button;
}

QLabel* makeBadge(const QString& text, const QString& state) {
    auto* label = new QLabel(text);
    const QColor color = Theme::current().state(state);
    const QColor surface = Theme::current().surface;
    const auto blend = [](int a, int b) { return (a * 14 + b * 86) / 100; };
    const QColor background(blend(color.red(), surface.red()), blend(color.green(), surface.green()), blend(color.blue(), surface.blue()));
    label->setStyleSheet(QStringLiteral("color:%1;background:%2;border-radius:9px;padding:2px 9px;font-size:9pt;font-weight:600;").arg(color.name(), background.name()));
    label->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    return label;
}

void showError(QWidget* parent, const Error& error) {
    if (error.code == ErrorCode::Cancelled)
        return;
    QMessageBox box(QMessageBox::Warning, T("Operation failed"), T(error.message), QMessageBox::Close, parent);
    box.setTextFormat(Qt::PlainText);
    if (!error.hint.isEmpty())
        box.setInformativeText(T(error.hint));
    box.setDetailedText(error.describe());
    box.exec();
}

bool confirm(QWidget* parent, const QString& title, const QString& text, const QString& action, bool danger) {
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::NoButton, parent);
    box.setTextFormat(Qt::PlainText);
    QPushButton* accept = box.addButton(action, QMessageBox::AcceptRole);
    accept->setProperty("kind", danger ? "danger" : "primary");
    QPushButton* cancel = box.addButton(T("Cancel"), QMessageBox::RejectRole);
    box.setDefaultButton(danger ? cancel : accept);
    box.exec();
    return box.clickedButton() == accept;
}

Card::Card(const QString& title, QWidget* parent) : QFrame(parent), m_body(new QVBoxLayout(this)) {
    setObjectName(QStringLiteral("card"));
    m_body->setContentsMargins(18, 16, 18, 16);
    m_body->setSpacing(10);
    if (!title.isEmpty())
        m_body->addWidget(makeLabel(title, "sectionTitle"));
}

void Card::setAction(std::function<void()> action) {
    m_action = std::move(action);
    setProperty("hoverable", true);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
}

void Card::mouseReleaseEvent(QMouseEvent* event) {
    QFrame::mouseReleaseEvent(event);
    if (m_action && event->button() == Qt::LeftButton && rect().contains(event->pos()))
        m_action();
}

void Card::keyPressEvent(QKeyEvent* event) {
    if (m_action && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space))
        m_action();
    else
        QFrame::keyPressEvent(event);
}

void Card::focusInEvent(QFocusEvent* event) {
    QFrame::focusInEvent(event);
    setStyleSheet(QStringLiteral("#card { border-color: %1; }").arg(Theme::current().accent.name()));
}

void Card::focusOutEvent(QFocusEvent* event) {
    QFrame::focusOutEvent(event);
    setStyleSheet({});
}

StatTile::StatTile(const QString& label, const QString& value, const QString& note) {
    body()->setSpacing(2);
    body()->addWidget(makeLabel(label, "muted"));
    body()->addWidget(makeLabel(value, "statValue"));
    body()->addWidget(makeLabel(note.isEmpty() ? QStringLiteral(" ") : note, "muted"));
}

GridFlow::~GridFlow() { qDeleteAll(m_items); }

QSize GridFlow::minimumSize() const {
    int width = 0;
    for (const QLayoutItem* item : m_items)
        width = std::max(width, std::min(m_minimum, item->minimumSize().width()));
    return {width, 0};
}

void GridFlow::setGeometry(const QRect& rect) {
    QLayout::setGeometry(rect);
    arrange(rect, true);
}

int GridFlow::arrange(const QRect& rect, bool apply) const {
    QList<QLayoutItem*> visible;
    for (QLayoutItem* item : m_items)
        if (!item->isEmpty())
            visible << item;
    if (visible.isEmpty())
        return 0;
    const int items = static_cast<int>(visible.size());
    int columns = std::max(1, (rect.width() + spacing()) / (m_minimum + spacing()));
    if (m_fill == Fill::Balanced) {
        const int rows = (items + columns - 1) / columns;
        columns = (items + rows - 1) / rows;
    }
    const int width = (rect.width() - spacing() * (columns - 1)) / columns;
    int y = rect.y();
    for (qsizetype first = 0; first < visible.size(); first += columns) {
        const qsizetype last = std::min<qsizetype>(first + columns, visible.size());
        int height = 0;
        for (qsizetype i = first; i < last; ++i)
            height = std::max(height, visible[i]->hasHeightForWidth() ? visible[i]->heightForWidth(width) : visible[i]->sizeHint().height());
        if (apply)
            for (qsizetype i = first; i < last; ++i)
                visible[i]->setGeometry({rect.x() + static_cast<int>(i - first) * (width + spacing()), y, width, height});
        y += height + spacing();
    }
    return y - spacing() - rect.y();
}

WrapRow::~WrapRow() { qDeleteAll(m_items); }

QSize WrapRow::sizeHint() const {
    int width = 0, height = 0;
    for (const QLayoutItem* item : m_items) {
        width += item->sizeHint().width() + spacing();
        height = std::max(height, item->sizeHint().height());
    }
    return {width, height};
}

QSize WrapRow::minimumSize() const {
    QSize size;
    for (const QLayoutItem* item : m_items)
        size = size.expandedTo(item->minimumSize());
    return size;
}

void WrapRow::setGeometry(const QRect& rect) {
    QLayout::setGeometry(rect);
    arrange(rect, true);
}

int WrapRow::arrange(const QRect& rect, bool apply) const {
    int x = rect.x(), y = rect.y(), rowHeight = 0;
    std::vector<std::pair<QLayoutItem*, QRect>> row;
    const auto place = [&] {
        if (apply)
            for (const auto& [item, area] : row)
                item->setGeometry(area.translated(0, (rowHeight - area.height()) / 2));
        row.clear();
    };
    for (QLayoutItem* item : m_items) {
        if (item->isEmpty())
            continue;
        const QSize size = item->sizeHint().boundedTo({std::max(rect.width(), 1), QWIDGETSIZE_MAX});
        if (x > rect.x() && x + size.width() > rect.x() + rect.width()) {
            place();
            x = rect.x();
            y += rowHeight + spacing();
            rowHeight = 0;
        }
        row.push_back({item, QRect(QPoint(x, y), size)});
        x += size.width() + spacing();
        rowHeight = std::max(rowHeight, size.height());
    }
    place();
    return y + rowHeight - rect.y();
}

void clearLayout(QLayout* layout) {
    while (QLayoutItem* item = layout->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        } else if (item->layout()) {
            clearLayout(item->layout());
        }
        delete item;
    }
}

DataTable::DataTable(const QStringList& headers, int stretch, const QString& emptyText) : QTableWidget(0, static_cast<int>(headers.size())), m_empty(emptyText), m_stretch(stretch) {
    setHorizontalHeaderLabels(headers);
    verticalHeader()->hide();
    verticalHeader()->setDefaultSectionSize(36);
    horizontalHeader()->setHighlightSections(false);
    horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    horizontalHeader()->setMinimumSectionSize(60);
    setShowGrid(false);
    setWordWrap(false);
    setTextElideMode(Qt::ElideMiddle);
    setSelectionBehavior(SelectRows);
    setSelectionMode(SingleSelection);
    setEditTriggers(NoEditTriggers);
    setHorizontalScrollMode(ScrollPerPixel);
    setVerticalScrollMode(ScrollPerPixel);
    verticalScrollBar()->setSingleStep(24); // Two rows for one notch of the wheel.
    setTabKeyNavigation(false);
    setIconSize({20, 20});
    setMinimumHeight(160);
}

void DataTable::beginRows() {
    m_scroll = verticalScrollBar()->value();
    setSortingEnabled(false);
    setRowCount(0);
}

void DataTable::addRow(const QVariant& id, const std::vector<Cell>& cells) {
    const int row = rowCount();
    insertRow(row);
    for (int column = 0; column < static_cast<int>(cells.size()); ++column) {
        const Cell& cell = cells[static_cast<std::size_t>(column)];
        auto* item = new SortItem(cell.text);
        item->setData(kSortRole, cell.sort);
        item->setIcon(cell.icon);
        item->setToolTip(cell.tip.isEmpty() ? cell.text : cell.tip);
        if (!cell.state.isEmpty())
            item->setForeground(Theme::current().state(cell.state));
        if (cell.sort.isValid() && cell.sort.userType() != QMetaType::QString) {
            item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            horizontalHeaderItem(column)->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        }
        if (column == 0)
            item->setData(kIdRole, id);
        setItem(row, column, item);
    }
}

void DataTable::endRows() {
    horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    resizeColumnsToContents();
    for (int column = 0; column < columnCount(); ++column)
        setColumnWidth(column, std::min(columnWidth(column) + 14, 320));
    if (m_stretch >= 0) {
        m_stretchWidth = columnWidth(m_stretch);
        stretch();
    }
    horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);
    setSortingEnabled(true);
    // A refresh in the background must not move what the user is reading.
    updateGeometries();
    verticalScrollBar()->setValue(m_scroll);
    viewport()->update();
}

void DataTable::stretch() {
    if (m_stretch < 0 || m_stretchWidth == 0)
        return;
    int others = 0;
    for (int column = 0; column < columnCount(); ++column)
        others += column == m_stretch ? 0 : columnWidth(column);
    // The column keeps a readable width: the table scrolls when the window is narrow.
    setColumnWidth(m_stretch, std::max(m_stretchWidth, viewport()->width() - others));
}

void DataTable::resizeEvent(QResizeEvent* event) {
    QTableWidget::resizeEvent(event);
    stretch();
}

QVariant DataTable::currentId() const {
    const QTableWidgetItem* first = currentRow() >= 0 ? item(currentRow(), 0) : nullptr;
    return first ? first->data(kIdRole) : QVariant();
}

QVariantList DataTable::checkedIds() const {
    QVariantList ids;
    for (int row = 0; row < rowCount(); ++row)
        if (item(row, 0)->checkState() == Qt::Checked)
            ids << item(row, 0)->data(kIdRole);
    return ids;
}

void DataTable::setCheckable(int row, bool checked) {
    const bool sorting = isSortingEnabled();
    setSortingEnabled(false);
    item(row, 0)->setFlags(item(row, 0)->flags() | Qt::ItemIsUserCheckable);
    item(row, 0)->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    setSortingEnabled(sorting);
}

void DataTable::filter(const QString& text) {
    for (int row = 0; row < rowCount(); ++row) {
        bool match = text.isEmpty();
        for (int column = 0; column < columnCount() && !match; ++column)
            match = item(row, column) && item(row, column)->text().contains(text, Qt::CaseInsensitive);
        setRowHidden(row, !match);
    }
}

QString DataTable::toCsv() const {
    QString csv;
    const auto line = [&](auto&& field) {
        QStringList fields;
        for (int column = 0; column < columnCount(); ++column)
            fields << csvField(field(column));
        csv += fields.join(u',') + u'\n';
    };
    line([&](int column) { return horizontalHeaderItem(column)->text(); });
    for (int row = 0; row < rowCount(); ++row)
        line([&](int column) {
            const QTableWidgetItem* cell = item(row, column);
            if (!cell) return QString();
            const QVariant sort = cell->data(kSortRole);
            return sort.isValid() && sort.userType() != QMetaType::QString ? sort.toString() : cell->text();
        });
    return csv;
}

void DataTable::fitHeight(int minimumRows, int maximumRows) {
    const int rows = std::clamp(rowCount(), minimumRows, maximumRows);
    setFixedHeight(horizontalHeader()->sizeHint().height() + rows * verticalHeader()->defaultSectionSize() + horizontalScrollBar()->sizeHint().height() + 6);
}

void DataTable::paintEvent(QPaintEvent* event) {
    QTableWidget::paintEvent(event);
    if (rowCount() > 0)
        return;
    QPainter painter(viewport());
    painter.setPen(Theme::current().muted);
    painter.drawText(viewport()->rect().adjusted(24, 12, -24, -12), Qt::AlignCenter | Qt::TextWordWrap, m_empty);
}

double niceCeiling(double value) {
    if (value <= 0)
        return 1;
    const double power = std::pow(10, std::floor(std::log10(value)));
    for (const double step : {1.0, 2.0, 5.0, 10.0})
        if (value <= step * power)
            return step * power;
    return 10 * power;
}

ColumnChart::ColumnChart(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setMinimumHeight(220);
}

void ColumnChart::setPoints(std::vector<ChartPoint> points) {
    m_points = std::move(points);
    m_hover = -1;
    update();
}

QRectF ColumnChart::plot() const {
    return QRectF(rect()).adjusted(fontMetrics().horizontalAdvance(QStringLiteral("999.9 M")) + 8, 10, -4, -fontMetrics().height() - 10);
}

void ColumnChart::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Theme& theme = Theme::current();
    if (m_points.empty()) {
        painter.setPen(theme.muted);
        painter.drawText(rect(), Qt::AlignCenter, T("No activity in this period"));
        return;
    }
    const QRectF area = plot();
    double maximum = 0;
    for (const ChartPoint& point : m_points)
        maximum = std::max(maximum, point.value);
    maximum = niceCeiling(maximum);
    for (int i = 0; i <= 4; ++i) {
        if (maximum < 4 && i % 4)
            continue; // Fractions of a session make no sense.
        const double y = std::round(area.bottom() - area.height() * i / 4) + 0.5;
        painter.setPen(QPen(theme.border, 1));
        painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        painter.setPen(theme.muted);
        painter.drawText(QRectF(0, y - 10, area.left() - 8, 20), Qt::AlignRight | Qt::AlignVCenter, formatCompact(static_cast<qint64>(maximum * i / 4)));
    }
    const double slot = area.width() / static_cast<double>(m_points.size());
    const double width = std::clamp(slot - 2, 1.0, 24.0);
    painter.setPen(Qt::NoPen);
    for (std::size_t i = 0; i < m_points.size(); ++i) {
        const double height = area.height() * m_points[i].value / maximum;
        if (height <= 0)
            continue;
        const double x = area.left() + slot * static_cast<double>(i) + (slot - width) / 2;
        const double radius = std::min({4.0, width / 2, height});
        const QRectF bar(x, area.bottom() - std::max(height, 1.0), width, std::max(height, 1.0));
        QPainterPath path;
        path.moveTo(bar.bottomLeft());
        path.lineTo(bar.left(), bar.top() + radius);
        path.quadTo(bar.topLeft(), {bar.left() + radius, bar.top()});
        path.lineTo(bar.right() - radius, bar.top());
        path.quadTo(bar.topRight(), {bar.right(), bar.top() + radius});
        path.lineTo(bar.bottomRight());
        path.closeSubpath();
        painter.setBrush(static_cast<int>(i) == m_hover ? (theme.dark ? theme.accent.lighter(130) : theme.accent.darker(130)) : theme.accent);
        painter.drawPath(path);
    }
    painter.setPen(theme.muted);
    const int labelWidth = fontMetrics().horizontalAdvance(m_points.back().label) + 24;
    const std::size_t step = static_cast<std::size_t>(std::max(1.0, std::ceil(labelWidth / slot)));
    for (std::size_t i = 0; i < m_points.size(); i += step) {
        double x = area.left() + slot * (static_cast<double>(i) + 0.5) - labelWidth / 2.0;
        x = std::clamp(x, 0.0, std::max(0.0, static_cast<double>(QWidget::width() - labelWidth)));
        painter.drawText(QRectF(x, area.bottom() + 4, labelWidth, fontMetrics().height() + 4), Qt::AlignCenter, m_points[i].label);
    }
}

void ColumnChart::mouseMoveEvent(QMouseEvent* event) {
    const QRectF area = plot();
    const int index = m_points.empty() ? -1 : static_cast<int>(std::floor((event->pos().x() - area.left()) / area.width() * static_cast<double>(m_points.size())));
    const int hover = index >= 0 && index < static_cast<int>(m_points.size()) ? index : -1;
    if (hover == m_hover)
        return;
    m_hover = hover;
    if (hover >= 0)
        QToolTip::showText(event->globalPosition().toPoint(), m_points[static_cast<std::size_t>(hover)].tip, this);
    else
        QToolTip::hideText();
    update();
}

void ColumnChart::leaveEvent(QEvent*) {
    m_hover = -1;
    update();
}

BarChart::BarChart(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void BarChart::setPoints(std::vector<ChartPoint> points) {
    m_points = std::move(points);
    updateGeometry();
    update();
}

QSize BarChart::sizeHint() const { return {360, std::max(1, static_cast<int>(m_points.size())) * kRow + 4}; }

void BarChart::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Theme& theme = Theme::current();
    if (m_points.empty()) {
        painter.setPen(theme.muted);
        painter.drawText(rect(), Qt::AlignCenter, T("No activity in this period"));
        return;
    }
    double maximum = 0;
    int labelWidth = 0;
    for (const ChartPoint& point : m_points) {
        maximum = std::max(maximum, point.value);
        labelWidth = std::max(labelWidth, fontMetrics().horizontalAdvance(point.label) + 4);
    }
    labelWidth = std::min(labelWidth, width() * 2 / 5);
    const int valueWidth = fontMetrics().horizontalAdvance(QStringLiteral("999.9 M")) + 10;
    const double available = std::max(10, width() - labelWidth - 12 - valueWidth);
    for (std::size_t i = 0; i < m_points.size(); ++i) {
        const ChartPoint& point = m_points[i];
        const double top = static_cast<double>(i) * kRow;
        painter.setPen(theme.text);
        painter.drawText(QRectF(0, top, labelWidth, kRow), Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(point.label, Qt::ElideMiddle, labelWidth));
        const double length = maximum > 0 ? std::max(2.0, available * point.value / maximum) : 0;
        const QRectF bar(labelWidth + 12, top + 9, length, kRow - 18);
        const double radius = std::min(4.0, length / 2);
        QPainterPath path;
        path.moveTo(bar.topLeft());
        path.lineTo(bar.right() - radius, bar.top());
        path.quadTo(bar.topRight(), {bar.right(), bar.top() + radius});
        path.lineTo(bar.right(), bar.bottom() - radius);
        path.quadTo(bar.bottomRight(), {bar.right() - radius, bar.bottom()});
        path.lineTo(bar.bottomLeft());
        path.closeSubpath();
        painter.fillPath(path, theme.accent);
        painter.setPen(theme.text);
        painter.drawText(QRectF(bar.right() + 8, top, valueWidth, kRow), Qt::AlignLeft | Qt::AlignVCenter, formatCompact(static_cast<qint64>(point.value)));
    }
}

void BarChart::mouseMoveEvent(QMouseEvent* event) {
    const std::size_t row = static_cast<std::size_t>(std::max(0, event->pos().y() / kRow));
    if (row < m_points.size())
        QToolTip::showText(event->globalPosition().toPoint(), m_points[row].tip, this);
    else
        QToolTip::hideText();
}

} // namespace aam

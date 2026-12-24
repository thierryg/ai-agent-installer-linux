// SPDX-License-Identifier: MIT
/// @file PagesFiles.cpp
/// @brief Working files of the sessions: inspection and deletion.
#include "ui/Shell.h"

#include "sessions/SessionIndex.h"
#include "sessions/WorkFiles.h"

#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QImageReader>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QSplitter>
#include <QStackedWidget>
#include <QTreeWidget>
#include <QUrl>

namespace aam {
namespace {

enum Column { kName, kSize, kFiles, kModified, kDirectory };
constexpr int kPathsRole = Qt::UserRole;          ///< Paths deleted with the item.
constexpr int kDirectoryRole = Qt::UserRole + 1;  ///< The item can be expanded.
constexpr int kLoadedRole = Qt::UserRole + 2;     ///< The children were requested.
constexpr int kSortRole = Qt::UserRole + 3;
constexpr qint64 kPreviewBytes = 256 * 1024;

class SizeItem final : public QTreeWidgetItem {
public:
    using QTreeWidgetItem::QTreeWidgetItem;
    bool operator<(const QTreeWidgetItem& other) const override {
        const int column = treeWidget() ? treeWidget()->sortColumn() : 0;
        const QVariant mine = data(column, kSortRole), theirs = other.data(column, kSortRole);
        if (mine.isValid() && theirs.isValid()) return mine.toLongLong() < theirs.toLongLong();
        return text(column).localeAwareCompare(other.text(column)) < 0;
    }
};

struct WorkPageData {
    Result<std::vector<WorkSession>> sessions;
    QHash<QString, SessionSummary> summaries;
    std::vector<IdeEditor> editors;
};

struct Preview {
    QString text;
    QImage image;
    bool readable{false};
    bool cut{false};
};

Preview readPreview(const QString& path) {
    Preview preview;
    // A pipe or a device would block the reader.
    if (!QFileInfo(path).isFile()) return preview;
    if (!path.endsWith(QStringLiteral(".svg"), Qt::CaseInsensitive)) {
        QImageReader reader(path);
        if (reader.canRead()) {
            if (const QSize size = reader.size(); size.width() > 1600 || size.height() > 1200) reader.setScaledSize(size.scaled(1600, 1200, Qt::KeepAspectRatio));
            preview.image = reader.read();
            if (!preview.image.isNull()) return preview;
        }
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return preview;
    const QByteArray content = file.read(kPreviewBytes);
    if (content.contains('\0')) return preview;
    preview.text = QString::fromUtf8(content);
    preview.readable = true;
    preview.cut = file.size() > content.size();
    return preview;
}

/// Image reduced to the available width.
class ImageView final : public QWidget {
public:
    void setImage(const QImage& image) { m_image = image; update(); }

protected:
    void paintEvent(QPaintEvent*) override {
        if (m_image.isNull()) return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const QSize size = m_image.size().boundedTo(m_image.size().scaled(this->size(), Qt::KeepAspectRatio));
        painter.drawImage(QRect(QPoint(0, 0), size), m_image);
    }

private:
    QImage m_image;
};

class WorkFilesPage final : public Page {
public:
    explicit WorkFilesPage(Shell& shell) : Page(shell, T("Working files"), T("Temporary files that your agents left behind their sessions. Your projects are not concerned.")) {
        addAction(T("Analyze again"), "refresh-cw", nullptr, [this] { reload(); });
        m_removeSelection = addAction(T("Delete the selection"), "trash-2", "danger", [this] { remove(selection(m_tree->invisibleRootItem())); });
        m_removeAll = addAction(T("Delete everything"), "trash-2", "danger", [this] { remove(everything()); });
        m_summary = makeLabel({}, "muted");
        body()->addWidget(m_summary);

        auto* splitter = new QSplitter(Qt::Vertical);
        splitter->setChildrenCollapsible(false);
        m_tree = new QTreeWidget;
        m_tree->setObjectName("workFiles");
        m_tree->setAccessibleName(T("Working files"));
        m_tree->setHeaderLabels({T("Name"), T("Size"), T("Files"), T("Modified"), T("Directory")});
        m_tree->setMinimumHeight(300);
        m_tree->setUniformRowHeights(true);
        m_tree->setIconSize({20, 20});
        m_tree->setTextElideMode(Qt::ElideMiddle);
        m_tree->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_tree->header()->setStretchLastSection(false);
        m_tree->setColumnWidth(kName, 340);
        m_tree->setColumnWidth(kSize, 100);
        m_tree->setColumnWidth(kFiles, 90);
        m_tree->setColumnWidth(kModified, 160);
        m_tree->setColumnWidth(kDirectory, 340);
        m_tree->setSortingEnabled(true);
        m_tree->sortByColumn(kSize, Qt::DescendingOrder);
        splitter->addWidget(m_tree);

        auto* card = new Card;
        card->setMinimumHeight(300);
        m_path = makeLabel(T("Select a file to preview it."), "muted");
        m_path->setTextInteractionFlags(Qt::TextSelectableByMouse);
        card->body()->addWidget(m_path);
        auto* actions = new WrapRow;
        m_openFolder = makeButton(T("Open the folder"), "folder-open", nullptr, [this] {
            const QFileInfo info(currentPath());
            QDesktopServices::openUrl(QUrl::fromLocalFile(info.isDir() ? info.filePath() : info.path()));
        });
        m_openEditor = makeButton(T("Open in an editor"), "file-pen-line", nullptr, [this] { openEditor(); });
        actions->addWidget(m_openFolder);
        actions->addWidget(m_openEditor);
        card->body()->addLayout(actions);
        m_note = makeLabel({}, "muted");
        card->body()->addWidget(m_note);
        m_preview = new QStackedWidget;
        m_text = new QPlainTextEdit;
        m_text->setObjectName("workPreview");
        m_text->setReadOnly(true);
        m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
        m_text->setStyleSheet(QStringLiteral("font-family: monospace;"));
        m_image = new ImageView;
        m_preview->addWidget(m_text);
        m_preview->addWidget(m_image);
        card->body()->addWidget(m_preview, 1);
        splitter->addWidget(card);
        body()->addWidget(splitter, 1);

        connect(m_tree, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) { expand(item); });
        connect(m_tree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem*, int column) { if (column == kName) updateActions(); });
        connect(m_tree, &QTreeWidget::currentItemChanged, this, [this] { showCurrent(); });
        showCurrent();
        updateActions();
    }

protected:
    void reload() override {
        const int request = ++m_request;
        m_summary->setText(T("Analyzing…"));
        load([](AppContext& context, const TaskContext& task) {
            WorkPageData loaded{context.workFiles.scan(task), {}, {}};
            if (!loaded.sessions) return loaded;
            if (const auto index = SessionIndex::open(context.paths.sessionIndexFile()))
                for (const WorkSession& session : *loaded.sessions)
                    if (!session.sessionId.isEmpty())
                        if (const auto found = (*index)->find(session.sessionId)) loaded.summaries.insert(session.sessionId, *found);
            loaded.editors = context.ide.detect();
            std::erase_if(loaded.editors, [](const IdeEditor& editor) { return editor.path.isEmpty(); });
            return loaded;
        }, [this, request](WorkPageData loaded) {
            if (request != m_request) return; // A newer analysis is running.
            m_sessions.clear();
            m_editors = std::move(loaded.editors);
            if (loaded.sessions) m_sessions = std::move(*loaded.sessions);
            fill(loaded.summaries);
            if (!loaded.sessions) showError(m_shell.window(), loaded.sessions.error());
        });
    }

private:
    /// @param paths What the deletion of the item deletes.
    QTreeWidgetItem* makeItem(const QString& name, const WorkSize& size, const QStringList& paths, bool directory, Qt::CheckState state, bool checkable) const {
        auto* item = new SizeItem;
        item->setText(kName, name);
        item->setToolTip(kName, paths.join(u'\n'));
        item->setText(kSize, formatBytes(size.bytes));
        item->setData(kSize, kSortRole, size.bytes);
        item->setText(kFiles, formatCount(size.files));
        item->setData(kFiles, kSortRole, size.files);
        item->setText(kModified, formatTime(size.modified));
        item->setData(kModified, kSortRole, size.modified);
        for (const int column : {kSize, kFiles}) item->setTextAlignment(column, Qt::AlignRight | Qt::AlignVCenter);
        item->setData(kName, kPathsRole, paths);
        item->setData(kName, kDirectoryRole, directory);
        item->setChildIndicatorPolicy(directory && size.files > 0 ? QTreeWidgetItem::ShowIndicator : QTreeWidgetItem::DontShowIndicatorWhenChildless);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        if (checkable) {
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate);
            item->setCheckState(kName, state);
        }
        return item;
    }

    void fill(const QHash<QString, SessionSummary>& summaries) {
        const auto context = m_shell.context();
        m_tree->clear();
        qint64 total = 0, free = 0;
        QList<QTreeWidgetItem*> items;
        for (const WorkSession& session : m_sessions) {
            const auto summary = summaries.constFind(session.sessionId);
            const bool known = summary != summaries.cend();
            QString name = known && !summary->title.isEmpty() ? summary->title.simplified().left(120) : session.sessionId.isEmpty() ? T("Unknown session") : session.sessionId;
            if (session.inUse) name = T("In use") + QStringLiteral(" – ") + name;
            QTreeWidgetItem* item = makeItem(name, session.size, session.folders, true, Qt::Unchecked, !session.inUse);
            item->setIcon(kName, QIcon(productLogo(context->catalog, session.productId, 20)));
            item->setText(kDirectory, known ? summary->directory : QString());
            item->setToolTip(kDirectory, item->text(kDirectory));
            if (session.inUse) {
                item->setToolTip(kName, T("A running session or another program uses these files, or they have just been written. Close it, then analyze again.") + u'\n' + session.folders.join(u'\n'));
                item->setForeground(kName, Theme::current().state("warning"));
            }
            items << item;
            total += session.size.bytes;
            if (!session.inUse) free += session.size.bytes;
        }
        m_tree->addTopLevelItems(items);
        m_summary->setText(items.isEmpty() ? T("No working file was found.")
                                           : T("Sessions: %1 – Working files: %2 – Can be deleted: %3").arg(formatCount(items.size()), formatBytes(total), formatBytes(free)));
        showCurrent();
        updateActions();
    }

    /// Reads one level: measuring a whole tree of build results at once would be long.
    void expand(QTreeWidgetItem* item) {
        if (item->data(kName, kLoadedRole).toBool()) return;
        item->setData(kName, kLoadedRole, true);
        load([folders = item->data(kName, kPathsRole).toStringList()](AppContext& context, const TaskContext& task) -> Result<std::vector<WorkEntry>> {
            std::vector<WorkEntry> all;
            for (const QString& folder : folders) {
                auto entries = context.workFiles.list(folder, task);
                if (!entries) return entries;
                all.insert(all.end(), std::make_move_iterator(entries->begin()), std::make_move_iterator(entries->end()));
            }
            return all;
        }, [this, item, request = m_request](Result<std::vector<WorkEntry>> entries) {
            if (request != m_request) return; // The item does not exist any more.
            if (!entries) return showError(m_shell.window(), entries.error());
            const bool checkable = item->flags().testFlag(Qt::ItemIsUserCheckable);
            const Qt::CheckState state = checkable && item->checkState(kName) == Qt::Checked ? Qt::Checked : Qt::Unchecked;
            QList<QTreeWidgetItem*> children;
            for (const WorkEntry& entry : *entries) {
                QTreeWidgetItem* child = makeItem(entry.name, entry.size, {entry.path}, entry.directory, state, checkable);
                if (entry.directory) child->setIcon(kName, icon("folder-open", Theme::current().muted));
                children << child;
            }
            item->addChildren(children);
        });
    }

    /// Topmost checked items: deleting a directory deletes its content.
    static QList<QTreeWidgetItem*> selection(QTreeWidgetItem* parent) {
        QList<QTreeWidgetItem*> items;
        for (int i = 0; i < parent->childCount(); ++i) {
            QTreeWidgetItem* child = parent->child(i);
            if (!child->flags().testFlag(Qt::ItemIsUserCheckable)) continue;
            if (child->checkState(kName) == Qt::Checked) items << child;
            else if (child->checkState(kName) == Qt::PartiallyChecked) items << selection(child);
        }
        return items;
    }

    [[nodiscard]] QList<QTreeWidgetItem*> everything() const {
        QList<QTreeWidgetItem*> items;
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
            if (m_tree->topLevelItem(i)->flags().testFlag(Qt::ItemIsUserCheckable)) items << m_tree->topLevelItem(i);
        return items;
    }

    static qint64 bytesOf(const QList<QTreeWidgetItem*>& items) {
        qint64 bytes = 0;
        for (const QTreeWidgetItem* item : items) bytes += item->data(kSize, kSortRole).toLongLong();
        return bytes;
    }

    void updateActions() {
        const auto chosen = selection(m_tree->invisibleRootItem());
        m_removeSelection->setEnabled(!chosen.isEmpty());
        m_removeSelection->setText(chosen.isEmpty() ? T("Delete the selection") : T("Delete the selection") + QStringLiteral(" (%1)").arg(formatBytes(bytesOf(chosen))));
        m_removeAll->setEnabled(!everything().isEmpty());
    }

    void remove(const QList<QTreeWidgetItem*>& items) {
        QStringList paths, names;
        for (const QTreeWidgetItem* item : items) {
            paths << item->data(kName, kPathsRole).toStringList();
            if (names.size() < 10) names << QStringLiteral("• %1 (%2)").arg(item->text(kName), item->text(kSize));
        }
        if (paths.isEmpty()) return;
        if (items.size() > names.size()) names << QStringLiteral("…");
        QString question = T("%1 will be deleted permanently. If you resume these sessions later, the agent will no longer find these files.").arg(formatBytes(bytesOf(items))) + QStringLiteral("\n\n") + names.join(u'\n');
        if (everything().size() < m_tree->topLevelItemCount()) question += QStringLiteral("\n\n") + T("The files in use are kept.");
        if (!confirm(m_shell.window(), T("Working files"), question, T("Delete"), true)) return;
        perform(T("Deleting the working files"), {}, [paths](AppContext& context, const TaskContext& task) {
            auto result = context.workFiles.remove(paths, task);
            Status status;
            if (!result) status = std::unexpected(result.error());
            else if (!result->failures.isEmpty()) status = fail(ErrorCode::Io, QStringLiteral("Some files could not be deleted"), result->failures.mid(0, 50).join(u'\n'));
            context.audit.record("workfiles.delete", paths.mid(0, 20).join(u'\n'), status, result ? QStringLiteral("%1 bytes, %2 files").arg(result->bytes).arg(result->files) : QString());
            return std::pair(std::move(result), status);
        }, [this](const std::pair<Result<RemovalReport>, Status>& done) {
            reload(); // Even after a cancellation: a part is deleted.
            if (done.first && done.first->bytes > 0) m_shell.toast(T("%1 freed").arg(formatBytes(done.first->bytes)));
            if (!done.second) showError(m_shell.window(), done.second.error());
        });
    }

    [[nodiscard]] QString currentPath() const {
        const QTreeWidgetItem* item = m_tree->currentItem();
        return item ? item->data(kName, kPathsRole).toStringList().value(0) : QString();
    }

    void showCurrent() {
        const QString path = currentPath();
        const int request = ++m_previewRequest;
        m_text->clear();
        m_image->setImage({});
        m_preview->setCurrentWidget(m_text);
        m_note->hide();
        m_openFolder->setEnabled(!path.isEmpty());
        m_openEditor->setEnabled(!path.isEmpty());
        m_path->setText(path.isEmpty() ? T("Select a file to preview it.") : path);
        if (path.isEmpty() || m_tree->currentItem()->data(kName, kDirectoryRole).toBool()) return;
        load([path](AppContext&, const TaskContext&) { return readPreview(path); }, [this, request](const Preview& preview) {
            if (request != m_previewRequest) return;
            m_note->setVisible(preview.cut || (!preview.readable && preview.image.isNull()));
            m_note->setText(preview.cut ? T("Only the beginning of the file is shown.") : T("This file has no preview."));
            m_text->setPlainText(preview.text);
            m_image->setImage(preview.image);
            if (!preview.image.isNull()) m_preview->setCurrentWidget(m_image);
        });
    }

    void openEditor() {
        const QFileInfo file(currentPath());
        QMenu menu;
        // The default application of a program or of a launcher would run it.
        if (file.isFile() && !file.isExecutable() && file.suffix() != u"desktop")
            menu.addAction(T("Default application"), this, [file] { QDesktopServices::openUrl(QUrl::fromLocalFile(file.filePath())); });
        for (const IdeEditor& editor : m_editors)
            menu.addAction(editor.name, this, [this, program = editor.path, file] { report(m_shell, TerminalLauncher::launchDetached({program, {file.filePath()}}), {}); });
        if (menu.isEmpty()) return m_shell.toast(T("No code editor was found."), "info");
        menu.exec(m_openEditor->mapToGlobal(QPoint(0, m_openEditor->height())));
    }

    QTreeWidget* m_tree;
    QLabel *m_summary, *m_path, *m_note;
    QPushButton *m_removeSelection, *m_removeAll, *m_openFolder, *m_openEditor;
    QStackedWidget* m_preview;
    QPlainTextEdit* m_text;
    ImageView* m_image;
    std::vector<WorkSession> m_sessions;
    std::vector<IdeEditor> m_editors;
    int m_request{0};
    int m_previewRequest{0};
};

} // namespace

Page* createWorkFilesPage(Shell& shell) { return new WorkFilesPage(shell); }

} // namespace aam

#include "materials.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

namespace materials {
QString choose(QWidget *parent, const QString &root, const QString &current) {
    QDialog dialog(parent);
    dialog.setWindowTitle("CoD4 materials");
    dialog.resize(850, 620);
    Images images(root.toStdString());
    QVBoxLayout layout(&dialog);
    QLineEdit query;
    query.setPlaceholderText("Search material names");
    query.setClearButtonEnabled(true);
    QListWidget list;
    list.setViewMode(QListView::IconMode);
    list.setMovement(QListView::Static);
    list.setResizeMode(QListView::Adjust);
    list.setGridSize({156, 125});
    list.setIconSize({108, 94});
    list.setUniformItemSizes(true);
    list.setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list.setTextElideMode(Qt::ElideMiddle);
    QLabel status;
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout.addWidget(&query);
    layout.addWidget(&list);
    layout.addWidget(&status);
    layout.addWidget(&buttons);
    const auto files = QDir(root + "/raw/materials")
                           .entryList(QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);
    QPixmap placeholder(108, 94);
    placeholder.fill(QColor("#374151"));
    QIcon blank(placeholder);
    QTimer loader;
    loader.setInterval(20);
    auto refill = [&]() {
        list.clear();
        for (const auto &name : files)
            if (name.contains(query.text(), Qt::CaseInsensitive)) {
                auto item = new QListWidgetItem(blank, name, &list);
                item->setToolTip(name);
                if (name == current)
                    list.setCurrentItem(item);
            }
        if (list.currentRow() < 0 && list.count())
            list.setCurrentRow(0);
        if (list.currentItem())
            list.scrollToItem(list.currentItem(), QAbstractItemView::PositionAtCenter);
        status.setText(QString("%1 materials").arg(list.count()));
        buttons.button(QDialogButtonBox::Ok)->setEnabled(list.count() > 0);
        loader.start();
    };
    // Decode only visible tiles, a few per tick, so filtering stays interactive.
    QObject::connect(&loader, &QTimer::timeout, &dialog, [&] {
        int remaining = 4;
        for (int i = 0; i < list.count(); i++) {
            auto item = list.item(i);
            if (item->data(Qt::UserRole).toBool())
                continue;
            auto rect = list.visualItemRect(item);
            if (rect.top() > list.viewport()->height())
                break;
            if (rect.bottom() < 0)
                continue;
            item->setData(Qt::UserRole, true);
            try {
                auto tex = images.load(item->text().toStdString());
                if (tex.cubemap || tex.volume || tex.mip_levels.empty())
                    continue;
                auto it = tex.mip_levels.begin();
                while (std::next(it) != tex.mip_levels.end() && std::max(it->width, it->height) > 256)
                    ++it;
                QImage image(it->pixels.data(), it->width, it->height, QImage::Format_RGB32);
                item->setIcon(QIcon(QPixmap::fromImage(
                    image.scaled(list.iconSize(), Qt::KeepAspectRatio, Qt::SmoothTransformation))));
            } catch (const std::exception &) {
                item->setToolTip(item->text() + " — no preview");
            }
            if (--remaining == 0)
                return;
        }
        loader.stop();
    });
    QObject::connect(list.verticalScrollBar(), &QScrollBar::valueChanged, &dialog,
                     [&] { loader.start(); });
    QObject::connect(&query, &QLineEdit::textChanged, &dialog, refill);
    QObject::connect(&list, &QListWidget::itemDoubleClicked, &dialog, &QDialog::accept);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    refill();
    query.setFocus();
    return dialog.exec() == QDialog::Accepted && list.currentItem() ? list.currentItem()->text()
                                                                    : QString{};
}
} // namespace materials

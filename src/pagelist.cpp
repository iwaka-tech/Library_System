#include "pagelist.h"

#include <QDrag>
#include <QDragMoveEvent>
#include <QMimeData>
#include <QPainter>

#include <algorithm>

PageList::PageList(QWidget *parent)
    : QListWidget(parent)
{
    setViewMode(QListView::IconMode);
    setIconSize(QSize(90, 120));
    setGridSize(QSize(110, 150));
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static); // картинката не се мести сама (вж. pagelist.h)
    setDragDropMode(QAbstractItemView::InternalMove);
    viewport()->setAcceptDrops(true); // setMovement(Static) го изключва
    setSelectionMode(QAbstractItemView::ExtendedSelection);
}

int PageList::targetAt(const QPoint &point) const
{
    for (int i = 0; i < count(); ++i) {
        const QRect cell(visualItemRect(item(i)).topLeft(), gridSize());
        if (point.y() < cell.top() || (point.y() <= cell.bottom() && point.x() < cell.center().x()))
            return i;
    }
    return count();
}

void PageList::moveSelected(int target)
{
    QList<int> rows;
    const QList<QListWidgetItem *> selected = selectedItems();
    for (QListWidgetItem *item : selected)
        rows << row(item);
    std::sort(rows.begin(), rows.end());

    QList<QListWidgetItem *> moved;
    while (!rows.isEmpty()) { // отзад напред, за да не се разместват номерата на останалите
        const int from = rows.takeLast();
        if (from < target)
            --target;
        moved.prepend(takeItem(from));
    }
    if (moved.isEmpty())
        return;
    for (QListWidgetItem *item : std::as_const(moved))
        insertItem(target++, item);
    // Докато страниците ги е нямало, списъкът сам е избрал някоя съседна.
    clearSelection();
    setCurrentItem(moved.first(), QItemSelectionModel::NoUpdate);
    for (QListWidgetItem *item : std::as_const(moved))
        item->setSelected(true);
    emit reordered();
}

void PageList::startDrag(Qt::DropActions)
{
    const QList<QListWidgetItem *> selected = selectedItems();
    if (selected.isEmpty())
        return;
    auto *drag = new QDrag(this); // Qt го изтрива сам
    drag->setMimeData(mimeData(selected));
    drag->setPixmap(selected.first()->icon().pixmap(iconSize() / 2));
    drag->setHotSpot(QPoint(-14, -14)); // виси до курсора, за да се вижда мястото под него
    drag->exec(Qt::MoveAction);
    m_target = -1; // и когато плъзгането е отказано с Esc
    viewport()->update();
}

void PageList::dragMoveEvent(QDragMoveEvent *event)
{
    QAbstractItemView::dragMoveEvent(event); // превърта списъка, когато курсорът стигне края му
    if (event->source() != this) {
        event->ignore();
        return;
    }
    m_target = targetAt(event->position().toPoint());
    event->setDropAction(Qt::MoveAction);
    event->accept();
    viewport()->update();
}

void PageList::dragLeaveEvent(QDragLeaveEvent *event)
{
    QListWidget::dragLeaveEvent(event);
    m_target = -1;
    viewport()->update();
}

void PageList::dropEvent(QDropEvent *event)
{
    stopAutoScroll();
    setState(NoState);
    m_target = -1;
    if (event->source() != this)
        return;
    event->accept();
    moveSelected(targetAt(event->position().toPoint()));
}

void PageList::paintEvent(QPaintEvent *event)
{
    QListWidget::paintEvent(event);
    if (m_target < 0 || count() == 0)
        return;
    const bool atEnd = m_target >= count();
    const QRect cell(visualItemRect(item(atEnd ? count() - 1 : m_target)).topLeft(), gridSize());
    const int x = std::max(1, atEnd ? cell.right() : cell.left() - 2);
    QPainter painter(viewport());
    painter.setPen(QPen(palette().color(QPalette::Highlight), 3));
    painter.drawLine(x, cell.top() + 4, x, cell.bottom() - 4);
}

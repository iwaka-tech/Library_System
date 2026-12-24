#pragma once

#include <QListWidget>

// Снимките на страниците една до друга; редът им се сменя с плъзгане.
//
// QListWidget има вградено плъзгане, но в изглед с картинки то само мести
// картинката по екрана: редът в списъка - и страниците в PDF файла - остават
// както са били. Затова тук пускането е написано отново.
class PageList : public QListWidget
{
    Q_OBJECT

public:
    explicit PageList(QWidget *parent = nullptr);

    // Премества избраните страници пред ред target (count() = най-накрая).
    void moveSelected(int target);
    // Пред кой ред ще попадне страница, пусната на това място.
    int targetAt(const QPoint &point) const;

signals:
    void reordered();

protected:
    void startDrag(Qt::DropActions supportedActions) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void paintEvent(QPaintEvent *event) override; // добавя чертата "ще попадне тук"

private:
    int m_target = -1; // -1 = в момента не се плъзга
};

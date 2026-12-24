#pragma once

// Едно спорно място: изрязък от снимката и под него двата прочита, един под
// друг, за да личи разликата. Библиотекарят избира верния (с мишката или с
// клавишите 1 и 2) или го написва сам.

#include "pagereader.h"

#include <QWidget>

class AnswerButton;
class PhotoCrop;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedLayout;

class ReviewPanel : public QWidget
{
    Q_OBJECT

public:
    explicit ReviewPanel(QWidget *parent = nullptr);

    // number - номерът на страницата, както го вижда библиотекарят.
    void showDispute(int number, const ScannedPage &page, int index);
    void showMessage(const QString &text); // няма какво да се пита

signals:
    void answered(Dispute::Answer answer, const QString &typed);
    void moved(int step); // -1 = предишното място, +1 = следващото
    void takeAllFromGoogle();

private:
    void acceptTyped();

    Dispute m_dispute; // показаното в момента
    QStackedLayout *m_stack = nullptr;
    QLabel *m_message = nullptr;
    QLabel *m_where = nullptr;
    PhotoCrop *m_photo = nullptr;
    AnswerButton *m_ours = nullptr;
    AnswerButton *m_other = nullptr;
    QLabel *m_oursBy = nullptr;
    QLabel *m_otherBy = nullptr;
    QLineEdit *m_typed = nullptr;
    QPushButton *m_all = nullptr;
};

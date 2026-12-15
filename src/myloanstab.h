#pragma once

#include <QWidget>

class QLabel;
class QTableWidget;

// "Моите заемания" - за читател, влязъл със своя университетски имейл.
// Показва само неговите заемания; нищо не може да се променя.
class MyLoansTab : public QWidget
{
    Q_OBJECT

public:
    explicit MyLoansTab(int readerId, QWidget *parent = nullptr);

public slots:
    void refresh();

private:
    int m_readerId = 0;
    QLabel *m_summary = nullptr;
    QTableWidget *m_table = nullptr;
};

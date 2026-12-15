#include "myloanstab.h"

#include "datetableitem.h"
#include "loanservice.h"

#include <QDate>
#include <QHeaderView>
#include <QLabel>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {
enum Column { ColInventoryNo, ColTitle, ColLoanDate, ColDueDate, ColReturnDate, ColState, ColumnCount };
}

MyLoansTab::MyLoansTab(int readerId, QWidget *parent)
    : QWidget(parent)
    , m_readerId(readerId)
{
    m_summary = new QLabel;
    m_summary->setWordWrap(true);

    m_table = new QTableWidget(0, ColumnCount);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Инв. №"), QStringLiteral("Заглавие"),
                                        QStringLiteral("Заето на"), QStringLiteral("Срок"),
                                        QStringLiteral("Върнато на"), QStringLiteral("Състояние")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(ColTitle, QHeaderView::Stretch);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_summary);
    layout->addWidget(m_table, 1);

    refresh();
}

void MyLoansTab::refresh()
{
    if (m_readerId == 0) {
        m_table->hide();
        m_summary->setText(QStringLiteral(
            "Нямате читателска карта с този имейл.\n"
            "Обърнете се към библиотекаря - той ще впише университетския ви имейл в картата."));
        return;
    }

    LoanFilter filter;
    filter.status = LoanFilter::Status::All;
    filter.readerId = m_readerId; // филтърът е в SQL заявката - чужди заемания не се зареждат изобщо
    const QDate today = QDate::currentDate();
    QString error;
    const QList<LoanListItem> items = LoanService().search(filter, today, &error);
    if (!error.isEmpty()) {
        m_summary->setText(error);
        return;
    }

    const QColor red(0xB0, 0x30, 0x30);
    int active = 0;
    int overdue = 0;
    m_table->setSortingEnabled(false);
    m_table->setRowCount(0);
    m_table->setRowCount(int(items.size()));
    for (int row = 0; row < items.size(); ++row) {
        const LoanListItem &item = items.at(row);
        m_table->setItem(row, ColInventoryNo, new QTableWidgetItem(item.inventoryNo));
        m_table->setItem(row, ColTitle, new QTableWidgetItem(item.title));
        m_table->setItem(row, ColLoanDate, new DateTableItem(item.loan.loanDate));
        m_table->setItem(row, ColDueDate, new DateTableItem(item.loan.dueDate));
        m_table->setItem(row, ColReturnDate, new DateTableItem(item.loan.returnDate));

        QString state;
        if (item.loan.isReturned()) {
            state = QStringLiteral("Върнат");
        } else if (item.loan.dueDate < today) {
            state = QStringLiteral("Просрочен с %1 дни").arg(item.overdueDays);
            ++overdue;
        } else {
            state = QStringLiteral("При вас");
        }
        if (!item.loan.isReturned())
            ++active;
        auto *stateItem = new QTableWidgetItem(state);
        if (!item.loan.isReturned() && item.loan.dueDate < today) {
            stateItem->setForeground(red);
            m_table->item(row, ColDueDate)->setForeground(red);
        }
        m_table->setItem(row, ColState, stateItem);
    }
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setSectionResizeMode(ColTitle, QHeaderView::Stretch);

    QString summary = QStringLiteral("Материали при вас: %1.").arg(active);
    if (overdue > 0)
        summary += QStringLiteral(" Просрочени: %1 - моля, върнете ги или ги подновете при библиотекаря.").arg(overdue);
    m_summary->setText(summary);
}

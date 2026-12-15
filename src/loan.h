#pragma once

#include <QDate>
#include <QString>

// Едно заемане (ред от таблицата loans).
struct Loan
{
    int id = 0;
    int materialId = 0;
    int readerId = 0;
    QDate loanDate;
    QDate dueDate;
    QDate returnDate;      // невалидна дата = още не е върнат
    int renewalCount = 0;

    bool isReturned() const { return returnDate.isValid(); }
};

// Ред от списъка със заемания: заемането + данни от materials и readers,
// за да не се търсят отделно за всеки ред.
struct LoanListItem
{
    Loan loan;
    QString inventoryNo;
    QString title;
    QString readerNo;
    QString readerName;
    int overdueDays = 0; // към датата на връщане или към днес, ако не е върнат
};

struct LoanFilter
{
    enum class Status {
        Active,   // невърнати (по подразбиране - това е работата на гишето)
        Overdue,  // невърнати с изтекъл срок
        Returned, // история
        All
    };

    QString text; // заглавие, инвентарен №, читателски №, име на читател
    Status status = Status::Active;
    int readerId = 0; // само заеманията на този читател; 0 = на всички
};

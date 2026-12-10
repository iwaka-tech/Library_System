#pragma once

#include "loan.h"

#include <QDate>
#include <QList>
#include <QString>

#include <optional>

// Бизнес логиката на заемането и връщането (ФИ-4, ФИ-5, ФИ-14).
//
// Тук са всички проверки от бизнес правилата преди заемане, връщане и
// подновяване. Прозорците само извикват тези методи и показват
// съобщението при грешка.
//
// Защо методите получават "today" като параметър, вместо сами да питат
// QDate::currentDate()? Така тестовете могат да "пътуват във времето":
// да заемат на 10 януари и да проверят просрочието на 15 февруари, без
// да чакат. Прозорците подават QDate::currentDate().
class LoanService
{
public:
    // Проверява дали материалът може да бъде зает от читателя (без да
    // записва нищо). При "не" връща false и причината в errorMessage.
    bool canLend(int materialId, int readerId, const QDate &today, QString *errorMessage) const;

    // Заема материала: проверява с canLend() и записва ново заемане със
    // срок според вида на материала. Връща id на заемането или nullopt.
    std::optional<int> lend(int materialId, int readerId, const QDate &today, QString *errorMessage) const;

    // Отбелязва връщането с реалната дата. Връща дните просрочие
    // (0 = в срок) или nullopt при грешка.
    std::optional<int> returnLoan(int loanId, const QDate &returnDate, const QDate &today,
                                  QString *errorMessage) const;

    // Подновява заемането: нов срок = днес + срока за вида материал.
    // Връща новия срок или nullopt при грешка (БП-11).
    std::optional<QDate> renew(int loanId, const QDate &today, QString *errorMessage) const;

    std::optional<Loan> findById(int loanId) const;
    // Незавършеното заемане на материала, ако има такова.
    std::optional<Loan> activeLoanForMaterial(int materialId) const;

    QList<LoanListItem> search(const LoanFilter &filter, const QDate &today,
                               QString *errorMessage = nullptr) const;

    int activeLoanCount(int readerId) const;
    int overdueLoanCount(int readerId, const QDate &today) const;
};

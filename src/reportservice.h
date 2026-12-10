#pragma once

#include "report.h"

#include <QDate>
#include <QString>
#include <QStringList>

// Справките на библиотекаря (ФИ-7…ФИ-10).
//
// Всеки метод изпълнява една SELECT заявка (с JOIN към свързаните таблици)
// и връща готов Report. Справките само ЧЕТАТ - нищо не променят в базата.
//
// "today" се подава отвън по същата причина като в LoanService: просрочието
// зависи от датата, а тестовете трябва да могат да я задават.
class ReportService
{
public:
    // ФИ-7: материали по категория. categoryId = 0 -> всички категории,
    // подредени по категория. Отписаните (изгубени/бракувани) не са част от
    // фонда и не се включват - за тях има филтър в таба "Материали".
    Report materialsByCategory(int categoryId, const QDate &today, QString *errorMessage = nullptr) const;

    // ФИ-8: материали от автор. Търси се част от името, без значение от
    // главни/малки букви: "вазов" намира "Иван Вазов".
    Report materialsByAuthor(const QString &author, const QDate &today, QString *errorMessage = nullptr) const;

    // ФИ-9: читатели с текущо заети материали - по един ред на заемане,
    // подредени по читател, за да са книгите на един човек една под друга.
    Report readersWithLoans(const QDate &today, QString *errorMessage = nullptr) const;

    // ФИ-10: просрочени заемания - най-просрочените отгоре, с телефон и
    // имейл, за да може библиотекарят да се свърже с читателя.
    Report overdueLoans(const QDate &today, QString *errorMessage = nullptr) const;

    // Всички различни автори - за падащото меню на справката по автор.
    QStringList authors() const;
};

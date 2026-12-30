#pragma once

// Как се пише краткото резюме на книга (бутонът „Резюме“): указанията към ИИ
// и проверката на отговора му.
//
// Резюмето се пази и го виждат всички студенти, затова моделът може да
// ползва САМО дадените му източници (вж. booksources.h) и има право да каже,
// че не знае. Безплатните модели се избират случайно и не всички пишат добре
// на български - слаб отговор не се записва.

#include "booksources.h"
#include "edition.h"

#include <QJsonArray>
#include <QList>
#include <QString>

namespace BookSummary {

// Разговорът за AiAssistant::answer().
QJsonArray fromSources(const Edition &book, const QList<BookText> &texts);
// Когато в интернет няма нищо: по първите страници на самата книга.
QJsonArray fromFirstPages(const Edition &book, const QString &pages);

enum class Verdict {
    Good,
    Nothing, // от източниците не се разбира за какво е книгата
    Bad,     // не е на български, твърде кратко, с връзки...
};
// При Good в *summary е готовият текст (един абзац, без Markdown).
Verdict check(const QString &answer, QString *summary);

} // namespace BookSummary

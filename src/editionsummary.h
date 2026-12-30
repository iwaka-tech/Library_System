#pragma once

// Кратките резюмета на книгите от ИИ - бутонът „Резюме“ в приложението на
// студентите (таблици edition_summaries и edition_summary_sources).
//
// Прави ги сървърът (server/src/booksummary.h), по едно на книга. Библиотеката
// отговаря за това, което студентите виждат, затова библиотекарят може да
// изтрие неточно резюме - от прозореца за редакция на изданието.

#include <QDate>
#include <QList>
#include <QString>

#include <optional>

// По какво е написано резюмето.
struct SummarySource
{
    QString name; // „Уикипедия“, „helikon.bg“...
    QString url;  // празно = описанието в самия каталог
};

struct EditionSummary
{
    QString text;
    QList<SummarySource> sources;
    QString model; // кой модел го е написал
    QDate createdOn;
};

class EditionSummaryRepository
{
public:
    std::optional<EditionSummary> find(int editionId) const;
    // Записва го на мястото на старото. createdOn не се ползва - датата е днес.
    bool save(int editionId, const EditionSummary &summary, QString *errorMessage) const;
    // true и когато няма какво да се изтрие.
    bool remove(int editionId, QString *errorMessage) const;
};

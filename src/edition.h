#pragma once

#include <QDate>
#include <QString>
#include <QStringList>

// Електронно издание (ред от таблицата e_editions): данните за книгата
// и файлът ѝ. Физическите екземпляри (materials) са отделна таблица -
// тя остава за етапа, когато библиотеката работи и с хартиени книги.
struct Edition
{
    int id = 0;            // 0 = още не е записано
    QString title;
    QString author;        // празен = неизвестен (в базата NULL)
    int categoryId = 0;    // 0 = без категория
    int year = 0;          // 0 = неизвестна
    QString isbn;          // без тирета; празен = няма
    QString publisher;
    QString language;      // напр. "bg", "en" - както е във файла
    QString description;

    // Файлът. Пазим го под името sha256 (вж. FileStore), а оригиналното
    // име - само за показване и за "Запази като…".
    QString fileName;
    QString format;        // код от EditionFormat: "epub", "pdf"...
    qint64 fileSize = 0;   // байтове
    QString sha256;        // 64 шестнадесетични знака
    QDate addedOn;
};

// Допустимите формати на файловете.
namespace EditionFormat {

// "epub", "pdf", "docx", "doc", "txt", "odt", "mobi", "azw3", "fb2", "cbz", "cbr"
QStringList allCodes();

// "pdf" -> "PDF", "cbz" -> "CBZ (комикс)" ...
QString displayName(const QString &code);

// Код по разширението на файла ("Книга.EPUB" -> "epub"); празен, ако не е позволен.
QString fromFileName(const QString &fileName);

// Филтър за прозореца за избор на файл: "Електронни издания (*.epub *.pdf ...)".
QString fileDialogFilter();

// Проверява, че съдържанието отговаря на разширението ("магически байтове").
// Така файл, преименуван на .pdf, не минава за PDF.
bool contentMatches(const QString &code, const QString &filePath, QString *errorMessage);

// Най-голям допустим файл: 500 MB.
constexpr qint64 MaxFileSize = 500LL * 1024 * 1024;

// "12,4 MB"
QString humanSize(qint64 bytes);

} // namespace EditionFormat

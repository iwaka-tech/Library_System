#pragma once

// Разпознаване на текст (OCR) с Tesseract - безплатна програма с отворен
// код, която трябва да е инсталирана отделно (вж. docs/ocr.md).
// Програмата се стартира като отделен процес (QProcess) - така не се
// налага да се компилира заедно с нашия код.

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

// Един ред текст, разпознат от снимката.
struct OcrLine
{
    QString text;
    int height = 0; // височина на буквите в пиксели - по-големият шрифт е заглавието
    int top = 0;    // позиция отгоре
};

// Какво може да се познае от снимка на корица или заглавна страница.
struct CoverGuess
{
    QString title;
    QString author;
    QString isbn;
    int year = 0;
    QString fullText; // целият разпознат текст - библиотекарят избира от него
};

namespace Ocr {

// Езици за разпознаване: български + английски.
inline const QString Languages = QStringLiteral("bul+eng");

// Пътят до tesseract.exe: от settings.ini ([ocr] tesseract=...), от
// стандартната папка за инсталиране или от PATH. Празен - ако го няма.
QString findTesseract();

// Анализира TSV изхода на Tesseract (таблица с всяка дума и мястото ѝ)
// и я събира в редове.
QList<OcrLine> parseTsv(const QString &tsv);

// Познава заглавие, автор, ISBN и година от редовете:
//  - ISBN: валиден ISBN-10/13 (с проверка на контролната цифра);
//  - заглавие: редовете с най-голям шрифт;
//  - автор: най-големият от останалите редове, който прилича на име.
// Не е сигурно - затова данните се показват за проверка преди запис.
CoverGuess guessFromCover(const QList<OcrLine> &lines);

// Разпознава редовете на една снимка.
std::optional<QList<OcrLine>> recognizeLines(const QString &imagePath, QString *errorMessage);

// Създава PDF с текстов слой (може да се търси и копира текст) от снимки
// на страници, подредени както са в списъка.
bool makeSearchablePdf(const QStringList &imagePaths, const QString &outputPdf, QString *errorMessage);

} // namespace Ocr

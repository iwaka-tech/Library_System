#pragma once

#include "edition.h"

#include <QList>
#include <QString>
#include <QStringList>

class EditionRepository;

// Внасяне на каталог от CSV файл (напр. записан от Excel):
// един ред = едно електронно издание. Задължителна е само колоната с
// файла; останалите допълват или заменят прочетеното от самия файл.
// Категориите, които още не съществуват, се създават.
//
// Заглавен ред (имената са без значение от главни/малки букви):
//   файл;заглавие;автор;категория;година;isbn;издател;език;описание
// или същите на английски: file;title;author;category;year;isbn;publisher;language;description

struct ImportRow
{
    int line = 0;             // номер на реда в CSV файла (за съобщенията)
    QString sourcePath;       // пълен път до файла на изданието
    Edition edition;          // подготвено издание (без категория)
    QString categoryName;     // от CSV; празно = без категория
    bool newCategory = false; // категорията още не съществува
    QString error;            // празно = редът може да се внесе
};

namespace CatalogImport {

// CSV по RFC 4180: полета в кавички, "" вътре в кавички, нов ред в поле.
QList<QStringList> parseCsv(const QString &text, QChar delimiter);

// ; (Excel на български) или , - което се среща повече в заглавния ред.
QChar detectDelimiter(const QString &headerLine);

// UTF-8 (с или без BOM); ако байтовете не са валиден UTF-8 - Windows-1251
// (така записва CSV Excel с български настройки).
QString decode(const QByteArray &bytes);

// Чете CSV файла и проверява всеки ред, без да записва нищо.
QList<ImportRow> preview(const QString &csvPath, const EditionRepository &repository, QString *errorMessage);

// Внася редовете без грешка. За всеки неуспешен ред попълва error.
// Връща броя на внесените.
int importRows(QList<ImportRow> &rows, const EditionRepository &repository);

// Примерен CSV файл (шаблон за библиотекаря). Разделителят трябва да е
// този, който Excel очаква (вж. ReportExport::systemCsvSeparator).
QString templateCsv(QChar delimiter = u';');

} // namespace CatalogImport

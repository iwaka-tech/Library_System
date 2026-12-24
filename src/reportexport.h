#pragma once

#include "report.h"

#include <QString>

// Експорт на справка (ФИ-16) - без прозорци, за да се тества лесно.
//
//  - CSV  : за Excel и други програми за таблици;
//  - HTML : междинен формат за печат и PDF. Прозорецът го подава на
//           QTextDocument, който сам разделя таблицата на страници.
namespace ReportExport {

// Разделител ';' - Excel с български регионални настройки очаква точно
// него, защото запетаята там е десетичен знак.
inline constexpr QChar CsvSeparator = u';';

// Разделителят, който Excel очаква на ТОЗИ компютър: ',' при американски
// регионални настройки на Windows, иначе ';'. С грешния разделител Excel
// слага целия ред в една клетка.
QChar systemCsvSeparator();

// Една клетка, готова за CSV:
//  - ограждане в кавички, ако съдържа разделителя, '"' или нов ред; кавичките
//    вътре се удвояват ("" ) - така е по стандарта RFC 4180;
//  - защита от "CSV injection": стойност, започваща с =, +, - или @,
//    Excel би изпълнил като формула. Затова пред нея се слага апостроф.
QString csvField(const QString &value, QChar separator = CsvSeparator);

// Цялата справка като CSV текст (заглавен ред + редовете, край на ред CRLF).
QString toCsv(const Report &report, QChar separator = CsvSeparator);

// Записва CSV файла в UTF-8 с BOM - без BOM Excel показва кирилицата
// като "йероглифи". Разделителят е systemCsvSeparator().
// Записът е през QSaveFile: при грешка старият файл
// остава непокътнат, вместо да остане наполовина записан.
bool saveCsv(const Report &report, const QString &filePath, QString *errorMessage);

// Справката като HTML документ (заглавие, критерии, дата, таблица, обобщение).
// Целият текст от базата се екранира (<, >, & ...), за да не може заглавие
// като "<b>" да промени вида на документа.
QString toHtml(const Report &report);

// Предложение за име на файл: "prosrocheni-zaemaniya-2026-12-08.csv".
QString suggestedFileName(const Report &report, const QString &extension);

} // namespace ReportExport

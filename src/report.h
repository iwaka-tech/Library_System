#pragma once

#include <QDate>
#include <QList>
#include <QString>
#include <QStringList>

// Готова справка: заглавие, критерии и таблица с текст.
//
// Всички справки (ФИ-7…ФИ-10) връщат един и същ вид резултат. Затова
// показването в таблица, експортът в CSV и печатът/PDF (ФИ-16) са написани
// по ВЕДНЪЖ и работят за всяка справка - и за бъдещите.
//
// Стойностите вече са форматирани за човек (дати "dd.MM.yyyy", "Книга"
// вместо "book"), защото справката е документ: в таблицата, в CSV и на
// хартия трябва да изглежда еднакво.
struct Report
{
    QString title;     // "Просрочени заемания"
    QString criteria;  // "Категория: Детска литература"; празно = без критерии
    QDate date;        // към коя дата е справката
    QString fileStem;  // основа за името на файла: "prosrocheni-zaemaniya"
    QString summary;   // обобщение под таблицата: "Просрочени заемания: 3 · Читатели: 2"

    QStringList headers;
    QList<QStringList> rows;   // всеки ред има толкова клетки, колкото headers
    QList<int> numericColumns; // колони с числа - подравняват се вдясно
    int alertColumn = -1;      // числата > 0 в тази колона (просрочие) се оцветяват в червено

    int rowCount() const { return int(rows.size()); }
};

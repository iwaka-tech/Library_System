#pragma once

// Записва сканирана книга като PDF, в който може да се търси и копира.
//
// Всяка страница е снимката, а върху нея - невидим текст: всяка дума точно
// там, където е на снимката. Окото вижда снимката, а търсенето, маркирането и
// четенето на глас работят с невидимия текст.
//
// Преди това го правеше самият Tesseract, но той записва само своя прочит.
// Тук влиза текстът след всички проверки и поправки. PDF е текстов формат от
// номерирани обекти, а накрая има таблица на кой байт започва всеки от тях.

#include "ocrwords.h"

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QSaveFile>
#include <QString>

class SearchablePdf
{
public:
    // font - шрифт с празни букви (вж. Ocr::invisibleFont). Форматът изисква
    // шрифт и за текст, който не се рисува.
    SearchablePdf(const QString &path, const QByteArray &font);

    // Страниците се пишат една по една, без да се пазят в паметта.
    // Местата на думите са в пикселите на page.
    bool addPage(const QImage &page, const QList<OcrWord> &words);
    // Записва съдържанието и таблицата накрая. Файлът се появява чак сега -
    // ако нещо се провали по средата, не остава половин книга.
    bool finish(const QString &title = {}, const QString &author = {});

    QString errorString() const { return m_file.errorString(); }

private:
    int newObject();
    void write(const QByteArray &data);
    void writeObject(int number, const QByteArray &body);
    void writeStream(int number, const QByteArray &dictionary, const QByteArray &data);

    QSaveFile m_file;
    QList<qint64> m_offsets; // m_offsets[i] = на кой байт започва обект i + 1
    QList<int> m_pages;      // номерата на обектите на страниците
    bool m_ok = true;
};

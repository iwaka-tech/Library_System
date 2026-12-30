#pragma once

// Разпознаване на текст (OCR) с Tesseract - безплатна програма с отворен
// код, която трябва да е инсталирана отделно (вж. docs/ocr.md).
// Програмата се стартира като отделен процес (QProcess) - така не се
// налага да се компилира заедно с нашия код.

#include "ocrwords.h"

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QString>

#include <atomic>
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

// Пътят до tesseract.exe: от settings.ini ([ocr] tesseract=...), до самата
// програма (в готовата папка), от стандартната папка за инсталиране или от
// PATH. Празен - ако го няма.
QString findTesseract();
QString findTesseract(const QString &programFolder);

// Как Tesseract да отдели буквите от хартията.
enum class Light {
    Even,  // една граница тъмно/светло за цялата страница - по-точно при равномерна светлина
    Uneven // отделна граница за всяко място (метод на Sauvola) - чете и при сянка върху листа
};

// Как е подреден текстът на снимката.
enum class Layout {
    Page, // цяла страница - Tesseract сам намира колоните, абзаците и картинките
    Lines // само редове един под друг - чете ги всичките, без да търси друго
};

// Прочита думите на една страница: два прочита (български и английски),
// които вървят едновременно, и избор между тях (вж. ocrwords.h).
// Бавно е (секунди) - вика се от отделна нишка. stop = true го прекъсва.
std::optional<QList<OcrWord>> readWords(const QImage &page, Light light, QString *errorMessage,
                                        const std::atomic_bool *stop = nullptr, Layout layout = Layout::Page);

// Свива рамките на думите до самите букви - readWords() я вика накрая. Когато
// дребните букви се слеят, Tesseract дава на думата рамка, висока колкото целия
// ред, а понякога и дълга до края му. А по рамките после се съди пропуснат ли е
// текст, кое е заглавие, коя дума срещу коя да се сравни и какво да се изреже
// за мрежата.
void fitToInk(QList<OcrWord> *words, const QImage &page);

// С колко градуса по часовниковата стрелка да се завърти страницата, за да
// е изправена: 0, 90, 180 или 270. 0 - и когато не може да се познае.
int rotationToUpright(const QImage &page, const std::atomic_bool *stop = nullptr);

// Събира думите в редове, подредени отгоре надолу. Съвсем несигурните думи се пропускат.
QList<OcrLine> linesOf(const QList<OcrWord> &words);

// Познава заглавие, автор, ISBN и година от редовете:
//  - ISBN: валиден ISBN-10/13 (с проверка на контролната цифра);
//  - заглавие: редовете с най-голям шрифт;
//  - автор: най-големият от останалите редове, който прилича на име.
// Не е сигурно - затова данните се показват за проверка преди запис.
CoverGuess guessFromCover(const QList<OcrLine> &lines);

// Има ли я думата в българския или в английския речник на Tesseract?
bool isKnownWord(const QString &text);

// Съдържанието на tessdata/pdf.ttf - шрифт с празни букви, с който Tesseract
// записва невидимия текст в PDF. Ползва го и нашият SearchablePdf.
QByteArray invisibleFont(QString *errorMessage);

} // namespace Ocr

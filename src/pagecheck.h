#pragma once

// Прочитане на една снимана страница и проверките, за които не трябва нито
// интернет, нито изкуствен интелект: размазана ли е, обърната ли е, отрязана
// ли е, останал ли е непрочетен текст.

#include "ocr.h"

#include <QImage>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>

// Какво се вижда на снимката, без да се чете: къде има "мастило", каква част
// от него не е покрита от прочетена дума и прилича ли непокритото на текст.
struct InkLook
{
    int cells = 0;       // на колко места има нещо тъмно (квадратчета с височината на един ред)
    double unread = 0;   // каква част от тях е извън прочетените думи (0-1)
    double textLike = 0; // каква част от непрочетеното е подредена на редове като текст (0-1)

    // Има ли пропуснат текст (а не просто картинка).
    bool missedText() const { return cells > 60 && unread > 0.15 && textLike > 0.5; }
};

// Резултатът за една страница.
struct PageReading
{
    QImage page;          // снимката, вече изправена (ако е била обърната)
    int rotated = 0;      // с колко градуса е завъртяна (0 = не е пипана)
    QList<OcrWord> words; // местата са в пикселите на page
    QStringList problems; // защо да се снима пак; празно = снимката е добра
    QString error;        // четенето изобщо не е станало (напр. Tesseract го няма)
};

namespace PageCheck {

// Прочита страницата. Ако нещо не е наред, първо опитва сама да го поправи:
//  - пропуснат текст -> чете пак по начина за неравномерна светлина (сянка);
//  - почти нищо не се чете -> проверява дали не е обърната и я завърта.
// Бавно е (секунди) - вика се от отделна нишка.
PageReading read(const QImage &page, const std::atomic_bool *stop = nullptr);

// --- Отделните проверки (чисти функции, за да се тестват) ---

InkLook inkLook(const QImage &page, const QList<OcrWord> &words);

// Средната увереност на Tesseract: около 90 при добра снимка, под 50 при обърната.
double averageConfidence(const QList<OcrWord> &words);

// Текстът върви отдолу нагоре или отгоре надолу: думите са по-високи, отколкото широки.
bool isSideways(const QList<OcrWord> &words);

// Проблемите, които се познават от местата и увереността на думите.
QStringList problemsOf(const QList<OcrWord> &words, const QSize &pageSize, const InkLook &ink);

} // namespace PageCheck

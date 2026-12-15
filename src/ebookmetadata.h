#pragma once

#include <QString>

// Данни, прочетени от самия файл на електронната книга - за да не ги
// въвежда библиотекарят на ръка. Всяко поле може да е празно.
struct EBookMetadata
{
    QString title;
    QString author;
    int year = 0;
    QString isbn;
    QString publisher;
    QString language;
    QString description;
};

namespace EBookMetadataReader {

// Чете данните според формата:
//   EPUB (OPF), DOCX (docProps/core.xml), ODT (meta.xml), FB2 (title-info),
//   PDF (/Info речник и XMP), MOBI/AZW3 (EXTH записи).
// За останалите формати (DOC, TXT, CBZ, CBR) и когато във файла няма
// заглавие, то се взема от името на файла: "Автор - Заглавие.pdf".
EBookMetadata read(const QString &filePath, const QString &format);

// Само от името на файла (използва се и от read()).
EBookMetadata fromFileName(const QString &fileName);

} // namespace EBookMetadataReader

#pragma once

// Видео уроци: кратки видеа "как се прави", които се пускат с бутона
// "Покажи ми" до съответната част на програмата. Видеата не са в кода -
// библиотеката ги слага в папка (вж. docs/tutorials.md):
//   1) <папката на програмата>/tutorials/   - идват с инсталацията;
//   2) %APPDATA%/LibrarySystem/tutorials/  - добавени/сменени по-късно
//      (имат предимство пред тези от инсталацията).
// Името на файла е id на урока + разширение, напр. "upload.mp4".

#include <QList>
#include <QString>
#include <QStringList>

struct Tutorial
{
    QString id;          // "upload" -> upload.mp4
    QString title;       // "Качване на книги"
    QString description; // какво показва видеото
};

namespace Tutorials {

QList<Tutorial> all();
// Урок по id; празен Tutorial (id.isEmpty()), ако няма такъв.
Tutorial byId(const QString &id);
// Поддържани видео формати, по реда на търсене.
QStringList extensions();
// Папките за търсене, по реда на предимство.
QStringList searchFolders();
// Пътят до видеото на урока или празен низ, ако още не е добавено.
// folders = къде да се търси (по подразбиране searchFolders()).
QString findVideo(const QString &id, const QStringList &folders = searchFolders());
// Папката, в която библиотекарят да слага нови видеа (създава се при нужда).
QString userFolder();

} // namespace Tutorials

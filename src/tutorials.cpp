#include "tutorials.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

QList<Tutorial> Tutorials::all()
{
    return {
        {QStringLiteral("upload"), QStringLiteral("Качване на книги"),
         QStringLiteral("Как се качват електронни книги, проверка и поправка на данните, търсене и отваряне.")},
        {QStringLiteral("import"), QStringLiteral("Внасяне на много книги наведнъж"),
         QStringLiteral("Попълване на таблицата в Excel и внасяне на цяла папка с книги.")},
        {QStringLiteral("scan"), QStringLiteral("Сканиране на хартиена книга"),
         QStringLiteral("Снимане на страниците с уеб камерата, проверка на прочетеното и създаване на PDF.")},
        {QStringLiteral("categories"), QStringLiteral("Категории"),
         QStringLiteral("Добавяне, преименуване и изтриване на категории.")},
        {QStringLiteral("students"), QStringLiteral("Студенти и полета на профила"),
         QStringLiteral("Какво попълват студентите и как се добавя ново поле.")},
        {QStringLiteral("statistics"), QStringLiteral("Статистика"),
         QStringLiteral("Най-четените книги, кога се чете, филтри по факултет, курс и форма на обучение.")},
        {QStringLiteral("backup"), QStringLiteral("Архив и възстановяване"),
         QStringLiteral("Архив на друг диск или флашка и връщане на данните от архив.")},
    };
}

Tutorial Tutorials::byId(const QString &id)
{
    for (const Tutorial &t : all())
        if (t.id == id)
            return t;
    return {};
}

QStringList Tutorials::extensions()
{
    // MP4 (H.264) е най-сигурният избор - пуска се навсякъде.
    return {QStringLiteral("mp4"), QStringLiteral("webm"), QStringLiteral("mkv"), QStringLiteral("mov"),
            QStringLiteral("avi"), QStringLiteral("wmv")};
}

QString Tutorials::userFolder()
{
    const QString path = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                             .filePath(QStringLiteral("tutorials"));
    QDir().mkpath(path);
    return path;
}

QStringList Tutorials::searchFolders()
{
    QStringList folders{QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                            .filePath(QStringLiteral("tutorials"))};
    if (QCoreApplication::instance())
        folders << QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("tutorials"));
    return folders;
}

QString Tutorials::findVideo(const QString &id, const QStringList &folders)
{
    if (byId(id).id.isEmpty())
        return {}; // непознат урок - не търсим произволни имена на файлове
    for (const QString &folder : folders) {
        for (const QString &ext : extensions()) {
            const QFileInfo file(QDir(folder).filePath(id + QLatin1Char('.') + ext));
            if (file.isFile() && file.size() > 0)
                return file.absoluteFilePath();
        }
    }
    return {};
}

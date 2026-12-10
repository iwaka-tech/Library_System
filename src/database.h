#pragma once

#include <QString>
#include <QStringList>

// Отговаря за връзката със SQLite базата данни:
//   - отваря (или създава) файла на базата;
//   - включва проверката на външните ключове (PRAGMA foreign_keys);
//   - създава таблиците от schema.sql, ако още ги няма.
//
// Използва "връзката по подразбиране" на Qt (default connection). Затова
// останалите класове могат просто да пишат QSqlQuery query; без да
// подават обект за базата.
class Database
{
public:
    // Къде се пази базата, ако не е казано друго:
    // C:/Users/<потребител>/AppData/Roaming/LibrarySystem/library.db
    // (папката за данни на приложението - там винаги има право на запис,
    // за разлика от Program Files).
    static QString defaultFilePath();

    // Отваря базата във filePath. Специалната стойност ":memory:" създава
    // временна база в паметта - използва се в тестовете.
    // При грешка връща false и записва описание в errorMessage.
    static bool open(const QString &filePath, QString *errorMessage);

    // Затваря връзката (безопасно е да се извика и ако няма отворена).
    static void close();

    // Разделя SQL скрипт на отделни заявки. Нужно е, защото
    // QSqlQuery::exec() изпълнява само ЕДНА заявка наведнъж.
    // Публична е, за да може да се тества.
    static QStringList splitSqlScript(const QString &script);

private:
    static bool createSchema(QString *errorMessage);
    static bool addMissingColumns(QString *errorMessage);
    static bool hasColumn(const QString &table, const QString &column);
};

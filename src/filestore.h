#pragma once

#include <QString>

// Хранилище за файловете на електронните издания.
//
// Всеки файл се пази под името на своя SHA-256 отпечатък:
//   <папка>/ab/ab12…ef.pdf
// Защо:
//  - едно и също съдържание има един и същ отпечатък - лесно се открива
//    дублиран файл, дори да е с друго име;
//  - имената са безопасни (без кирилица, интервали, "..\" и т.н.);
//  - отпечатъкът позволява по-късно да се провери, че файлът не е
//    повреден или подменен.
// Папките по първите 2 знака пазят да няма хиляди файлове в една папка.
//
// Класът е отделен, за да може по-късно (онлайн сървър) да се замени с
// хранилище в облака, без да се променя останалият код.
class FileStore
{
public:
    explicit FileStore(QString rootDir);

    // %APPDATA%/LibrarySystem/files
    static QString defaultRoot();

    // SHA-256 на файла (64 шестнадесетични знака, малки букви); празен при грешка.
    static QString sha256Of(const QString &filePath, QString *errorMessage = nullptr);

    // Къде е (или ще бъде) файлът с този отпечатък и формат.
    QString pathFor(const QString &sha256, const QString &format) const;

    // Копира файла в хранилището. Копира се във временен файл и после
    // се преименува - ако копирането прекъсне, не остава половин файл.
    bool store(const QString &sourcePath, const QString &sha256, const QString &format,
               QString *errorMessage) const;

    bool remove(const QString &sha256, const QString &format) const;

private:
    QString m_root;
};

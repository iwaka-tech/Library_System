#include "datafolder.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTextStream>

QString DataFolder::path()
{
    const QString chosen = QCoreApplication::instance() ? chosenIn(QCoreApplication::applicationDirPath()) : QString();
    // AppDataLocation зависи от QCoreApplication::applicationName(), което се
    // задава в main.cpp и е едно и също в двете програми.
    return chosen.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) : chosen;
}

QString DataFolder::file(const QString &name)
{
    return QDir(path()).filePath(name);
}

QString DataFolder::settingsFile()
{
    return file(QStringLiteral("settings.ini"));
}

QString DataFolder::chosenIn(const QString &programFolder)
{
    const QDir folder(programFolder);
    QFile file(folder.filePath(QStringLiteral("data-folder.txt")));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    // QTextStream прескача и невидимия знак (BOM), който Notepad може да сложи в началото.
    const QString line = QTextStream(&file).readLine().trimmed();
    if (line.isEmpty())
        return {};
    // Пътят е спрямо папката на програмата, освен ако е пълен (D:\Библиотека).
    return QDir::cleanPath(folder.absoluteFilePath(QDir::fromNativeSeparators(line)));
}

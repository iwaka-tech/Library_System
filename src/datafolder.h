#pragma once

#include <QString>

// Папката с данните: базата, файловете на книгите, архивите и настройките.
// Тук питат и програмата на библиотекаря, и студентската страна. Затова
// каченото от библиотекаря веднага се вижда при студентите.
//
//  - В готовата папка (docs/gotova-papka.md) до програмите има файл
//    data-folder.txt. Първият му ред казва къде са данните, напр. "..\данни".
//    Така цялата система е в една папка и се мести на друг компютър.
//  - Без този файл (пускане от Qt Creator) са в %APPDATA%\LibrarySystem.
namespace DataFolder
{
QString path();
// Файл или подпапка в нея, напр. file("library.db").
QString file(const QString &name);
// Настройките на двете програми.
QString settingsFile();
// Какво пише в data-folder.txt в дадената папка. Празно - няма такъв файл.
QString chosenIn(const QString &programFolder);
}

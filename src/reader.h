#pragma once

#include <QDate>
#include <QString>

// Един читател (ред от таблицата readers).
struct Reader
{
    int id = 0;             // 0 = още не е записан в базата
    QString readerNo;       // читателски номер (на картата)
    QString firstName;
    QString lastName;
    QString phone;          // празен = няма (в базата NULL)
    QString email;          // празен = няма (в базата NULL)
    QDate registeredOn;     // невалидна дата = днес (базата слага DEFAULT)
    QDate anonymizedOn;     // невалидна дата = не е анонимизиран

    bool isAnonymized() const { return anonymizedOn.isValid(); }
    QString fullName() const { return firstName + QLatin1Char(' ') + lastName; }
};

#pragma once

#include <QList>
#include <QString>

// Електронен ресурс - външна база данни (Web of Science, Scopus...).
// Програмата не търси в тях, а описва какво съдържат и отваря сайта.
struct EResource
{
    int id = 0;
    QString name;
    QString url;
    QString description;
};

class EResourceRepository
{
public:
    // Име - задължително; адрес - задължителен, само https://.
    static bool validate(const EResource &resource, QString *errorMessage);

    QList<EResource> all(QString *errorMessage = nullptr) const; // по име
    bool insert(EResource &resource, QString *errorMessage) const;
    bool update(const EResource &resource, QString *errorMessage) const;
    bool remove(int id, QString *errorMessage) const;

private:
    bool nameTaken(const QString &name, int exceptId) const;
};

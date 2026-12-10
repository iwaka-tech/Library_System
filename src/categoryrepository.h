#pragma once

#include <QList>
#include <QString>

struct Category
{
    int id = 0;
    QString name;
};

// Достъп до таблицата categories.
class CategoryRepository
{
public:
    // Всички категории, подредени по име.
    QList<Category> all(QString *errorMessage = nullptr) const;
};

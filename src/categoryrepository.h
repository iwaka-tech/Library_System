#pragma once

#include <QList>
#include <QString>

struct Category
{
    int id = 0;
    QString name;
};

// Ред от списъка с категории: категорията + колко материала са в нея.
struct CategoryListItem
{
    Category category;
    int materialCount = 0; // материали (вкл. отписаните) + електронни издания - пречат на изтриването
};

// Достъп до таблицата categories (ФИ-2).
class CategoryRepository
{
public:
    // Всички категории, подредени по име.
    QList<Category> all(QString *errorMessage = nullptr) const;

    // Същото, но с броя на материалите - за прозореца "Категории".
    QList<CategoryListItem> allWithCounts(QString *errorMessage = nullptr) const;

    // Името е задължително и уникално, без значение от главни/малки букви:
    // "Учебници" и "учебници" са една и съща категория.
    // При успех insert() попълва category.id.
    bool insert(Category &category, QString *errorMessage) const;

    // Преименува. Материалите сочат категорията по id, затова новото име
    // се вижда навсякъде, без те да се променят.
    bool update(const Category &category, QString *errorMessage) const;

    // Категория, в която има материали, не се изтрива (БП-15).
    bool remove(int id, QString *errorMessage) const;

private:
    // Проверява името; exceptId е категорията, която се преименува (0 = нова).
    bool checkName(const QString &name, int exceptId, QString *errorMessage) const;
};

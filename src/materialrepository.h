#pragma once

#include "material.h"

#include <QList>
#include <QString>

#include <optional>

// Критерии за търсене. Празно/нулево поле = без ограничение по него.
struct MaterialFilter
{
    enum class Status {
        Any,        // всички, вкл. отписаните
        Available,  // в наличност и не е заемен - може да се заеме
        Borrowed,   // заемен в момента
        WrittenOff  // изгубен или бракуван
    };

    // Търси се в заглавие, автор, инвентарен номер и ISBN,
    // без значение от главни/малки букви.
    QString text;
    int categoryId = 0;  // 0 = всички категории
    Status status = Status::Any;
};

// Ред от резултата при търсене: материалът + данни, изчислени от други таблици.
struct MaterialListItem
{
    Material material;
    QString categoryName; // от таблицата categories
    bool borrowed = false; // има ли незавършено заемане в loans
};

// Слой за достъп до данните (repository) за таблицата materials.
// Само тук има SQL за материалите - прозорците не пишат заявки,
// а извикват тези методи.
//
// Всички методи, които могат да се провалят, връщат false и записват
// разбираемо съобщение в errorMessage.
class MaterialRepository
{
public:
    // Проверява данните ПРЕДИ запис: задължителни полета, допустими стойности.
    // Извиква се от insert() и update(), а и от прозореца за въвеждане.
    static bool validate(const Material &material, QString *errorMessage);

    QList<MaterialListItem> search(const MaterialFilter &filter, QString *errorMessage = nullptr) const;
    std::optional<Material> findById(int id) const;
    std::optional<Material> findByInventoryNo(const QString &inventoryNo) const;

    // При успех попълва material.id с новия идентификатор.
    bool insert(Material &material, QString *errorMessage) const;
    bool update(const Material &material, QString *errorMessage) const;
    bool remove(int id, QString *errorMessage) const;

    // Отписване (изгубен/бракуван) или връщане в наличност - ФИ-12, БП-8.
    // Зает материал не може да се отпише, преди да е върнат.
    bool setStatus(int id, const QString &status, QString *errorMessage) const;

    // Има ли материалът незавършено заемане.
    bool isBorrowed(int id) const;

private:
    // Има ли друг материал (с id, различно от exceptId) със същия инвентарен номер.
    bool inventoryNoTaken(const QString &inventoryNo, int exceptId) const;
};

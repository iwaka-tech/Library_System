#pragma once

#include "material.h"
#include "materialrepository.h"

#include <QDialog>

class QComboBox;
class QLineEdit;
class QSpinBox;

// Прозорец за добавяне на нов или редактиране на съществуващ материал.
// Записът в базата става тук, при натискане на "Запази": ако има грешка,
// прозорецът остава отворен и въведеното не се губи.
class MaterialDialog : public QDialog
{
    Q_OBJECT

public:
    // material.id == 0 -> нов материал; иначе редакция на съществуващ.
    explicit MaterialDialog(const Material &material, QWidget *parent = nullptr);

public slots:
    void accept() override; // извиква се при "Запази"

private:
    Material materialFromFields() const;

    Material m_material;
    MaterialRepository m_repository;

    QLineEdit *m_inventoryNoEdit = nullptr;
    QComboBox *m_typeCombo = nullptr;
    QLineEdit *m_titleEdit = nullptr;
    QLineEdit *m_authorEdit = nullptr;
    QLineEdit *m_isbnEdit = nullptr;
    QComboBox *m_categoryCombo = nullptr;
    QSpinBox *m_yearSpin = nullptr;
    QLineEdit *m_locationEdit = nullptr;
};

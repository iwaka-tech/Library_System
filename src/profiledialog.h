#pragma once

#include "studentrepository.h"

#include <QDialog>
#include <QHash>

class QWidget;

// Формата на студентския профил. Полетата се създават според това,
// което е задал библиотекарят (вид, задължителност, избори).
// preview = само преглед от библиотекаря - нищо не се записва.
class ProfileDialog : public QDialog
{
    Q_OBJECT

public:
    ProfileDialog(const QList<StudentField> &fields, const QHash<int, QString> &values,
                  bool preview, QWidget *parent = nullptr);
    QHash<int, QString> values() const;

private:
    void accept() override;

    QList<StudentField> m_fields;
    QHash<int, QWidget *> m_editors; // field id -> поле за въвеждане
    bool m_preview = false;
};

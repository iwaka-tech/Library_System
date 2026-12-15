#include "profiledialog.h"

#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpressionValidator>

ProfileDialog::ProfileDialog(const QList<StudentField> &fields, const QHash<int, QString> &values, bool preview,
                             QWidget *parent)
    : QDialog(parent)
    , m_fields(fields)
    , m_preview(preview)
{
    setWindowTitle(preview ? QStringLiteral("Преглед на студентския профил") : QStringLiteral("Вашият профил"));
    setMinimumWidth(460);
    auto *form = new QFormLayout(this);
    auto *intro = new QLabel(QStringLiteral("Попълнете данните си. Полетата със * са задължителни."));
    intro->setWordWrap(true);
    form->addRow(intro);

    for (const StudentField &f : fields) {
        const QString value = values.value(f.id);
        QWidget *editor = nullptr;
        if (f.kind == FieldKind::Choice) {
            auto *combo = new QComboBox;
            combo->addItem(QStringLiteral("— изберете —"), QString());
            for (const QString &o : f.options)
                combo->addItem(o, o);
            combo->setCurrentIndex(qMax(0, combo->findData(value)));
            editor = combo;
        } else if (f.kind == FieldKind::Date) {
            // Календар с граници - не може да се въведе невалидна или бъдеща дата.
            auto *date = new QDateEdit;
            date->setCalendarPopup(true);
            date->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
            date->setDateRange(QDate(1900, 1, 1), QDate::currentDate());
            date->setSpecialValueText(QStringLiteral("—"));
            date->setDate(value.isEmpty() ? date->minimumDate() : QDate::fromString(value, Qt::ISODate));
            editor = date;
        } else {
            auto *line = new QLineEdit(value);
            line->setMaxLength(200);
            if (f.kind == FieldKind::Number)
                line->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9]*")), line));
            if (f.kind == FieldKind::Phone)
                line->setPlaceholderText(QStringLiteral("напр. 0888 123 456"));
            editor = line;
        }
        m_editors.insert(f.id, editor);
        form->addRow(f.label + (f.required ? QStringLiteral("*:") : QStringLiteral(":")), editor);
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(preview ? QStringLiteral("Провери") : QStringLiteral("Запази"));
    buttons->button(QDialogButtonBox::Cancel)->setText(preview ? QStringLiteral("Затвори") : QStringLiteral("Отказ"));
    connect(buttons, &QDialogButtonBox::accepted, this, &ProfileDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    form->addRow(buttons);
}

QHash<int, QString> ProfileDialog::values() const
{
    QHash<int, QString> result;
    for (auto it = m_editors.constBegin(); it != m_editors.constEnd(); ++it) {
        if (auto *combo = qobject_cast<QComboBox *>(it.value()))
            result.insert(it.key(), combo->currentData().toString());
        else if (auto *date = qobject_cast<QDateEdit *>(it.value()))
            result.insert(it.key(), date->date() == date->minimumDate() ? QString() : date->date().toString(Qt::ISODate));
        else if (auto *line = qobject_cast<QLineEdit *>(it.value()))
            result.insert(it.key(), line->text().trimmed());
    }
    return result;
}

void ProfileDialog::accept()
{
    QString error;
    if (!StudentRepository::validateProfile(m_fields, values(), &error)) {
        QMessageBox::warning(this, windowTitle(), error);
        return;
    }
    if (m_preview) {
        QMessageBox::information(this, windowTitle(), QStringLiteral("Данните са валидни."));
        return;
    }
    QDialog::accept();
}

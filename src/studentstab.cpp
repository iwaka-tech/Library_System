#include "studentstab.h"

#include "profiledialog.h"

#include "tutorialdialog.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

// Прозорец за едно поле. Връща false при "Отказ".
bool editFieldDialog(QWidget *parent, StudentField &field)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(field.id == 0 ? QStringLiteral("Ново поле") : QStringLiteral("Редакция на поле"));
    dialog.setMinimumWidth(420);
    auto *label = new QLineEdit(field.label);
    label->setMaxLength(100);
    auto *kind = new QComboBox;
    for (const QString &code : FieldKind::allCodes())
        kind->addItem(FieldKind::displayName(code), code);
    kind->setCurrentIndex(qMax(0, kind->findData(field.kind)));
    auto *options = new QPlainTextEdit(field.options.join(QLatin1Char('\n')));
    options->setPlaceholderText(QStringLiteral("по една възможност на ред"));
    auto *required = new QCheckBox(QStringLiteral("Задължително"));
    required->setChecked(field.required);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Запази"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отказ"));

    auto *form = new QFormLayout(&dialog);
    form->addRow(QStringLiteral("Име*:"), label);
    form->addRow(QStringLiteral("Вид:"), kind);
    form->addRow(QStringLiteral("Възможности:"), options);
    form->addRow(QString(), required);
    form->addRow(buttons);
    // Възможностите имат смисъл само за "избор от списък".
    auto updateOptions = [&] { options->setEnabled(kind->currentData() == FieldKind::Choice); };
    QObject::connect(kind, &QComboBox::currentIndexChanged, &dialog, updateOptions);
    updateOptions();

    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        StudentField candidate = field;
        candidate.label = label->text();
        candidate.kind = kind->currentData().toString();
        candidate.options = options->toPlainText().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        candidate.required = required->isChecked();
        QString error;
        if (!StudentRepository::validateField(candidate, &error)) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), error);
            return;
        }
        field = candidate;
        dialog.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    return dialog.exec() == QDialog::Accepted;
}

// Стойност за показване: датите като дд.ММ.гггг.
QString displayValue(const StudentField &f, const QString &value)
{
    if (f.kind == FieldKind::Date && !value.isEmpty())
        return QDate::fromString(value, Qt::ISODate).toString(QStringLiteral("dd.MM.yyyy"));
    return value;
}

} // namespace

// --- StudentsTab ------------------------------------------------------------

StudentsTab::StudentsTab(QWidget *parent)
    : QWidget(parent)
{
    m_search = new QLineEdit;
    m_search->setPlaceholderText(QStringLiteral("Търси по имейл, име или попълнени данни…"));
    m_search->setClearButtonEnabled(true);
    auto *fieldsButton = new QPushButton(QStringLiteral("Полета на профила…"));
    fieldsButton->setToolTip(QStringLiteral("Какво попълва студентът при първи вход"));
    auto *top = new QHBoxLayout;
    top->addWidget(m_search, 1);
    top->addWidget(fieldsButton);
    top->addWidget(TutorialUi::showMeButton(QStringLiteral("students")));

    m_table = new QTableWidget;
    m_table->horizontalHeader()->setSortIndicator(0, Qt::AscendingOrder); // от А към Я; Qt сам би започнал отзад напред
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_summary = new QLabel;
    m_remove = new QPushButton(QStringLiteral("Изтрий профила"));
    m_remove->setToolTip(QStringLiteral("Изтрива попълнените лични данни (при поискване от студента)"));
    auto *bottom = new QHBoxLayout;
    bottom->addWidget(m_summary, 1);
    bottom->addWidget(m_remove);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(top);
    layout->addWidget(m_table, 1);
    layout->addLayout(bottom);

    connect(m_search, &QLineEdit::textChanged, this, &StudentsTab::refresh);
    connect(fieldsButton, &QPushButton::clicked, this, &StudentsTab::editFields);
    connect(m_remove, &QPushButton::clicked, this, &StudentsTab::removeSelected);
    connect(m_table, &QTableWidget::itemSelectionChanged, this,
            [this] { m_remove->setEnabled(!m_table->selectedItems().isEmpty()); });
    refresh();
}

void StudentsTab::refresh()
{
    const QList<StudentField> fields = m_repository.fields();
    const QList<Student> students = m_repository.students();
    // Колоните зависят от полетата, които е задал библиотекарят.
    QStringList headers{QStringLiteral("Имейл"), QStringLiteral("Име")};
    for (const StudentField &f : fields)
        headers << f.label;
    headers << QStringLiteral("Профил") << QStringLiteral("Последен вход");
    m_table->setSortingEnabled(false);
    m_table->clear();
    m_table->setColumnCount(int(headers.size()));
    m_table->setHorizontalHeaderLabels(headers);
    m_table->setRowCount(0);

    const QString text = m_search->text().trimmed();
    int complete = 0;
    for (const Student &s : students) {
        QStringList cells{s.email, s.name};
        for (const StudentField &f : fields)
            cells << displayValue(f, s.values.value(f.id));
        if (!text.isEmpty() && !cells.join(QLatin1Char('\n')).contains(text, Qt::CaseInsensitive))
            continue;
        const bool done = StudentRepository::validateProfile(fields, s.values, nullptr);
        complete += done ? 1 : 0;
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        for (int c = 0; c < cells.size(); ++c)
            m_table->setItem(row, c, new QTableWidgetItem(cells[c]));
        auto *state = new QTableWidgetItem(done ? QStringLiteral("Попълнен") : QStringLiteral("Непълен"));
        state->setForeground(done ? QColor(0x2E, 0x7D, 0x32) : QColor(0xB0, 0x30, 0x30));
        m_table->setItem(row, int(cells.size()), state);
        m_table->setItem(row, int(cells.size()) + 1,
                         new QTableWidgetItem(s.lastLogin.toString(QStringLiteral("dd.MM.yyyy HH:mm"))));
    }
    m_table->setSortingEnabled(true);
    m_table->resizeColumnsToContents();
    m_summary->setText(students.isEmpty()
                           ? QStringLiteral("Още няма студенти. Те се появяват тук след първия си вход.")
                           : QStringLiteral("Студенти: %1, с попълнен профил: %2").arg(m_table->rowCount()).arg(complete));
    m_remove->setEnabled(false);
}

void StudentsTab::editFields()
{
    StudentFieldsDialog(this).exec();
    refresh();
}

void StudentsTab::removeSelected()
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty())
        return;
    const QString email = m_table->item(selected.first()->row(), 0)->text();
    if (QMessageBox::question(this, QStringLiteral("Изтриване на профил"),
                              QStringLiteral("Да се изтрият ли всички данни на %1?\n"
                                             "При следващ вход студентът ще попълни профила отново.").arg(email),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    QString error;
    if (!m_repository.removeStudent(email, &error))
        QMessageBox::warning(this, QStringLiteral("Изтриване на профил"), error);
    refresh();
}

// --- StudentFieldsDialog ----------------------------------------------------

StudentFieldsDialog::StudentFieldsDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Полета на студентския профил"));
    resize(620, 420);
    auto *info = new QLabel(QStringLiteral(
        "Студентът попълва тези полета при първия си вход. Ако добавите ново задължително поле, "
        "студентите ще го попълнят при следващия си вход."));
    info->setWordWrap(true);

    m_table = new QTableWidget(0, 4);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Поле"), QStringLiteral("Вид"),
                                        QStringLiteral("Задължително"), QStringLiteral("Попълнено от")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int c = 1; c < 4; ++c)
        m_table->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);

    auto *add = new QPushButton(QStringLiteral("Добави…"));
    auto *edit = new QPushButton(QStringLiteral("Редактирай…"));
    auto *remove = new QPushButton(QStringLiteral("Изтрий"));
    auto *up = new QPushButton(QStringLiteral("▲"));
    auto *down = new QPushButton(QStringLiteral("▼"));
    up->setToolTip(QStringLiteral("Нагоре"));
    down->setToolTip(QStringLiteral("Надолу"));
    auto *previewButton = new QPushButton(QStringLiteral("Преглед на формата…"));
    auto *close = new QPushButton(QStringLiteral("Затвори"));
    for (QPushButton *b : {add, edit, remove, up, down, previewButton, close})
        b->setAutoDefault(false);
    auto *buttons = new QHBoxLayout;
    for (QPushButton *b : {add, edit, remove, up, down})
        buttons->addWidget(b);
    buttons->addStretch();
    buttons->addWidget(previewButton);
    buttons->addWidget(close);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(info);
    layout->addWidget(m_table, 1);
    layout->addLayout(buttons);

    connect(add, &QPushButton::clicked, this, &StudentFieldsDialog::addField);
    connect(edit, &QPushButton::clicked, this, &StudentFieldsDialog::editField);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, &StudentFieldsDialog::editField);
    connect(remove, &QPushButton::clicked, this, &StudentFieldsDialog::removeField);
    connect(up, &QPushButton::clicked, this, [this] { move(-1); });
    connect(down, &QPushButton::clicked, this, [this] { move(+1); });
    connect(previewButton, &QPushButton::clicked, this, &StudentFieldsDialog::preview);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    refresh();
}

int StudentFieldsDialog::selectedId() const
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    return selected.isEmpty() ? 0 : m_table->item(selected.first()->row(), 0)->data(Qt::UserRole).toInt();
}

void StudentFieldsDialog::refresh(int selectId)
{
    m_fields = m_repository.fields();
    m_table->setRowCount(int(m_fields.size()));
    for (int row = 0; row < m_fields.size(); ++row) {
        const StudentField &f = m_fields.at(row);
        auto *label = new QTableWidgetItem(f.label);
        label->setData(Qt::UserRole, f.id);
        if (f.kind == FieldKind::Choice)
            label->setToolTip(f.options.join(QLatin1Char('\n')));
        m_table->setItem(row, 0, label);
        m_table->setItem(row, 1, new QTableWidgetItem(FieldKind::displayName(f.kind)));
        m_table->setItem(row, 2, new QTableWidgetItem(f.required ? QStringLiteral("Да") : QStringLiteral("Не")));
        m_table->setItem(row, 3, new QTableWidgetItem(QStringLiteral("%1 студ.").arg(m_repository.valueCount(f.id))));
        if (f.id == selectId)
            m_table->selectRow(row);
    }
}

void StudentFieldsDialog::addField()
{
    StudentField field;
    while (editFieldDialog(this, field)) {
        QString error;
        if (m_repository.addField(field, &error)) {
            refresh(field.id);
            return;
        }
        QMessageBox::warning(this, windowTitle(), error);
    }
}

void StudentFieldsDialog::editField()
{
    const int id = selectedId();
    for (StudentField field : m_fields) {
        if (field.id != id)
            continue;
        while (editFieldDialog(this, field)) {
            QString error;
            if (m_repository.updateField(field, &error)) {
                refresh(id);
                return;
            }
            QMessageBox::warning(this, windowTitle(), error);
        }
        return;
    }
}

void StudentFieldsDialog::removeField()
{
    const int id = selectedId();
    if (id == 0)
        return;
    const int filled = m_repository.valueCount(id);
    const QString text = filled > 0 ? QStringLiteral("Полето е попълнено от %1 студ. Данните ще бъдат изтрити.\n"
                                                     "Да се изтрие ли?").arg(filled)
                                    : QStringLiteral("Да се изтрие ли полето?");
    if (QMessageBox::question(this, windowTitle(), text, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        != QMessageBox::Yes)
        return;
    QString error;
    if (!m_repository.removeField(id, &error))
        QMessageBox::warning(this, windowTitle(), error);
    refresh();
}

void StudentFieldsDialog::move(int delta)
{
    const int id = selectedId();
    if (id != 0 && m_repository.moveField(id, delta, nullptr))
        refresh(id);
}

void StudentFieldsDialog::preview()
{
    ProfileDialog(m_fields, {}, /*preview=*/true, this).exec();
}

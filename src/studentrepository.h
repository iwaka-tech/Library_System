#pragma once

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

// Видове полета в студентския профил.
namespace FieldKind {
inline const QString Text = QStringLiteral("text");
inline const QString Number = QStringLiteral("number");   // само цифри (напр. факултетен номер)
inline const QString Choice = QStringLiteral("choice");   // избор от списък
inline const QString Phone = QStringLiteral("phone");
inline const QString Date = QStringLiteral("date");       // пази се като гггг-ММ-дд
QStringList allCodes();
QString displayName(const QString &code);
} // namespace FieldKind

// Едно поле от профила - определя го библиотекарят.
struct StudentField
{
    int id = 0;
    QString label;          // "Факултетен номер"
    QString kind = FieldKind::Text;
    QStringList options;    // само за Choice
    bool required = false;
    int position = 0;       // ред във формата
};

// Студент, влизал поне веднъж, + попълнените му стойности.
struct Student
{
    QString email;
    QString name;
    QDateTime firstLogin;
    QDateTime lastLogin;
    QHash<int, QString> values; // field id -> стойност
};

// Профилите на студентите (таблици student_fields, students, student_values).
class StudentRepository
{
public:
    // --- полета (библиотекарят) ---
    static bool validateField(const StudentField &field, QString *errorMessage);
    QList<StudentField> fields(QString *errorMessage = nullptr) const; // по position
    bool addField(StudentField &field, QString *errorMessage) const;
    bool updateField(const StudentField &field, QString *errorMessage) const;
    bool removeField(int id, QString *errorMessage) const;
    bool moveField(int id, int delta, QString *errorMessage) const; // -1 нагоре, +1 надолу
    int valueCount(int fieldId) const; // колко студенти са попълнили полето

    // --- профил (студентът) ---
    // Проверява една стойност според вида на полето. Празна стойност е
    // грешка само при задължително поле.
    static bool validateValue(const StudentField &field, const QString &value, QString *errorMessage);
    static bool validateProfile(const QList<StudentField> &fields, const QHash<int, QString> &values,
                                QString *errorMessage);

    // Записва вход (създава студента при първи вход).
    bool recordLogin(const QString &email, const QString &name, QString *errorMessage) const;
    // Проверява и записва всички стойности наведнъж (транзакция).
    bool saveProfile(const QString &email, const QHash<int, QString> &values, QString *errorMessage) const;
    // Попълнени ли са всички задължителни полета - и добавените по-късно.
    bool isProfileComplete(const QString &email) const;

    QList<Student> students(QString *errorMessage = nullptr) const;
    std::optional<Student> student(const QString &email) const;
    // Изтрива профила (право на изтриване на личните данни).
    bool removeStudent(const QString &email, QString *errorMessage) const;
};

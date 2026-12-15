#pragma once

#include <QString>
#include <QStringList>

#include <optional>

// Кой е влязъл в програмата и какво може да прави.
enum class UserRole {
    Librarian, // пълен достъп
    Reader     // само преглед: каталог, своите заемания, бази данни
};

struct UserSession
{
    QString email;
    QString name;
    UserRole role = UserRole::Reader;
    int readerId = 0;              // читателската карта с този имейл; 0 = няма
    bool firstLibrarian = false;   // току-що е станал първият библиотекар
    bool isLibrarian() const { return role == UserRole::Librarian; }
};

// Таблицата librarians и определянето на ролята при вход.
class AccessRepository
{
public:
    // Университетски имейл ли е: нещо@<domain>, без значение от главни/малки.
    static bool isDomainEmail(const QString &email, const QString &domain);

    QStringList librarians(QString *errorMessage = nullptr) const;
    bool isLibrarian(const QString &email) const;
    bool addLibrarian(const QString &email, const QString &domain, QString *errorMessage) const;
    // Не може да премахнеш себе си - така винаги остава поне един библиотекар.
    bool removeLibrarian(const QString &email, const QString &currentEmail, QString *errorMessage) const;

    // Определя ролята на потребител, който вече е доказал имейла си чрез Google.
    // Ако още няма нито един библиотекар, първият влязъл става библиотекар
    // (това е настройката при инсталиране - вж. docs/google-login.md).
    std::optional<UserSession> sessionFor(const QString &email, const QString &name,
                                          QString *errorMessage) const;

    // Читателската карта (неанонимизирана) с този имейл; 0 = няма.
    int readerIdForEmail(const QString &email) const;
};

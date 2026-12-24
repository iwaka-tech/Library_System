#pragma once

// Сесии за вход в сървъра (таблица api_sessions).
//
// След успешен вход клиентът получава случаен токен (в бисквитка за
// уеб приложението). В базата се пази само SHA-256 на токена: ако някой
// прочете базата, не може да "влезе" с хешовете.

#include <QString>

#include <optional>

struct ApiUser
{
    QString email;
    QString name;
    QString role; // "student" или "librarian"
    bool isLibrarian() const { return role == QLatin1String("librarian"); }
};

class ApiSessions
{
public:
    // Нова сесия за validDays дни. Връща токена (показва се само веднъж).
    QString create(const ApiUser &user, int validDays, QString *errorMessage) const;
    // Потребителят на валидна (неизтекла) сесия.
    std::optional<ApiUser> find(const QString &token) const;
    void remove(const QString &token) const;

    static QString hash(const QString &token); // SHA-256, 64 шестнадесетични знака
};

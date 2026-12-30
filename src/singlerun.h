#pragma once

#include <QLockFile>
#include <QString>

// Една програма - едно копие върху същите данни. Второто щракване върху
// иконата показва вече отворения прозорец, вместо да отвори още един.
class SingleRun
{
public:
    // lockPath - файл в папката с данни, който програмата държи отворен.
    // Спре ли (дори с грешка), Windows го освобождава сам.
    explicit SingleRun(const QString &lockPath);

    // false = друго копие вече работи.
    bool isFirst() const { return m_first; }

    // Изнася напред прозореца на другото копие. false = то няма прозорец (още
    // се стартира или е пуснато от друг потребител на компютъра).
    bool showRunning() const;

private:
    QLockFile m_lock;
    bool m_first = true;
};

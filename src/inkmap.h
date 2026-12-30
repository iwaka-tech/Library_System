#pragma once

// Кои точки от една снимка са "мастило" - букви, черти, картинки.
//
// Тъмно е онова, което е поне с 14% по-тъмно от СРЕДНОТО ОКОЛО СЕБЕ СИ - така
// сянка върху листа не се брои за текст.

#include <QImage>
#include <QList>
#include <QRect>

#include <vector>

class InkMap
{
public:
    // Празна карта.
    InkMap(int width, int height);
    // gray е сива снимка. around: средното се смята от толкова точки на всяка страна.
    InkMap(const QImage &gray, int around);

    int width() const { return m_width; }
    int height() const { return m_height; }
    QRect rect() const { return QRect(0, 0, m_width, m_height); }

    // Извън снимката няма мастило.
    bool at(int x, int y) const { return rect().contains(x, y) && m_ink[index(x, y)]; }
    int count(const QRect &box) const; // колко точки в box са мастило
    void add(const QRect &box) { set(box, true); }
    void erase(const QRect &box) { set(box, false); }

    // Рамките на петната от допрени точки. Обикновено едно петно е една буква.
    QList<QRect> blobs() const;

private:
    size_t index(int x, int y) const { return size_t(y) * size_t(m_width) + size_t(x); }
    void set(const QRect &box, bool ink);

    int m_width = 0, m_height = 0;
    std::vector<bool> m_ink;
};

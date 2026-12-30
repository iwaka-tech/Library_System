#include "inkmap.h"

#include <algorithm>

InkMap::InkMap(int width, int height)
    : m_width(width)
    , m_height(height)
    , m_ink(size_t(width) * size_t(height), false)
{
}

InkMap::InkMap(const QImage &gray, int around)
    : InkMap(gray.width(), gray.height())
{
    // Средното за всеки правоъгълник се смята с 4 събирания от таблица със суми:
    // sums[y][x] = сборът на всички точки вляво и нагоре от (x, y).
    std::vector<quint32> sums(size_t(m_width + 1) * size_t(m_height + 1), 0);
    const auto sum = [&sums, this](int x, int y) -> quint32 & { return sums[size_t(y) * size_t(m_width + 1) + size_t(x)]; };
    for (int y = 0; y < m_height; ++y) {
        const uchar *row = gray.constScanLine(y);
        quint32 rowSum = 0;
        for (int x = 0; x < m_width; ++x) {
            rowSum += row[x];
            sum(x + 1, y + 1) = sum(x + 1, y) + rowSum;
        }
    }
    for (int y = 0; y < m_height; ++y) {
        const uchar *row = gray.constScanLine(y);
        const int top = std::max(0, y - around), bottom = std::min(m_height, y + around + 1);
        for (int x = 0; x < m_width; ++x) {
            const int left = std::max(0, x - around), right = std::min(m_width, x + around + 1);
            const double mean = double(sum(right, bottom) - sum(left, bottom) - sum(right, top) + sum(left, top))
                                / ((right - left) * (bottom - top));
            m_ink[index(x, y)] = row[x] < mean * 0.86;
        }
    }
}

int InkMap::count(const QRect &box) const
{
    int count = 0;
    const QRect inside = box & rect();
    for (int y = inside.top(); y <= inside.bottom(); ++y)
        for (int x = inside.left(); x <= inside.right(); ++x)
            count += m_ink[index(x, y)] ? 1 : 0;
    return count;
}

void InkMap::set(const QRect &box, bool ink)
{
    const QRect inside = box & rect();
    for (int y = inside.top(); y <= inside.bottom(); ++y)
        for (int x = inside.left(); x <= inside.right(); ++x)
            m_ink[index(x, y)] = ink;
}

QList<QRect> InkMap::blobs() const
{
    QList<QRect> blobs;
    InkMap left = *this; // обходените точки се изтриват от това копие
    QList<QPoint> next;  // точки, чиито съседи още не са проверени
    for (int y = 0; y < m_height; ++y) {
        for (int x = 0; x < m_width; ++x) {
            if (!left.m_ink[index(x, y)])
                continue;
            QRect blob;
            left.m_ink[index(x, y)] = false;
            next << QPoint(x, y);
            while (!next.isEmpty()) {
                const QPoint point = next.takeLast();
                blob |= QRect(point, QSize(1, 1));
                for (int nearY = point.y() - 1; nearY <= point.y() + 1; ++nearY) {
                    for (int nearX = point.x() - 1; nearX <= point.x() + 1; ++nearX) {
                        if (left.at(nearX, nearY)) {
                            left.m_ink[index(nearX, nearY)] = false;
                            next << QPoint(nearX, nearY);
                        }
                    }
                }
            }
            blobs << blob;
        }
    }
    return blobs;
}

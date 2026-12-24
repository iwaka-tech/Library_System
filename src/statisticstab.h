#pragma once

#include "readingstats.h"

#include <QWidget>

class QComboBox;
class QDateEdit;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QTableWidget;

// Стълбовидна диаграма - нарисувана с QPainter (без отделна библиотека).
class BarChart : public QWidget
{
    Q_OBJECT

public:
    BarChart(const QString &title, const QStringList &labels, QWidget *parent = nullptr);
    void setValues(const QList<int> &values);
    QSize minimumSizeHint() const override { return {320, 170}; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_title;
    QStringList m_labels;
    QList<int> m_values;
};

// Таб "Статистика": кои заглавия, автори и категории се четат и кога.
// Без имена: базата не пази кой студент какво е чел (вж. readingstats.h).
class StatisticsTab : public QWidget
{
    Q_OBJECT

public:
    explicit StatisticsTab(QWidget *parent = nullptr);

public slots:
    void refresh();

private:
    void updateView(); // преизчислява с текущия филтър
    void applyPreset(int index);
    void reloadGroups();
    StatsFilter currentFilter() const;
    void exportCsv();

    ReadingStats m_stats;
    QComboBox *m_period = nullptr;
    QDateEdit *m_from = nullptr;
    QDateEdit *m_to = nullptr;
    // По едно падащо меню за всяко поле "избор от списък" (Факултет, Курс...).
    QHBoxLayout *m_groupRow = nullptr;
    QList<QComboBox *> m_groupCombos; // data на комбото = field id
    QString m_groupsSignature;        // за да не ги създаваме наново, ако полетата не са сменени
    QLabel *m_summary = nullptr;
    QLabel *m_empty = nullptr;
    QPushButton *m_export = nullptr;
    QTableWidget *m_editions = nullptr;
    QComboBox *m_groupBy = nullptr;   // какво показва дясната таблица: категории или автори
    QTableWidget *m_groups = nullptr;
    BarChart *m_weekdays = nullptr;
    BarChart *m_hours = nullptr;
};

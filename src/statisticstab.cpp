#include "statisticstab.h"

#include "report.h"
#include "reportexport.h"
#include "studentrepository.h"

#include "tutorialdialog.h"
#include <QComboBox>
#include <QDateEdit>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QAbstractItemView>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

// --- BarChart ---------------------------------------------------------------

BarChart::BarChart(const QString &title, const QStringList &labels, QWidget *parent)
    : QWidget(parent)
    , m_title(title)
    , m_labels(labels)
    , m_values(labels.size(), 0)
{
}

void BarChart::setValues(const QList<int> &values)
{
    m_values = values;
    update(); // прерисуване
}

void BarChart::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPalette pal = palette();
    const QFontMetrics fm = fontMetrics();
    const int titleH = fm.height() + 6;
    const int labelH = fm.height() + 4;
    p.setPen(pal.color(QPalette::WindowText));
    p.drawText(QRect(0, 0, width(), titleH), Qt::AlignLeft | Qt::AlignVCenter, m_title);

    const int n = int(m_values.size());
    if (n == 0)
        return;
    int maxValue = 0;
    for (int v : m_values)
        maxValue = qMax(maxValue, v);
    const QRectF area(0, titleH + fm.height(), width(), height() - titleH - fm.height() - labelH);
    const qreal slot = area.width() / n;
    const qreal barW = qMax<qreal>(2, slot * 0.7);
    const QColor bar = pal.color(QPalette::Highlight);
    // При много стълбове (24 часа) подписваме през един, за да не се застъпват.
    const int labelStep = fm.horizontalAdvance(QStringLiteral("00")) + 6 > slot ? 2 : 1;
    for (int i = 0; i < n; ++i) {
        const qreal h = maxValue > 0 ? area.height() * m_values[i] / maxValue : 0;
        const QRectF r(area.left() + i * slot + (slot - barW) / 2, area.bottom() - h, barW, h);
        p.fillRect(r, bar);
        p.setPen(pal.color(QPalette::WindowText));
        if (m_values[i] > 0) // числото над стълба
            p.drawText(QRectF(r.left() - 10, r.top() - fm.height(), r.width() + 20, fm.height()), Qt::AlignCenter,
                       QString::number(m_values[i]));
        if (i % labelStep == 0)
            p.drawText(QRectF(area.left() + i * slot - 10, area.bottom() + 2, slot + 20, labelH), Qt::AlignCenter,
                       m_labels.value(i));
    }
    p.setPen(pal.color(QPalette::Mid));
    p.drawLine(area.bottomLeft(), area.bottomRight());
}

// --- StatisticsTab ----------------------------------------------------------

namespace {

QTableWidget *makeTable(const QStringList &headers)
{
    auto *t = new QTableWidget(0, int(headers.size()));
    t->setHorizontalHeaderLabels(headers);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->verticalHeader()->hide();
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    return t;
}

QTableWidgetItem *number(int value)
{
    auto *item = new QTableWidgetItem;
    item->setData(Qt::DisplayRole, value); // число -> подрежда се като число
    item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return item;
}

QTableWidgetItem *text(const QString &value)
{
    return new QTableWidgetItem(value);
}

// Избор на период: номерата съвпадат с реда в падащото меню.
enum Period { Today, LastWeek, LastMonth, Last3Months, Last6Months, Last12Months, AllTime, CustomPeriod };

} // namespace

StatisticsTab::StatisticsTab(QWidget *parent)
    : QWidget(parent)
{
    m_period = new QComboBox;
    m_period->addItems({QStringLiteral("Днес"), QStringLiteral("Последната седмица"),
                        QStringLiteral("Последния месец"), QStringLiteral("Последните 3 месеца"),
                        QStringLiteral("Последните 6 месеца"), QStringLiteral("Последните 12 месеца"),
                        QStringLiteral("Всичко"), QStringLiteral("Избран период")});
    m_from = new QDateEdit;
    m_to = new QDateEdit;
    for (QDateEdit *d : {m_from, m_to}) {
        d->setCalendarPopup(true);
        d->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
        d->setDateRange(QDate(2000, 1, 1), QDate::currentDate());
    }
    m_export = new QPushButton(QStringLiteral("Експорт в CSV…"));

    auto *top = new QHBoxLayout;
    top->addWidget(new QLabel(QStringLiteral("Период:")));
    top->addWidget(m_period);
    top->addWidget(new QLabel(QStringLiteral("от")));
    top->addWidget(m_from);
    top->addWidget(new QLabel(QStringLiteral("до")));
    top->addWidget(m_to);
    top->addStretch();
    top->addWidget(m_export);
    top->addWidget(TutorialUi::showMeButton(QStringLiteral("statistics")));

    // Втори ред: филтрите по група студенти - менютата се добавят в reloadGroups().
    m_groupRow = new QHBoxLayout;

    m_summary = new QLabel;
    QFont big = m_summary->font();
    big.setPointSizeF(big.pointSizeF() * 1.15);
    m_summary->setFont(big);
    m_empty = new QLabel; // текстът зависи от причината - вж. updateView()
    m_empty->setWordWrap(true);

    m_editions = makeTable({QStringLiteral("Издание"), QStringLiteral("Автор"), QStringLiteral("Категория"),
                            QStringLiteral("Четения"), QStringLiteral("Време")});
    // Заглавието взима свободното място; авторът и категорията са с
    // фиксирана (но разтегляема с мишката) ширина - иначе заглавието се свива.
    m_editions->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int c : {1, 2}) {
        m_editions->horizontalHeader()->setSectionResizeMode(c, QHeaderView::Interactive);
        m_editions->setColumnWidth(c, 150);
    }
    m_groupBy = new QComboBox;
    m_groupBy->addItems({QStringLiteral("По категории"), QStringLiteral("По автори")});
    m_groups = makeTable({QString(), QStringLiteral("Четения"), QStringLiteral("Време")});
    m_groups->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);

    QStringList hours;
    for (int h = 0; h < 24; ++h)
        hours << QStringLiteral("%1").arg(h, 2, 10, QLatin1Char('0'));
    m_weekdays = new BarChart(QStringLiteral("По дни от седмицата"),
                              {QStringLiteral("пон"), QStringLiteral("вт"), QStringLiteral("ср"), QStringLiteral("чет"),
                               QStringLiteral("пет"), QStringLiteral("съб"), QStringLiteral("нед")});
    m_hours = new BarChart(QStringLiteral("По час на деня"), hours);

    auto *grid = new QGridLayout;
    grid->addWidget(new QLabel(QStringLiteral("<b>Най-четени издания</b>")), 0, 0);
    grid->addWidget(m_groupBy, 0, 1, Qt::AlignLeft);
    grid->addWidget(m_editions, 1, 0);
    grid->addWidget(m_groups, 1, 1);
    grid->addWidget(m_weekdays, 2, 0, 1, 1);
    grid->addWidget(m_hours, 2, 1, 1, 1);
    grid->setColumnStretch(0, 3);
    grid->setColumnStretch(1, 2);
    grid->setRowStretch(1, 3);
    grid->setRowStretch(2, 2);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(top);
    layout->addLayout(m_groupRow);
    layout->addWidget(m_summary);
    layout->addWidget(m_empty);
    layout->addLayout(grid, 1);

    connect(m_period, &QComboBox::currentIndexChanged, this, &StatisticsTab::applyPreset);
    // Ръчна смяна на датите -> "Избран период".
    for (QDateEdit *d : {m_from, m_to})
        connect(d, &QDateEdit::userDateChanged, this, [this] {
            if (m_period->currentIndex() != CustomPeriod) {
                const QSignalBlocker block(m_period);
                m_period->setCurrentIndex(CustomPeriod);
            }
            updateView();
        });
    connect(m_groupBy, &QComboBox::currentIndexChanged, this, &StatisticsTab::updateView);
    connect(m_export, &QPushButton::clicked, this, &StatisticsTab::exportCsv);

    reloadGroups();
    m_period->setCurrentIndex(LastMonth); // по подразбиране
    applyPreset(LastMonth);
}

void StatisticsTab::applyPreset(int index)
{
    const QDate today = QDate::currentDate();
    QDate from;
    switch (index) {
    // "Последната седмица" = днес и 6-те дни преди това (7 дни общо);
    // месеците са календарни: от 17.09 до 17.12 са "последните 3 месеца".
    case Today: from = today; break;
    case LastWeek: from = today.addDays(-6); break;
    case LastMonth: from = today.addMonths(-1).addDays(1); break;
    case Last3Months: from = today.addMonths(-3).addDays(1); break;
    case Last6Months: from = today.addMonths(-6).addDays(1); break;
    case Last12Months: from = today.addMonths(-12).addDays(1); break;
    case AllTime: from = m_from->minimumDate(); break;
    default: return; // "Избран период" - датите остават
    }
    {
        // Без сигнали - иначе всяка промяна на дата би сменила избора на "Избран период".
        const QSignalBlocker b1(m_from), b2(m_to);
        m_from->setDate(from);
        m_to->setDate(today);
    }
    updateView();
}

void StatisticsTab::reloadGroups()
{
    // Филтрите = полетата "избор от списък" от профила (Факултет, Курс,
    // Форма на обучение...). Всяко поле има собствено меню с "Всички" +
    // възможностите му. Ако полетата не са сменени, менютата остават
    // (и избраното в тях се запазва).
    QList<StudentField> choiceFields;
    QStringList signature;
    for (const StudentField &f : StudentRepository().fields()) {
        if (f.kind != FieldKind::Choice)
            continue;
        choiceFields << f;
        signature << QString::number(f.id) + f.label + f.options.join(QLatin1Char('|'));
    }
    if (signature.join(QLatin1Char('\n')) == m_groupsSignature)
        return;
    m_groupsSignature = signature.join(QLatin1Char('\n'));

    // Запомняме избраното, за да го върнем след пресъздаването.
    QMap<int, QString> selected;
    for (QComboBox *combo : std::as_const(m_groupCombos))
        if (combo->currentIndex() > 0)
            selected.insert(combo->property("fieldId").toInt(), combo->currentText());
    // Изтриваме старите менюта и надписи.
    while (QLayoutItem *item = m_groupRow->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    m_groupCombos.clear();

    if (choiceFields.isEmpty())
        return;
    m_groupRow->addWidget(new QLabel(QStringLiteral("Студенти:")));
    for (const StudentField &f : choiceFields) {
        auto *combo = new QComboBox;
        combo->setProperty("fieldId", f.id);
        combo->addItem(QStringLiteral("Всички"));
        combo->addItems(f.options);
        combo->setToolTip(f.label);
        // Дългите имена (факултетите) не разтягат реда - в списъка се виждат целите.
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(f.options.join(QString()).size() > 60 ? 22 : 8);
        combo->view()->setMinimumWidth(combo->view()->sizeHintForColumn(0) + 30);
        const int index = combo->findText(selected.value(f.id));
        combo->setCurrentIndex(index > 0 ? index : 0);
        connect(combo, &QComboBox::currentIndexChanged, this, &StatisticsTab::updateView);
        m_groupRow->addSpacing(8);
        m_groupRow->addWidget(new QLabel(f.label + QLatin1Char(':')));
        m_groupRow->addWidget(combo);
        m_groupCombos << combo;
    }
    auto *clear = new QPushButton(QStringLiteral("Изчисти"));
    clear->setToolTip(QStringLiteral("Всички студенти"));
    connect(clear, &QPushButton::clicked, this, [this] {
        for (QComboBox *combo : std::as_const(m_groupCombos)) {
            const QSignalBlocker block(combo);
            combo->setCurrentIndex(0);
        }
        updateView();
    });
    m_groupRow->addSpacing(8);
    m_groupRow->addWidget(clear);
    m_groupRow->addStretch();
}

StatsFilter StatisticsTab::currentFilter() const
{
    StatsFilter filter;
    if (m_period->currentIndex() != AllTime) { // "Всичко" - без граници
        filter.from = m_from->date();
        filter.to = m_to->date();
    }
    for (QComboBox *combo : m_groupCombos)
        if (combo->currentIndex() > 0) // 0 = "Всички"
            filter.profile.insert(combo->property("fieldId").toInt(), combo->currentText());
    return filter;
}

void StatisticsTab::refresh()
{
    reloadGroups(); // при отваряне на таба: полетата на профила може да са сменени
    updateView();
}

void StatisticsTab::updateView()
{
    const StatsFilter filter = currentFilter();
    QString error;
    const StatsSummary s = m_stats.summary(filter, &error).value_or(StatsSummary{});
    if (!error.isEmpty())
        QMessageBox::warning(this, QStringLiteral("Статистика"), error);
    m_summary->setText(QStringLiteral("Четения: <b>%1</b> &nbsp;·&nbsp; Издания: <b>%2</b> &nbsp;·&nbsp; "
                                      "Време за четене: <b>%3</b>")
                           .arg(s.sessions).arg(s.editions).arg(ReadingStats::formatMinutes(s.minutes)));
    const bool tooSmall = m_stats.groupTooSmall(filter);
    m_empty->setText(tooSmall ? QStringLiteral("В тази група има под %1 студенти. Статистика за нея не се показва, "
                                               "за да не личи кой какво чете.").arg(ReadingStats::MinGroupSize)
                              : QStringLiteral("Още няма данни за този избор. Статистиката се попълва, когато "
                                               "студентите четат издания от студентското приложение."));
    m_empty->setVisible(s.sessions == 0);
    m_export->setEnabled(!tooSmall);

    const QList<StatsRow> editions = m_stats.topEditions(filter, 50);
    m_editions->setSortingEnabled(false);
    m_editions->setRowCount(int(editions.size()));
    for (int i = 0; i < editions.size(); ++i) {
        const StatsRow &r = editions[i];
        for (const auto &[column, value] : {std::pair{0, r.name}, {1, r.author}, {2, r.category}}) {
            QTableWidgetItem *item = text(value);
            item->setToolTip(value); // целият текст, ако не се събира
            m_editions->setItem(i, column, item);
        }
        m_editions->setItem(i, 3, number(r.sessions));
        m_editions->setItem(i, 4, text(ReadingStats::formatMinutes(r.minutes)));
    }
    const bool byAuthor = m_groupBy->currentIndex() == 1;
    const QList<StatsRow> groups = byAuthor ? m_stats.authors(filter, 50) : m_stats.categories(filter);
    m_groups->horizontalHeaderItem(0)->setText(byAuthor ? QStringLiteral("Автор") : QStringLiteral("Категория"));
    m_groups->setRowCount(int(groups.size()));
    for (int i = 0; i < groups.size(); ++i) {
        const StatsRow &r = groups[i];
        QTableWidgetItem *item = text(r.name);
        item->setToolTip(r.name);
        m_groups->setItem(i, 0, item);
        m_groups->setItem(i, 1, number(r.sessions));
        m_groups->setItem(i, 2, text(ReadingStats::formatMinutes(r.minutes)));
    }
    m_weekdays->setValues(m_stats.byWeekday(filter));
    m_hours->setValues(m_stats.byHour(filter));
}

void StatisticsTab::exportCsv()
{
    // Същият формат като справките (кирилица в Excel, защита от CSV injection).
    const StatsFilter filter = currentFilter();
    Report report;
    report.title = QStringLiteral("Най-четени издания");
    report.date = QDate::currentDate();
    report.fileStem = QStringLiteral("statistika-chetene");
    QStringList criteria;
    if (filter.from.isValid())
        criteria << QStringLiteral("Период: %1 – %2").arg(filter.from.toString(QStringLiteral("dd.MM.yyyy")),
                                                          filter.to.toString(QStringLiteral("dd.MM.yyyy")));
    for (QComboBox *combo : std::as_const(m_groupCombos))
        if (combo->currentIndex() > 0)
            criteria << QStringLiteral("%1: %2").arg(combo->toolTip(), combo->currentText());
    report.criteria = criteria.join(QStringLiteral("; "));
    report.headers = {QStringLiteral("Издание"), QStringLiteral("Автор"), QStringLiteral("Категория"),
                      QStringLiteral("Четения"), QStringLiteral("Минути")};
    report.numericColumns = {3, 4};
    for (const StatsRow &r : m_stats.topEditions(filter, 0))
        report.rows.append({r.name, r.author, r.category, QString::number(r.sessions), QString::number(r.minutes)});
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Експорт в CSV"),
                                                      ReportExport::suggestedFileName(report, QStringLiteral("csv")),
                                                      QStringLiteral("CSV (*.csv)"));
    if (path.isEmpty())
        return;
    QString error;
    if (!ReportExport::saveCsv(report, path, &error))
        QMessageBox::warning(this, QStringLiteral("Експорт в CSV"), error);
}

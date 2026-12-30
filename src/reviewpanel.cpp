#include "reviewpanel.h"

#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QShortcut>
#include <QStackedLayout>
#include <QStyleOptionButton>
#include <QStylePainter>
#include <QVBoxLayout>

#include <algorithm>

// Изрязък от снимката около едно място, с рамка около него.
class PhotoCrop : public QWidget
{
public:
    PhotoCrop() { setMinimumHeight(84); }

    void show(const QString &path, const QRect &box, int letterHeight)
    {
        if (path != m_path) { // съседните места са на същата страница - не я зареждаме пак
            m_path = path;
            m_page = QImage(path);
        }
        m_box = box;
        m_letter = std::max(8, letterHeight);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), palette().dark());
        if (m_page.isNull())
            return;
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        // Буквите стават високи около 26 точки, но мястото трябва да се
        // вижда цялото, заедно с малко от текста около него.
        const double scale = std::min({26.0 / m_letter, 0.75 * width() / m_box.width(), 0.75 * height() / m_box.height()});
        painter.translate(QRectF(rect()).center());
        painter.scale(scale, scale);
        painter.translate(-QRectF(m_box).center());
        painter.drawImage(0, 0, m_page);
        QPen frame(QColor(0xE6, 0x51, 0x00), 2);
        frame.setCosmetic(true); // дебелината не зависи от увеличението
        painter.setPen(frame);
        const int margin = m_letter / 4;
        painter.drawRect(m_box.adjusted(-margin, -margin, margin, margin));
    }

private:
    QString m_path;
    QImage m_page;
    QRect m_box;
    int m_letter = 20;
};

// Бутон с един прочит: клавиш и текст, подравнени отляво. Така двата прочита
// стоят буква под буква. Дългият текст се съкращава по средата.
class AnswerButton : public QPushButton
{
public:
    explicit AnswerButton(const QString &key)
        : m_key(key)
    {
        QFont big = font();
        big.setPointSizeF(big.pointSizeF() * 1.45);
        setFont(big);
        setCheckable(true); // при връщане назад се вижда какво е избрано
        setAutoDefault(false);
        setFocusPolicy(Qt::NoFocus); // интервалът снима, а не натиска бутона
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFixedHeight(fontMetrics().height() + 16);
    }

    void show(const QString &reading, bool chosen)
    {
        m_reading = reading;
        setToolTip(reading);
        setChecked(chosen);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QStylePainter painter(this);
        QStyleOptionButton option;
        initStyleOption(&option);
        painter.drawControl(QStyle::CE_PushButtonBevel, option);
        const QRect inside = rect().adjusted(12, 0, -12, 0);
        painter.setPen(palette().color(QPalette::Disabled, QPalette::ButtonText));
        painter.drawText(inside, Qt::AlignLeft | Qt::AlignVCenter, m_key);
        const QRect text = inside.adjusted(fontMetrics().horizontalAdvance(m_key) + 14, 0, 0, 0);
        if (!m_reading.isEmpty())
            painter.setPen(option.palette.color(QPalette::ButtonText));
        const QString shown = m_reading.isEmpty() ? QStringLiteral("(тук няма текст)") : m_reading;
        painter.drawText(text, Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(shown, Qt::ElideMiddle, text.width()));
    }

private:
    QString m_key;
    QString m_reading;
};

namespace {

// "З" и "3" изглеждат почти еднакво. Ако разликата е такава, казваме я с думи.
QString digitOrLetter(const QString &text, const QString &other)
{
    if (text.size() != other.size())
        return {};
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i] == other[i])
            continue;
        if (text[i].isDigit() && other[i].isLetter())
            return QStringLiteral(", цифра %1").arg(text[i]);
        if (text[i].isLetter() && other[i].isDigit())
            return QStringLiteral(", буква %1").arg(text[i]);
        return {};
    }
    return {};
}

} // namespace

ReviewPanel::ReviewPanel(QWidget *parent)
    : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_message = new QLabel;
    m_message->setAlignment(Qt::AlignCenter);
    m_message->setWordWrap(true);

    m_where = new QLabel;
    auto *back = new QPushButton(QStringLiteral("‹"));
    auto *forward = new QPushButton(QStringLiteral("›"));
    back->setToolTip(QStringLiteral("Предишното място"));
    forward->setToolTip(QStringLiteral("Следващото място"));
    for (QPushButton *b : {back, forward}) {
        b->setFixedWidth(34);
        b->setAutoDefault(false);
        b->setFocusPolicy(Qt::NoFocus);
    }
    auto *top = new QHBoxLayout;
    top->addWidget(m_where, 1);
    top->addWidget(back);
    top->addWidget(forward);

    m_photo = new PhotoCrop;
    m_ours = new AnswerButton(QStringLiteral("1"));
    m_other = new AnswerButton(QStringLiteral("2"));
    m_oursBy = new QLabel;
    m_otherBy = new QLabel;
    m_typed = new QLineEdit;
    m_typed->setToolTip(QStringLiteral("Поправете текста и натиснете Enter"));
    m_all = new QPushButton;
    m_all->setAutoDefault(false);
    m_all->setFocusPolicy(Qt::NoFocus);
    // Мястото им остава и когато са скрити - бутоните да не се местят под мишката.
    for (QWidget *hidden : {static_cast<QWidget *>(m_all), static_cast<QWidget *>(m_other), static_cast<QWidget *>(m_otherBy)}) {
        QSizePolicy keepPlace = hidden->sizePolicy();
        keepPlace.setRetainSizeWhenHidden(true);
        hidden->setSizePolicy(keepPlace);
    }

    auto *answers = new QGridLayout;
    answers->setColumnStretch(0, 1);
    answers->addWidget(m_ours, 0, 0);
    answers->addWidget(m_oursBy, 0, 1);
    answers->addWidget(m_other, 1, 0);
    answers->addWidget(m_otherBy, 1, 1);
    answers->addWidget(m_typed, 2, 0);
    answers->addWidget(new QLabel(QStringLiteral("друго (Enter)")), 2, 1);

    auto *question = new QWidget;
    auto *column = new QVBoxLayout(question);
    column->setContentsMargins(0, 0, 0, 0);
    column->addLayout(top);
    column->addWidget(m_photo, 1);
    column->addLayout(answers);
    column->addWidget(m_all, 0, Qt::AlignLeft);

    m_stack = new QStackedLayout(this);
    m_stack->addWidget(m_message);
    m_stack->addWidget(question);

    connect(back, &QPushButton::clicked, this, [this] { emit moved(-1); });
    connect(forward, &QPushButton::clicked, this, [this] { emit moved(1); });
    connect(m_ours, &QPushButton::clicked, this, [this] { emit answered(Dispute::Answer::Ours, {}); });
    connect(m_other, &QPushButton::clicked, this, [this] { emit answered(Dispute::Answer::Other, {}); });
    connect(m_typed, &QLineEdit::returnPressed, this, &ReviewPanel::acceptTyped);
    connect(m_all, &QPushButton::clicked, this, &ReviewPanel::takeAllFromGoogle);
    // Клавишите не пречат на писането: полето за текст ги взема преди тях.
    const auto key = [this](Qt::Key k, AnswerButton *button) {
        connect(new QShortcut(QKeySequence(k), this), &QShortcut::activated, button, [button] {
            if (button->isVisible())
                button->click();
        });
    };
    key(Qt::Key_1, m_ours);
    key(Qt::Key_2, m_other);
}

void ReviewPanel::showMessage(const QString &text)
{
    m_message->setText(text);
    m_stack->setCurrentIndex(0);
}

void ReviewPanel::showDispute(int number, const ScannedPage &page, int index)
{
    m_dispute = page.text.disputes.at(index);
    const auto answer = m_dispute.answer;
    m_where->setText(QStringLiteral("<b>Стр. %1</b> · място %2 от %3%4")
                         .arg(number).arg(index + 1).arg(page.text.disputes.size())
                         .arg(answer == Dispute::Answer::Open ? QString() : QStringLiteral(" · отговорено")));
    m_photo->show(page.imagePath, m_dispute.box, OcrWords::usualHeight(page.words, 20));
    m_ours->show(m_dispute.ours, answer == Dispute::Answer::Ours);
    m_other->show(m_dispute.other, answer == Dispute::Answer::Other);
    m_oursBy->setText((page.checkedBy ? QStringLiteral("програмата") : QStringLiteral("първи прочит"))
                      + digitOrLetter(m_dispute.ours, m_dispute.other));
    m_otherBy->setText((page.checkedBy ? QStringLiteral("ИИ") : QStringLiteral("втори прочит"))
                       + digitOrLetter(m_dispute.other, m_dispute.ours));
    // Никой не е прочел мястото: остава да се напише или да се каже, че е петно.
    const bool unread = m_dispute.ours.isEmpty() && m_dispute.other.isEmpty();
    // Около петното и двамата са прочели едно и също. Пита се липсва ли нещо.
    const bool same = m_dispute.covered && m_dispute.other == m_dispute.ours;
    if (unread)
        m_oursBy->setText(QStringLiteral("само петно"));
    else if (same)
        m_oursBy->setText(QStringLiteral("нищо не липсва"));
    m_other->setVisible(!unread && !same);
    m_otherBy->setVisible(!unread && !same);
    m_typed->setPlaceholderText(unread ? QStringLiteral("Какво пише тук?") : QString());
    // Полето е попълнено, за да се смени само сгрешената буква.
    m_typed->setText(answer == Dispute::Answer::Typed ? m_dispute.typed
                     : m_dispute.ours.isEmpty()       ? m_dispute.other
                                                      : m_dispute.ours);
    const int open = page.text.open();
    // Само за Google: на лоша снимка мрежата е права едва в половината места.
    m_all->setVisible(page.checkedBy == SecondReader::Google && open > 1);
    m_all->setText(QStringLiteral("Приеми Google за всички %1 места на страницата").arg(open));
    m_stack->setCurrentIndex(1);
}

void ReviewPanel::acceptTyped()
{
    const QString text = m_typed->text().simplified();
    setFocus(); // за да работят пак клавишите 1, 2 и интервал
    if (text == m_dispute.ours)
        emit answered(Dispute::Answer::Ours, {});
    else if (text == m_dispute.other)
        emit answered(Dispute::Answer::Other, {});
    else
        emit answered(Dispute::Answer::Typed, text);
}

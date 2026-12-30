#include "inquiriestab.h"

#include "tutorialdialog.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>

namespace {

enum Filter { Waiting, All }; // съвпада с реда в падащото меню

QString askedBy(const Inquiry &q)
{
    if (q.anonymous)
        return QStringLiteral("Анонимен");
    return q.student.faculty.isEmpty() ? q.student.name : q.student.name + QStringLiteral(", ") + q.student.faculty;
}

QString dateText(const QDate &date)
{
    return date.toString(QStringLiteral("dd.MM.yyyy"));
}

// Разговорът като HTML. Всичко, писано от студента, минава през
// toHtmlEscaped(): ако прати <img> или <a>, то се вижда като текст.
QString conversationHtml(const Inquiry &q)
{
    QString html;
    if (!q.about.isEmpty()) {
        // За натискане става само адресът на статия (DOI). Друг адрес от
        // студента може да води навсякъде, затова остава обикновен текст.
        static const QRegularExpression doi(QStringLiteral("(https://doi\\.org/\\S+)$"));
        html += QStringLiteral("<p>За: ")
                + q.about.toHtmlEscaped().replace(doi, QStringLiteral("<a href=\"\\1\">\\1</a>"))
                + QStringLiteral("</p>");
    }
    for (const InquiryMessage &m : q.messages) {
        // Всички %1...%5 се заместват наведнъж: "%4" в текста на студента си
        // остава "%4". С .arg(a).arg(b) би се заместило и то.
        html += QStringLiteral("<p style=\"margin-left:%1px\"><a name=\"%2\"></a><b>%3</b> · %4<br>%5</p>")
                    .arg(m.fromLibrary ? QStringLiteral("32") : QStringLiteral("0"), QString::number(m.id),
                         m.fromLibrary ? QStringLiteral("Библиотеката") : askedBy(q).toHtmlEscaped(), dateText(m.date),
                         m.text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>")));
    }
    return html;
}

} // namespace

InquiriesTab::InquiriesTab(QWidget *parent)
    : QWidget(parent)
{
    m_filter = new QComboBox;
    m_filter->addItems({QStringLiteral("Чакат отговор"), QStringLiteral("Всички")});
    auto *top = new QHBoxLayout;
    top->addWidget(m_filter);
    top->addStretch();
    top->addWidget(TutorialUi::showMeButton(QStringLiteral("inquiries")));

    m_table = new QTableWidget(0, 3);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Дата"), QStringLiteral("Кой пита"), QStringLiteral("Въпрос")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setColumnWidth(1, 320);

    m_conversation = new QTextBrowser;
    m_conversation->setOpenExternalLinks(true); // в браузъра, а не тук
    m_text = new QPlainTextEdit;
    m_text->setTabChangesFocus(true);
    m_info = new QLabel;
    m_info->setTextFormat(Qt::PlainText);
    m_info->setWordWrap(true);
    m_remove = new QPushButton(QStringLiteral("Изтрий…"));
    m_noReply = new QPushButton(QStringLiteral("Не е нужен отговор"));
    m_noReply->setToolTip(QStringLiteral("Напр. студентът е написал само „Благодаря!“"));
    m_reply = new QPushButton(QStringLiteral("Отговори"));
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_info, 1);
    buttons->addWidget(m_remove);
    buttons->addWidget(m_noReply);
    buttons->addWidget(m_reply);

    auto *bottom = new QWidget;
    auto *bottomLayout = new QVBoxLayout(bottom);
    bottomLayout->setContentsMargins(0, 0, 0, 0);
    bottomLayout->addWidget(m_conversation, 3);
    bottomLayout->addWidget(m_text, 1);
    bottomLayout->addLayout(buttons);
    auto *splitter = new QSplitter(Qt::Vertical); // библиотекарят дърпа границата
    splitter->addWidget(m_table);
    splitter->addWidget(bottom);
    splitter->setSizes({100, 200}); // една трета за списъка...
    splitter->setStretchFactor(0, 1); // ...и толкова остава при уголемяване
    splitter->setStretchFactor(1, 2);
    splitter->setChildrenCollapsible(false);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(top);
    layout->addWidget(splitter, 1);

    connect(m_filter, &QComboBox::currentIndexChanged, this, &InquiriesTab::refresh);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &InquiriesTab::showSelected);
    connect(m_text, &QPlainTextEdit::textChanged, this, &InquiriesTab::updateButtons);
    connect(m_remove, &QPushButton::clicked, this, &InquiriesTab::removeSelected);
    connect(m_noReply, &QPushButton::clicked, this, &InquiriesTab::closeWithoutReply);
    connect(m_reply, &QPushButton::clicked, this, &InquiriesTab::reply);
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &InquiriesTab::checkForNew);
    timer->start(std::chrono::minutes(1));
    showSelected();
}

void InquiriesTab::refresh()
{
    QString error;
    const auto all = m_repository.all(&error);
    // Грешката се показва долу, а не в прозорец: проверката е всяка минута.
    m_info->setText(error);
    if (!all)
        return;

    const bool onlyWaiting = m_filter->currentIndex() == Waiting;
    m_inquiries.clear();
    for (const Inquiry &q : *all) {
        if (q.waiting || !onlyWaiting)
            m_inquiries << q;
    }
    // Чакащите: който чака най-отдавна, е най-отгоре. Всички: последно писаните.
    std::sort(m_inquiries.begin(), m_inquiries.end(), [&](const Inquiry &a, const Inquiry &b) {
        return onlyWaiting ? a.lastMessageId() < b.lastMessageId() : a.lastMessageId() > b.lastMessageId();
    });

    // Избран остава същият въпрос. Ако вече го няма (отговорен или изтрит) -
    // този, който е дошъл на неговото място.
    int row = m_table->currentRow();
    for (int i = 0; i < m_inquiries.size(); ++i) {
        if (m_inquiries.at(i).id == m_id)
            row = i;
    }
    {
        const QSignalBlocker blocker(m_table); // докато се пълни, изборът се мени няколко пъти
        m_table->setRowCount(0);
        m_table->setRowCount(int(m_inquiries.size()));
        for (int i = 0; i < m_inquiries.size(); ++i) {
            const Inquiry &q = m_inquiries.at(i);
            const QStringList cells{dateText(q.messages.last().date), askedBy(q), q.messages.first().text.simplified()};
            for (int c = 0; c < cells.size(); ++c) {
                auto *item = new QTableWidgetItem(cells.at(c));
                QFont font = item->font();
                font.setBold(q.waiting);
                item->setFont(font);
                m_table->setItem(i, c, item);
            }
        }
        if (!m_inquiries.isEmpty())
            m_table->selectRow(qBound(0, row, int(m_inquiries.size()) - 1));
    }
    showSelected();
    emit waitingChanged(m_repository.waitingCount());
}

void InquiriesTab::checkForNew()
{
    // Докато библиотекарят пише, на екрана нищо не се сменя. Ако студентът
    // прати още нещо, reply() ще остави въпроса чакащ и то ще се покаже след това.
    if (m_text->document()->isEmpty())
        refresh();
    else
        emit waitingChanged(m_repository.waitingCount());
}

const Inquiry *InquiriesTab::selected() const
{
    const QList<QTableWidgetItem *> items = m_table->selectedItems();
    return items.isEmpty() ? nullptr : &m_inquiries.at(items.first()->row());
}

void InquiriesTab::showSelected()
{
    const Inquiry *q = selected();
    const int id = q ? q->id : 0;
    const int lastMessageId = q ? q->lastMessageId() : 0;
    const bool changed = id != m_id || lastMessageId != m_lastMessageId;
    if (id != m_id) { // започнатият отговор остава при своя въпрос
        m_drafts.insert(m_id, m_text->toPlainText());
        m_text->setPlainText(m_drafts.take(id));
    }
    m_id = id;
    m_lastMessageId = lastMessageId;

    m_text->setEnabled(q);
    if (!q) {
        m_text->setPlaceholderText({});
        m_conversation->setPlainText(m_filter->currentIndex() == Waiting
                                         ? QStringLiteral("Няма въпроси, които чакат отговор.")
                                         : QStringLiteral("Още няма въпроси. Студентите ги пращат от „Питай библиотеката“."));
    } else if (changed) { // иначе би се загубил текстът, избран за копиране
        m_text->setPlaceholderText(QStringLiteral("Вашият отговор… Студентът го вижда от името на библиотеката, без вашето име."));
        m_conversation->setHtml(conversationHtml(*q));
        if (q->messages.size() > 1)
            m_conversation->scrollToAnchor(QString::number(lastMessageId));
    }
    updateButtons();
}

void InquiriesTab::updateButtons()
{
    const Inquiry *q = selected();
    const bool empty = m_text->toPlainText().trimmed().isEmpty();
    m_reply->setEnabled(q && !empty);
    m_noReply->setEnabled(q && q->waiting && empty);
    m_remove->setEnabled(q);
}

void InquiriesTab::reply()
{
    const int id = m_id;
    QString error;
    if (!m_repository.reply(id, m_text->toPlainText(), m_lastMessageId, &error)) {
        QMessageBox::warning(this, QStringLiteral("Отговор"), error);
        refresh(); // студентът може да е изтрил въпроса си
        return;
    }
    m_text->clear();
    refresh();
    const Inquiry *q = selected();
    m_info->setText(q && q->id == id && q->waiting
                        ? QStringLiteral("Отговорът е изпратен, но студентът междувременно е писал още нещо.")
                        : QStringLiteral("Отговорът е изпратен."));
}

void InquiriesTab::closeWithoutReply()
{
    QString error;
    if (!m_repository.closeWithoutReply(m_id, m_lastMessageId, &error))
        QMessageBox::warning(this, m_noReply->text(), error);
    refresh();
}

void InquiriesTab::removeSelected()
{
    if (QMessageBox::question(this, QStringLiteral("Изтриване на въпрос"),
                              QStringLiteral("Да се изтрие ли въпросът заедно с отговорите?\n"
                                             "Ще изчезне и от приложението на студента."),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    QString error;
    if (!m_repository.remove(m_id, &error))
        QMessageBox::warning(this, QStringLiteral("Изтриване на въпрос"), error);
    refresh();
}

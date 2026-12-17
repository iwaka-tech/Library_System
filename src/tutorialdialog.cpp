#include "tutorialdialog.h"

#include <QAudioOutput>
#include <QDesktopServices>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMediaPlayer>
#include <QMessageBox>
#include <QPushButton>
#include <QSlider>
#include <QUrl>
#include <QVBoxLayout>
#include <QVideoWidget>

namespace {

QString mmss(qint64 ms)
{
    const qint64 s = ms / 1000;
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

} // namespace

// --- TutorialDialog ---------------------------------------------------------

TutorialDialog::TutorialDialog(const Tutorial &tutorial, const QString &videoPath, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Покажи ми: %1").arg(tutorial.title));
    // Може да се разпъне на цял екран с бутона на прозореца.
    setWindowFlag(Qt::WindowMaximizeButtonHint);
    resize(960, 620);

    m_video = new QVideoWidget;
    m_video->setMinimumSize(480, 270);
    m_error = new QLabel;
    m_error->setWordWrap(true);
    m_error->hide();
    m_play = new QPushButton(QStringLiteral("Пауза"));
    m_position = new QSlider(Qt::Horizontal);
    m_time = new QLabel(QStringLiteral("0:00 / 0:00"));
    auto *close = new QPushButton(QStringLiteral("Затвори"));
    for (QPushButton *b : {m_play, close})
        b->setAutoDefault(false);

    auto *controls = new QHBoxLayout;
    controls->addWidget(m_play);
    controls->addWidget(m_position, 1);
    controls->addWidget(m_time);
    controls->addWidget(close);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(tutorial.description));
    layout->addWidget(m_video, 1);
    layout->addWidget(m_error);
    layout->addLayout(controls);

    m_player = new QMediaPlayer(this);
    m_audio = new QAudioOutput(this);
    m_player->setAudioOutput(m_audio);
    m_player->setVideoOutput(m_video);
    m_player->setSource(QUrl::fromLocalFile(videoPath));

    connect(m_play, &QPushButton::clicked, this, [this] {
        if (m_player->playbackState() == QMediaPlayer::PlayingState)
            m_player->pause();
        else
            m_player->play();
    });
    connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState state) {
        m_play->setText(state == QMediaPlayer::PlayingState ? QStringLiteral("Пауза") : QStringLiteral("Пусни"));
    });
    connect(m_player, &QMediaPlayer::durationChanged, this, [this](qint64 d) {
        m_position->setRange(0, int(d));
        updateTime();
    });
    connect(m_player, &QMediaPlayer::positionChanged, this, [this](qint64 p) {
        if (!m_position->isSliderDown()) { // докато потребителят влачи, не "дърпаме" плъзгача
            const QSignalBlocker block(m_position);
            m_position->setValue(int(p));
        }
        updateTime();
    });
    connect(m_position, &QSlider::valueChanged, m_player, [this](int v) { m_player->setPosition(v); });
    connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString &text) {
        m_error->setText(QStringLiteral("Видеото не може да бъде пуснато: %1\n"
                                        "Опитайте да го запазите като MP4 (H.264).").arg(text));
        m_error->show();
    });
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    // Затварянето спира видеото (и звука) веднага.
    connect(this, &QDialog::finished, m_player, &QMediaPlayer::stop);
    m_player->play();
}

void TutorialDialog::updateTime()
{
    m_time->setText(QStringLiteral("%1 / %2").arg(mmss(m_player->position()), mmss(m_player->duration())));
}

// --- TutorialListDialog -----------------------------------------------------

TutorialListDialog::TutorialListDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Видео уроци"));
    resize(560, 380);
    auto *list = new QListWidget;
    for (const Tutorial &t : Tutorials::all()) {
        const bool ready = !Tutorials::findVideo(t.id).isEmpty();
        auto *item = new QListWidgetItem((ready ? QStringLiteral("▶  ") : QStringLiteral("    "))
                                         + t.title + (ready ? QString() : QStringLiteral("  (още няма видео)")));
        item->setData(Qt::UserRole, t.id);
        item->setToolTip(t.description);
        list->addItem(item);
    }
    auto *play = new QPushButton(QStringLiteral("Покажи ми"));
    auto *folder = new QPushButton(QStringLiteral("Отвори папката с видеата"));
    auto *close = new QPushButton(QStringLiteral("Затвори"));
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(play);
    buttons->addWidget(folder);
    buttons->addStretch();
    buttons->addWidget(close);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(list, 1);
    layout->addLayout(buttons);

    auto playSelected = [this, list] {
        if (QListWidgetItem *item = list->currentItem())
            TutorialUi::show(item->data(Qt::UserRole).toString(), this);
    };
    connect(play, &QPushButton::clicked, this, playSelected);
    connect(list, &QListWidget::itemActivated, this, playSelected);
    connect(folder, &QPushButton::clicked, this,
            [] { QDesktopServices::openUrl(QUrl::fromLocalFile(Tutorials::userFolder())); });
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    list->setCurrentRow(0);
}

// --- TutorialUi -------------------------------------------------------------

void TutorialUi::show(const QString &id, QWidget *parent)
{
    const Tutorial tutorial = Tutorials::byId(id);
    const QString video = Tutorials::findVideo(id);
    if (video.isEmpty()) {
        QMessageBox box(QMessageBox::Information, QStringLiteral("Покажи ми"),
                        QStringLiteral("Видеото „%1“ още не е добавено.\n\n"
                                       "Сложете файла %2.mp4 в папката:\n%3")
                            .arg(tutorial.title, id, QDir::toNativeSeparators(Tutorials::userFolder())),
                        QMessageBox::Close, parent);
        QPushButton *open = box.addButton(QStringLiteral("Отвори папката"), QMessageBox::ActionRole);
        box.exec();
        if (box.clickedButton() == open)
            QDesktopServices::openUrl(QUrl::fromLocalFile(Tutorials::userFolder()));
        return;
    }
    TutorialDialog(tutorial, video, parent).exec();
}

QPushButton *TutorialUi::showMeButton(const QString &id, QWidget *parent)
{
    auto *button = new QPushButton(QStringLiteral("▶ Покажи ми"), parent);
    button->setToolTip(QStringLiteral("Видео урок: %1").arg(Tutorials::byId(id).title));
    button->setAutoDefault(false);
    QObject::connect(button, &QPushButton::clicked, button, [id, button] { TutorialUi::show(id, button->window()); });
    return button;
}

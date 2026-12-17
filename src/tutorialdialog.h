#pragma once

#include "tutorials.h"

#include <QDialog>

class QAudioOutput;
class QLabel;
class QMediaPlayer;
class QPushButton;
class QSlider;
class QVideoWidget;

// Прозорец, който пуска едно видео.
class TutorialDialog : public QDialog
{
    Q_OBJECT

public:
    TutorialDialog(const Tutorial &tutorial, const QString &videoPath, QWidget *parent = nullptr);

private:
    void updateTime();

    QMediaPlayer *m_player = nullptr;
    QAudioOutput *m_audio = nullptr;
    QVideoWidget *m_video = nullptr;
    QPushButton *m_play = nullptr;
    QSlider *m_position = nullptr;
    QLabel *m_time = nullptr;
    QLabel *m_error = nullptr;
};

// Списък с всички уроци (меню "Помощ").
class TutorialListDialog : public QDialog
{
    Q_OBJECT

public:
    explicit TutorialListDialog(QWidget *parent = nullptr);
};

namespace TutorialUi {
// Пуска урока; ако видеото още липсва - казва кой файл в коя папка да се сложи.
void show(const QString &id, QWidget *parent);
// Бутонът "▶ Покажи ми" за даден урок.
QPushButton *showMeButton(const QString &id, QWidget *parent = nullptr);
} // namespace TutorialUi

#pragma once

#include "ocr.h"
#include "ocrcompare.h"

#include <QDialog>
#include <QTemporaryDir>

class PageList;
class PageReader;
class QCamera;
class QCheckBox;
class QComboBox;
class QFrame;
class QImageCapture;
class QLabel;
class QMediaCaptureSession;
class QPushButton;
class QVideoWidget;
class ReviewPanel;

// Сканиране на физическа книга с уеб камерата (или от готови снимки).
//
// Всяка снимана страница се чете веднага на заден план, а после прочетеното
// се проверява от невронна мрежа (PageReader). Още докато снима следващите,
// библиотекарят вижда под страницата:
//   ✓    прочетена е
//   ⚠ 3  на три места двата прочита се различават - пита се вдясно долу
//   ✗    лоша снимка - предупреждение под камерата и бутон "Снимай я пак"
// Накрая: PDF с текстов слой + заглавие, автор и ISBN, познати от корицата.
class ScanDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ScanDialog(QWidget *parent = nullptr);
    ~ScanDialog() override;

    QString pdfPath() const { return m_pdfPath; } // готовият PDF (във временна папка)
    CoverGuess cover() const { return m_cover; }

    void reject() override; // пита, преди да изхвърли снимките

private:
    // --- камера и снимки ---
    void startCamera(int index);
    bool cameraWorks() const;
    void takePhoto();
    void addImage(const QImage &photo);
    void addFromFiles();
    void removeSelected();

    // --- страници (номерът на реда в списъка е номерът на страницата) ---
    int idAt(int row) const; // номерът на страницата в PageReader
    int rowOf(int id) const;
    bool isCover(int row) const;
    int firstBadRow() const;
    void settleCover();
    void onPageChanged(int id);
    void showThumbnail(int row);
    void updateRow(int row);
    void updateAll();
    void updateSummary();
    void updateDistance();
    void updateAlert();
    void updateButtons();
    void retake();
    void cancelRetake();
    void acceptBadPage();

    // --- спорни места ---
    struct Place
    {
        int id = 0;    // страницата
        int index = 0; // кое поред място в нея
        bool operator==(const Place &o) const { return id == o.id && index == o.index; }
    };
    QList<Place> places(bool onlyOpen) const; // по реда на страниците
    void showPlace(const Place &place);
    void showNextOpen();
    void stepPlace(int step);
    void showSelectedPage();
    void onAnswer(Dispute::Answer answer, const QString &typed);

    // --- проверката с ИИ ---
    void openVisionSettings();
    void updateCheckRow();

    // --- PDF ---
    bool waitForReading();
    bool confirmUnresolved();
    void createPdf();

    QTemporaryDir m_temp; // снимките и PDF файлът; изтрива се със затварянето
    int m_photoCounter = 0;
    QString m_pdfPath;
    CoverGuess m_cover;
    PageReader *m_reader = nullptr;
    int m_retakeId = 0; // страницата, която следващата снимка ще замени (0 = никоя)
    Place m_place;      // показаното спорно място (id = 0: няма такова)
    QString m_visionProblem; // защо Google е спрял да проверява

    QMediaCaptureSession *m_session = nullptr;
    QCamera *m_camera = nullptr;
    QImageCapture *m_capture = nullptr;
    QComboBox *m_cameras = nullptr;
    QVideoWidget *m_view = nullptr;
    QLabel *m_cameraStatus = nullptr;
    QLabel *m_distance = nullptr; // "Приближете камерата…"
    QPushButton *m_shoot = nullptr;

    QFrame *m_alert = nullptr;
    QLabel *m_alertText = nullptr;
    QPushButton *m_retake = nullptr;
    QPushButton *m_acceptBad = nullptr;
    QPushButton *m_cancelRetake = nullptr;

    PageList *m_pages = nullptr;
    QLabel *m_summary = nullptr;
    QPushButton *m_remove = nullptr;
    ReviewPanel *m_review = nullptr;
    QLabel *m_checkStatus = nullptr;
    QPushButton *m_checkMissing = nullptr;
    QCheckBox *m_firstIsCover = nullptr;
    QPushButton *m_create = nullptr;
};

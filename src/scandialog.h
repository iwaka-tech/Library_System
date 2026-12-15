#pragma once

#include "ocr.h"

#include <QDialog>
#include <QTemporaryDir>

class QCamera;
class QCheckBox;
class QComboBox;
class QImageCapture;
class QLabel;
class QListWidget;
class QMediaCaptureSession;
class QPushButton;
class QVideoWidget;

// Сканиране на физическа книга с уеб камерата (или от готови снимки):
// снимки на страниците -> PDF с текстов слой (Tesseract) + заглавие,
// автор и ISBN, познати от корицата.
class ScanDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ScanDialog(QWidget *parent = nullptr);
    ~ScanDialog() override;

    QString pdfPath() const { return m_pdfPath; } // готовият PDF (във временна папка)
    CoverGuess cover() const { return m_cover; }

private:
    void startCamera(int index);
    void takePhoto();
    void addImage(const QImage &image);
    void addFromFiles();
    void removeSelected();
    void createPdf();
    void updateButtons();

    QTemporaryDir m_temp; // снимките и PDF файлът; изтрива се със затварянето
    int m_photoCounter = 0;
    QString m_pdfPath;
    CoverGuess m_cover;

    QMediaCaptureSession *m_session = nullptr;
    QCamera *m_camera = nullptr;
    QImageCapture *m_capture = nullptr;
    QComboBox *m_cameras = nullptr;
    QVideoWidget *m_view = nullptr;
    QLabel *m_cameraStatus = nullptr;
    QPushButton *m_shoot = nullptr;
    QListWidget *m_pages = nullptr;
    QPushButton *m_remove = nullptr;
    QCheckBox *m_firstIsCover = nullptr;
    QPushButton *m_create = nullptr;
};

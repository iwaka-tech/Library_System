#include "scandialog.h"

#include "tutorialdialog.h"
#include <QCamera>
#include <QCameraDevice>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QImageCapture>
#include <QImageReader>
#include <QLabel>
#include <QListWidget>
#include <QMediaCaptureSession>
#include <QMediaDevices>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QShortcut>
#include <QThread>
#include <QVBoxLayout>
#include <QVideoWidget>

ScanDialog::ScanDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Сканиране на книга"));
    resize(1100, 640);

    // --- камера ---
    m_cameras = new QComboBox;
    m_cameras->addItem(QStringLiteral("(без камера)"));
    for (const QCameraDevice &device : QMediaDevices::videoInputs())
        m_cameras->addItem(device.description(), QVariant::fromValue(device));
    m_view = new QVideoWidget;
    m_view->setMinimumSize(560, 420);
    m_cameraStatus = new QLabel;
    m_cameraStatus->setWordWrap(true);
    m_shoot = new QPushButton(QStringLiteral("Снимай (интервал)"));
    auto *fromFiles = new QPushButton(QStringLiteral("Добави снимки от файл…"));

    auto *left = new QVBoxLayout;
    auto *cameraRow = new QHBoxLayout;
    cameraRow->addWidget(new QLabel(QStringLiteral("Камера:")));
    cameraRow->addWidget(m_cameras, 1);
    left->addLayout(cameraRow);
    left->addWidget(m_view, 1);
    left->addWidget(m_cameraStatus);
    auto *shootRow = new QHBoxLayout;
    shootRow->addWidget(m_shoot);
    shootRow->addWidget(fromFiles);
    shootRow->addStretch();
    left->addLayout(shootRow);

    // --- снимани страници ---
    m_pages = new QListWidget;
    m_pages->setViewMode(QListView::IconMode);
    m_pages->setIconSize(QSize(120, 160));
    m_pages->setGridSize(QSize(140, 200));
    m_pages->setMovement(QListView::Snap);
    m_pages->setDragDropMode(QAbstractItemView::InternalMove); // подреждане с плъзгане
    m_pages->setResizeMode(QListView::Adjust);
    m_pages->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_remove = new QPushButton(QStringLiteral("Премахни"));
    m_firstIsCover = new QCheckBox(QStringLiteral("Първата снимка е корицата - попълни заглавие, автор и ISBN от нея"));
    m_firstIsCover->setChecked(true);
    auto *tip = new QLabel(QStringLiteral("Страниците влизат в PDF файла в този ред - "
                                          "подредете ги с плъзгане."));
    tip->setWordWrap(true);

    auto *right = new QVBoxLayout;
    right->addWidget(new QLabel(QStringLiteral("<b>Страници</b>")));
    right->addWidget(m_pages, 1);
    right->addWidget(tip);
    auto *removeRow = new QHBoxLayout;
    removeRow->addWidget(m_remove);
    removeRow->addStretch();
    right->addLayout(removeRow);

    auto *columns = new QHBoxLayout;
    columns->addLayout(left, 3);
    columns->addLayout(right, 2);

    m_create = new QPushButton(QStringLiteral("Разпознай и създай PDF"));
    auto *cancel = new QPushButton(QStringLiteral("Отказ"));
    for (QPushButton *b : {m_shoot, fromFiles, m_remove, m_create, cancel})
        b->setAutoDefault(false);
    auto *bottom = new QHBoxLayout;
    bottom->addWidget(TutorialUi::showMeButton(QStringLiteral("scan")));
    bottom->addWidget(m_firstIsCover, 1);
    bottom->addWidget(m_create);
    bottom->addWidget(cancel);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(columns, 1);
    layout->addLayout(bottom);

    m_session = new QMediaCaptureSession(this);
    m_capture = new QImageCapture(this);
    m_session->setImageCapture(m_capture);
    m_session->setVideoOutput(m_view);

    connect(m_cameras, &QComboBox::currentIndexChanged, this, &ScanDialog::startCamera);
    connect(m_shoot, &QPushButton::clicked, this, &ScanDialog::takePhoto);
    connect(new QShortcut(QKeySequence(Qt::Key_Space), this), &QShortcut::activated, this, &ScanDialog::takePhoto);
    connect(m_capture, &QImageCapture::imageCaptured, this, [this](int, const QImage &image) { addImage(image); });
    connect(m_capture, &QImageCapture::errorOccurred, this,
            [this](int, QImageCapture::Error, const QString &text) { m_cameraStatus->setText(text); });
    connect(fromFiles, &QPushButton::clicked, this, &ScanDialog::addFromFiles);
    connect(m_remove, &QPushButton::clicked, this, &ScanDialog::removeSelected);
    connect(m_pages, &QListWidget::itemSelectionChanged, this, &ScanDialog::updateButtons);
    connect(m_create, &QPushButton::clicked, this, &ScanDialog::createPdf);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);

    if (Ocr::findTesseract().isEmpty())
        m_cameraStatus->setText(QStringLiteral("Внимание: Tesseract OCR не е намерен - разпознаването няма да работи "
                                               "(вж. docs/ocr.md)."));
    // Първата налична камера се включва веднага.
    m_cameras->setCurrentIndex(m_cameras->count() > 1 ? 1 : 0);
    if (m_cameras->count() == 1)
        startCamera(0);
    updateButtons();
}

ScanDialog::~ScanDialog()
{
    if (m_camera)
        m_camera->stop();
}

void ScanDialog::startCamera(int index)
{
    if (m_camera) {
        m_camera->stop();
        m_camera->deleteLater();
        m_camera = nullptr;
    }
    if (index <= 0) {
        if (m_cameraStatus->text().isEmpty())
            m_cameraStatus->setText(QMediaDevices::videoInputs().isEmpty()
                                        ? QStringLiteral("Не е открита камера. Може да добавите готови снимки от файл.")
                                        : QString());
        updateButtons();
        return;
    }
    m_camera = new QCamera(m_cameras->itemData(index).value<QCameraDevice>(), this);
    connect(m_camera, &QCamera::errorOccurred, this, [this](QCamera::Error, const QString &text) {
        m_cameraStatus->setText(QStringLiteral("Камерата не работи: %1").arg(text));
        updateButtons();
    });
    connect(m_camera, &QCamera::activeChanged, this, &ScanDialog::updateButtons);
    m_session->setCamera(m_camera);
    m_camera->start();
}

void ScanDialog::takePhoto()
{
    if (m_camera && m_camera->isActive() && m_capture->isReadyForCapture())
        m_capture->capture();
}

void ScanDialog::addImage(const QImage &image)
{
    if (image.isNull())
        return;
    // PNG - без загуба на качество (важно за разпознаването).
    const QString path = m_temp.filePath(QStringLiteral("page-%1.png").arg(++m_photoCounter, 4, 10, QLatin1Char('0')));
    if (!image.save(path)) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Снимката не може да бъде записана."));
        return;
    }
    auto *item = new QListWidgetItem(QIcon(QPixmap::fromImage(image.scaled(240, 320, Qt::KeepAspectRatio,
                                                                           Qt::SmoothTransformation))),
                                     QStringLiteral("Стр. %1").arg(m_pages->count() + 1));
    item->setData(Qt::UserRole, path);
    m_pages->addItem(item);
    m_pages->scrollToItem(item);
    updateButtons();
}

void ScanDialog::addFromFiles()
{
    const QStringList paths = QFileDialog::getOpenFileNames(this, QStringLiteral("Снимки на страници"), QString(),
                                                            QStringLiteral("Изображения (*.png *.jpg *.jpeg *.tif *.tiff *.bmp)"));
    for (const QString &path : paths) {
        QImageReader reader(path);
        reader.setAutoTransform(true); // снимки от телефон: завъртане според EXIF
        const QImage image = reader.read();
        if (image.isNull())
            QMessageBox::warning(this, windowTitle(), QStringLiteral("„%1“ не е изображение.").arg(QFileInfo(path).fileName()));
        else
            addImage(image);
    }
}

void ScanDialog::removeSelected()
{
    qDeleteAll(m_pages->selectedItems());
    for (int i = 0; i < m_pages->count(); ++i)
        m_pages->item(i)->setText(QStringLiteral("Стр. %1").arg(i + 1));
    updateButtons();
}

void ScanDialog::updateButtons()
{
    m_shoot->setEnabled(m_camera && m_camera->isActive());
    m_remove->setEnabled(!m_pages->selectedItems().isEmpty());
    m_create->setEnabled(m_pages->count() > 0 && !m_temp.path().isEmpty());
}

void ScanDialog::createPdf()
{
    QStringList images;
    for (int i = 0; i < m_pages->count(); ++i)
        images << m_pages->item(i)->data(Qt::UserRole).toString();
    const bool useCover = m_firstIsCover->isChecked();
    const QString pdf = m_temp.filePath(QStringLiteral("scan.pdf"));

    // Разпознаването е бавно (секунди на страница) - пускаме го в отделна
    // нишка, за да не "замръзне" прозорецът.
    QProgressDialog progress(QStringLiteral("Разпознаване на текста (%1 стр.)…").arg(images.size()), QString(), 0, 0, this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.show();

    QString error;
    CoverGuess cover;
    bool ok = false;
    QThread *worker = QThread::create([&] {
        if (useCover) {
            if (const auto lines = Ocr::recognizeLines(images.first(), &error))
                cover = Ocr::guessFromCover(*lines);
        }
        ok = Ocr::makeSearchablePdf(images, pdf, &error);
    });
    QEventLoop loop;
    connect(worker, &QThread::finished, &loop, &QEventLoop::quit);
    worker->start();
    loop.exec();
    delete worker;
    progress.close();

    if (!ok) {
        QMessageBox::warning(this, windowTitle(), error);
        return;
    }
    m_pdfPath = pdf;
    m_cover = cover;
    accept();
}

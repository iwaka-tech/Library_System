#include "scandialog.h"

#include "pagelist.h"
#include "pagereader.h"
#include "reviewpanel.h"
#include "searchablepdf.h"
#include "tutorialdialog.h"
#include "visionsettingsdialog.h"

#include <QApplication>
#include <QCamera>
#include <QCameraDevice>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QImageCapture>
#include <QImageReader>
#include <QLabel>
#include <QMediaCaptureSession>
#include <QMediaDevices>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QShortcut>
#include <QUrl>
#include <QVBoxLayout>
#include <QVideoWidget>

#include <algorithm>
#include <utility>

namespace {

enum ItemData { kPageId = Qt::UserRole, kThumbnailTurned, kWarned, kAcceptedAsCover };

// По-големи снимки не се четат по-добре, а само по-бавно: 3000 точки за
// дългата страна на лист A4 са 256 точки на инч.
constexpr int kPhotoLongEdge = 3000;
constexpr int kPhotoQuality = 92; // JPEG; на око не се различава от оригинала

const QString kLastCamera = QStringLiteral("scan/camera");
const QString kGood = QStringLiteral("#2E7D32"), kWarning = QStringLiteral("#E65100");
const QString kBad = QStringLiteral("#B03030"), kWaiting = QStringLiteral("#757575");

QSettings settings()
{
    return QSettings(VisionSettings::defaultFilePath(), QSettings::IniFormat);
}

int longEdge(const QSize &size)
{
    return std::max(size.width(), size.height());
}

// Най-подробната картина, която камерата дава - от нея зависи колко точно се
// чете. Над kPhotoLongEdge печелим само по-малко кадри в секунда.
QCameraFormat bestFormat(const QCameraDevice &device)
{
    QCameraFormat best;
    const auto useful = [](const QCameraFormat &f) { return std::min(longEdge(f.resolution()), kPhotoLongEdge); };
    for (const QCameraFormat &format : device.videoFormats()) {
        if (format.maxFrameRate() < 5)
            continue; // картината би "насичала" и страницата трудно се нагласява
        if (best.isNull() || useful(format) > useful(best)
            || (useful(format) == useful(best) && format.maxFrameRate() > best.maxFrameRate()))
            best = format;
    }
    return best;
}

// "1 място", "3 места"
QString counted(int n, const QString &one, const QString &many)
{
    return QStringLiteral("%1 %2").arg(n).arg(n == 1 ? one : many);
}

QString placesText(int n)
{
    return counted(n, QStringLiteral("място"), QStringLiteral("места"));
}

QString colored(const QString &color, const QString &text)
{
    return QStringLiteral("<span style='color:%1'>%2</span>").arg(color, text.toHtmlEscaped());
}

} // namespace

ScanDialog::ScanDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Сканиране на книга"));
    resize(QSize(1240, 780).boundedTo(screen()->availableSize() * 0.92));

    // --- камера ---
    m_cameras = new QComboBox;
    m_cameras->addItem(QStringLiteral("(без камера)"));
    for (const QCameraDevice &device : QMediaDevices::videoInputs())
        m_cameras->addItem(device.description(), QVariant::fromValue(device));
    m_view = new QVideoWidget;
    m_view->setMinimumSize(480, 320);
    m_cameraStatus = new QLabel;
    m_cameraStatus->setWordWrap(true);
    m_distance = new QLabel;
    m_distance->setWordWrap(true);
    m_shoot = new QPushButton;
    auto *fromFiles = new QPushButton(QStringLiteral("Добави снимки от файл…"));

    // Предупреждението за лоша снимка - под камерата, където гледа библиотекарят.
    m_alert = new QFrame;
    m_alert->setObjectName(QStringLiteral("alert"));
    // Само рамка, без свой фон - така се чете и в светлата, и в тъмната тема на Windows.
    m_alert->setStyleSheet(QStringLiteral("#alert { border: 2px solid #D9534F; border-radius: 4px; }"));
    m_alertText = new QLabel;
    m_alertText->setWordWrap(true);
    m_retake = new QPushButton(QStringLiteral("Снимай я пак"));
    m_acceptBad = new QPushButton(QStringLiteral("Добре е така"));
    m_cancelRetake = new QPushButton(QStringLiteral("Откажи"));
    auto *alertButtons = new QHBoxLayout;
    alertButtons->addWidget(m_retake);
    alertButtons->addWidget(m_acceptBad);
    alertButtons->addWidget(m_cancelRetake);
    alertButtons->addStretch();
    auto *alertLayout = new QVBoxLayout(m_alert);
    alertLayout->addWidget(m_alertText);
    alertLayout->addLayout(alertButtons);

    auto *left = new QVBoxLayout;
    auto *cameraRow = new QHBoxLayout;
    cameraRow->addWidget(new QLabel(QStringLiteral("Камера:")));
    cameraRow->addWidget(m_cameras, 1);
    left->addLayout(cameraRow);
    left->addWidget(m_view, 1);
    left->addWidget(m_cameraStatus);
    left->addWidget(m_distance);
    left->addWidget(m_alert);
    auto *shootRow = new QHBoxLayout;
    shootRow->addWidget(m_shoot);
    shootRow->addWidget(fromFiles);
    shootRow->addStretch();
    left->addLayout(shootRow);

    // --- снимани страници ---
    m_pages = new PageList;
    m_pages->setMinimumHeight(156);
    m_remove = new QPushButton(QStringLiteral("Премахни"));
    m_summary = new QLabel;
    auto *tip = new QLabel(QStringLiteral("Редът в PDF файла се сменя с плъзгане."));

    // --- спорни места и проверката с ИИ ---
    m_review = new ReviewPanel;
    m_checkStatus = new QLabel;
    m_checkStatus->setWordWrap(true);
    m_checkMissing = new QPushButton;
    auto *vision = new QPushButton(QStringLiteral("Проверка с Google…"));
    vision->setVisible(VisionSettings::isOffered());

    auto *right = new QVBoxLayout;
    right->addWidget(m_summary);
    right->addWidget(m_pages, 1);
    auto *removeRow = new QHBoxLayout;
    removeRow->addWidget(tip, 1);
    removeRow->addWidget(m_remove);
    right->addLayout(removeRow);
    auto *line = new QFrame;
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    right->addWidget(line);
    right->addWidget(m_review);
    auto *checkRow = new QHBoxLayout;
    checkRow->addWidget(m_checkStatus, 1);
    checkRow->addWidget(m_checkMissing);
    checkRow->addWidget(vision);
    right->addLayout(checkRow);

    auto *columns = new QHBoxLayout;
    columns->addLayout(left, 1);
    columns->addSpacing(8);
    columns->addLayout(right, 1);

    m_firstIsCover = new QCheckBox(QStringLiteral("Първата снимка е корицата - попълни заглавие, автор и ISBN от нея"));
    m_firstIsCover->setChecked(true);
    m_create = new QPushButton(QStringLiteral("Създай PDF"));
    auto *cancel = new QPushButton(QStringLiteral("Отказ"));
    for (QPushButton *b : {m_shoot, fromFiles, m_retake, m_acceptBad, m_cancelRetake, m_remove, m_checkMissing, vision, m_create, cancel})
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

    m_reader = new PageReader(this);
    if (VisionSettings::isOffered())
        m_reader->setVision(VisionSettings::load());
    connect(m_reader, &PageReader::changed, this, &ScanDialog::onPageChanged);
    connect(m_reader, &PageReader::visionStopped, this, [this](const QString &why) {
        m_visionProblem = why;
        updateCheckRow();
    });

    connect(m_shoot, &QPushButton::clicked, this, &ScanDialog::takePhoto);
    connect(new QShortcut(QKeySequence(Qt::Key_Space), this), &QShortcut::activated, this, &ScanDialog::takePhoto);
    connect(m_capture, &QImageCapture::imageCaptured, this, [this](int, const QImage &image) { addImage(image); });
    connect(m_capture, &QImageCapture::errorOccurred, this,
            [this](int, QImageCapture::Error, const QString &text) { m_cameraStatus->setText(text); });
    connect(fromFiles, &QPushButton::clicked, this, &ScanDialog::addFromFiles);
    connect(m_retake, &QPushButton::clicked, this, &ScanDialog::retake);
    connect(m_acceptBad, &QPushButton::clicked, this, &ScanDialog::acceptBadPage);
    connect(m_cancelRetake, &QPushButton::clicked, this, &ScanDialog::cancelRetake);
    connect(m_remove, &QPushButton::clicked, this, &ScanDialog::removeSelected);
    connect(m_pages, &PageList::reordered, this, &ScanDialog::updateAll);
    connect(m_pages, &QListWidget::itemSelectionChanged, this, &ScanDialog::updateButtons);
    connect(m_pages, &QListWidget::itemClicked, this, &ScanDialog::showSelectedPage);
    connect(m_pages, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        if (const ScannedPage *page = m_reader->page(item->data(kPageId).toInt()))
            QDesktopServices::openUrl(QUrl::fromLocalFile(page->imagePath));
    });
    connect(m_firstIsCover, &QCheckBox::toggled, this, &ScanDialog::updateAll);
    connect(m_review, &ReviewPanel::answered, this, &ScanDialog::onAnswer);
    connect(m_review, &ReviewPanel::moved, this, &ScanDialog::stepPlace);
    connect(m_review, &ReviewPanel::takeAllFromGoogle, this, [this] {
        m_reader->takeAllFromGoogle(m_place.id);
        showNextOpen();
    });
    connect(vision, &QPushButton::clicked, this, &ScanDialog::openVisionSettings);
    connect(m_checkMissing, &QPushButton::clicked, m_reader, &PageReader::checkMissing);
    connect(m_create, &QPushButton::clicked, this, &ScanDialog::createPdf);
    connect(cancel, &QPushButton::clicked, this, &ScanDialog::reject);

    if (Ocr::findTesseract().isEmpty())
        m_cameraStatus->setText(QStringLiteral("Внимание: Tesseract OCR не е намерен - разпознаването няма да работи "
                                               "(вж. docs/ocr.md)."));
    // Включва се последно избраната камера, а първия път - първата намерена.
    const QString last = settings().value(kLastCamera).toString();
    const int known = m_cameras->findText(last);
    m_cameras->setCurrentIndex(known >= 0 ? known : m_cameras->count() > 1 ? 1 : 0);
    startCamera(m_cameras->currentIndex());
    connect(m_cameras, &QComboBox::currentIndexChanged, this, [this](int index) {
        settings().setValue(kLastCamera, m_cameras->itemText(index));
        startCamera(index);
    });
    updateAll();
    updateCheckRow();
}

ScanDialog::~ScanDialog()
{
    if (m_camera)
        m_camera->stop();
}

void ScanDialog::reject()
{
    const int count = m_pages->count();
    if (count > 0
        && QMessageBox::question(this, windowTitle(),
                                 count == 1 ? QStringLiteral("Да изхвърля ли снимката?")
                                            : QStringLiteral("Да изхвърля ли всичките %1 снимани страници?").arg(count),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
               != QMessageBox::Yes)
        return;
    QDialog::reject();
}

// --- камера и снимки --------------------------------------------------

void ScanDialog::startCamera(int index)
{
    if (m_camera) {
        m_camera->stop();
        m_camera->deleteLater();
        m_camera = nullptr;
    }
    if (index <= 0) {
        if (m_cameras->count() == 1 && m_cameraStatus->text().isEmpty())
            m_cameraStatus->setText(QStringLiteral("Не е открита камера. Може да добавите готови снимки от файл."));
        updateButtons();
        return;
    }
    const auto device = m_cameras->itemData(index).value<QCameraDevice>();
    m_camera = new QCamera(device, this);
    const QCameraFormat format = bestFormat(device);
    if (!format.isNull())
        m_camera->setCameraFormat(format);
    const QSize size = format.resolution();
    m_cameraStatus->setText(!format.isNull() && longEdge(size) < 1900
                                ? QStringLiteral("Камерата снима само %1 x %2 точки и дребният текст може да не се чете добре. "
                                                 "Приближете я, докато страницата изпълни кадъра.").arg(size.width()).arg(size.height())
                                : QString());
    connect(m_camera, &QCamera::errorOccurred, this, [this](QCamera::Error, const QString &text) {
        m_cameraStatus->setText(QStringLiteral("Камерата не работи: %1").arg(text));
        updateButtons();
    });
    connect(m_camera, &QCamera::activeChanged, this, &ScanDialog::updateButtons);
    m_session->setCamera(m_camera);
    m_camera->start();
}

bool ScanDialog::cameraWorks() const
{
    return m_camera && m_camera->isActive();
}

void ScanDialog::takePhoto()
{
    if (cameraWorks() && m_capture->isReadyForCapture())
        m_capture->capture();
}

void ScanDialog::addImage(const QImage &photo)
{
    if (photo.isNull())
        return;
    const QImage image = longEdge(photo.size()) > kPhotoLongEdge
                             ? photo.scaled(kPhotoLongEdge, kPhotoLongEdge, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                             : photo;
    const QString path = m_temp.filePath(QStringLiteral("page-%1.jpg").arg(++m_photoCounter, 4, 10, QLatin1Char('0')));
    if (!image.save(path, "JPG", kPhotoQuality)) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Снимката не може да бъде записана."));
        return;
    }
    // Новата снимка заменя лошата на същото място или отива накрая.
    int row = m_retakeId ? rowOf(m_retakeId) : -1;
    if (row >= 0) {
        if (const ScannedPage *old = m_reader->page(m_retakeId))
            QFile::remove(old->imagePath);
        m_reader->remove(m_retakeId);
    } else {
        m_pages->addItem(new QListWidgetItem);
        row = m_pages->count() - 1;
    }
    m_retakeId = 0;
    QListWidgetItem *item = m_pages->item(row);
    item->setData(kPageId, m_reader->add(path)); // четенето започва веднага
    item->setData(kThumbnailTurned, false);
    item->setData(kWarned, false);
    item->setData(kAcceptedAsCover, false);
    showThumbnail(row);
    m_pages->scrollToItem(item);
    updateAll();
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
    const QList<QListWidgetItem *> items = m_pages->selectedItems();
    for (QListWidgetItem *item : items) {
        const int id = item->data(kPageId).toInt();
        if (const ScannedPage *page = m_reader->page(id))
            QFile::remove(page->imagePath);
        m_reader->remove(id);
        if (m_retakeId == id)
            m_retakeId = 0;
        delete item;
    }
    updateAll();
}

// --- страници ---------------------------------------------------------

int ScanDialog::idAt(int row) const
{
    return m_pages->item(row)->data(kPageId).toInt();
}

int ScanDialog::rowOf(int id) const
{
    for (int row = 0; row < m_pages->count(); ++row) {
        if (idAt(row) == id)
            return row;
    }
    return -1;
}

bool ScanDialog::isCover(int row) const
{
    return row == 0 && m_firstIsCover->isChecked();
}

int ScanDialog::firstBadRow() const
{
    for (int row = 0; row < m_pages->count(); ++row) {
        const ScannedPage *page = m_reader->page(idAt(row));
        if (page && page->isBad())
            return row;
    }
    return -1;
}

// Корицата е с малко текст върху картинка и почти винаги изглежда "лоша".
// Прочетеното от нея така или иначе се преглежда преди запис - затова я
// приемаме, без да питаме. Ако след размяна корица е друга страница, за
// предишната забележките пак важат.
void ScanDialog::settleCover()
{
    for (int row = 0; row < m_pages->count(); ++row) {
        QListWidgetItem *item = m_pages->item(row);
        const ScannedPage *page = m_reader->page(idAt(row));
        const bool accepted = item->data(kAcceptedAsCover).toBool();
        if (page && (isCover(row) ? !accepted && page->isBad() : accepted)) {
            item->setData(kAcceptedAsCover, !accepted);
            m_reader->accept(idAt(row), !accepted); // предизвиква changed()
        }
    }
}

void ScanDialog::onPageChanged(int id)
{
    const int row = rowOf(id);
    const ScannedPage *page = m_reader->page(id);
    if (row < 0 || !page)
        return;
    if (page->isBad() && isCover(row)) {
        settleCover(); // тази функция ще бъде извикана пак, вече с приета страница
        return;
    }
    QListWidgetItem *item = m_pages->item(row);
    if (page->rotated != 0 && !item->data(kThumbnailTurned).toBool()) {
        item->setData(kThumbnailTurned, true);
        showThumbnail(row); // снимката вече е изправена
    }
    if (page->isBad() && !item->data(kWarned).toBool()) {
        item->setData(kWarned, true);
        QApplication::beep(); // библиотекарят гледа книгата, а не екрана
    }
    updateRow(row);
    updateSummary();
    updateDistance();
    updateAlert();
    updateCheckRow();
    if (m_place.id == id && page->isReady() && m_place.index < page->text.disputes.size())
        showPlace(m_place);
    else if (m_place.id == id || m_place.id == 0)
        showNextOpen();
}

void ScanDialog::showThumbnail(int row)
{
    const ScannedPage *page = m_reader->page(idAt(row));
    if (!page)
        return;
    QImageReader reader(page->imagePath);
    // JPEG може да се разчете направо смален - много по-бързо от цялата снимка.
    reader.setScaledSize(reader.size().scaled(m_pages->iconSize() * devicePixelRatio(), Qt::KeepAspectRatio));
    QPixmap thumbnail = QPixmap::fromImage(reader.read());
    thumbnail.setDevicePixelRatio(devicePixelRatio());
    m_pages->item(row)->setIcon(QIcon(thumbnail));
}

void ScanDialog::updateRow(int row)
{
    const ScannedPage *page = m_reader->page(idAt(row));
    if (!page)
        return;
    QString mark, tip, color;
    if (page->state == ScannedPage::State::Reading) {
        mark = QStringLiteral("…");
        tip = QStringLiteral("Чете се…");
        color = kWaiting;
    } else if (page->state == ScannedPage::State::Checking) {
        mark = QStringLiteral("…");
        tip = QStringLiteral("Прочетена е. ИИ я проверява…");
        color = kWaiting;
    } else if (page->isBad()) {
        mark = QStringLiteral("✗");
        tip = page->problems.join(QLatin1Char('\n'));
        color = kBad;
    } else if (const int open = page->text.open(); open > 0) {
        mark = QStringLiteral("⚠ %1").arg(open);
        tip = QStringLiteral("%1 за проверка").arg(placesText(open));
        color = kWarning;
    } else {
        mark = QStringLiteral("✓");
        tip = page->checkedBy ? QStringLiteral("Прочетена и проверена от ИИ") : QStringLiteral("Прочетена");
        color = kGood;
    }
    if (page->rotated != 0)
        tip += QStringLiteral("\nСнимката беше обърната и е изправена.");
    if (page->tooFar)
        tip += QStringLiteral("\nБуквите са дребни – снимана от по-близо, ще се прочете по-точно.");
    if (!page->note.isEmpty())
        tip += QStringLiteral("\nНе е проверена от ИИ. %1").arg(page->note);
    QListWidgetItem *item = m_pages->item(row);
    item->setText(QStringLiteral("Стр. %1 %2").arg(row + 1).arg(mark));
    item->setToolTip(tip + QStringLiteral("\nДвойно щракване отваря снимката."));
    item->setForeground(QColor(color));
}

void ScanDialog::updateAll()
{
    settleCover(); // след плъзгане, премахване или отметката корицата може да е друга
    for (int row = 0; row < m_pages->count(); ++row)
        updateRow(row);
    updateSummary();
    updateDistance();
    updateAlert();
    updateButtons();
    updateCheckRow();
    const ScannedPage *shown = m_reader->page(m_place.id);
    if (!shown || !shown->isReady() || m_place.index >= shown->text.disputes.size())
        showNextOpen();
}

void ScanDialog::updateSummary()
{
    int reading = 0, bad = 0, open = 0;
    for (int row = 0; row < m_pages->count(); ++row) {
        const ScannedPage *page = m_reader->page(idAt(row));
        if (!page)
            continue;
        if (!page->isReady())
            ++reading;
        else if (page->isBad())
            ++bad;
        else
            open += page->text.open();
    }
    QStringList parts{QStringLiteral("<b>%1</b>").arg(counted(m_pages->count(), QStringLiteral("страница"), QStringLiteral("страници")))};
    if (reading > 0)
        parts << QStringLiteral("%1 се %2").arg(reading).arg(reading == 1 ? QStringLiteral("чете") : QStringLiteral("четат"));
    if (bad > 0)
        parts << QStringLiteral("<span style='color:%1'>%2 за снимане пак</span>").arg(kBad).arg(bad);
    if (open > 0)
        parts << QStringLiteral("<span style='color:%1'>%2 за проверка</span>").arg(kWarning, placesText(open));
    m_summary->setText(parts.join(QStringLiteral(" · ")));
}

// Съди се по последната снимка, която вече е прочетена. Щом камерата се
// приближи, съветът сам изчезва.
void ScanDialog::updateDistance()
{
    int last = -1;
    for (int row = 0; row < m_pages->count(); ++row) {
        const ScannedPage *page = m_reader->page(idAt(row));
        if (page && page->state != ScannedPage::State::Reading && (last < 0 || idAt(row) > idAt(last)))
            last = row;
    }
    const bool tooFar = last >= 0 && m_reader->page(idAt(last))->tooFar;
    m_distance->setVisible(tooFar);
    if (tooFar)
        m_distance->setText(colored(kWarning, QStringLiteral("Буквите на стр. %1 са дребни. Приближете камерата, докато страницата "
                                                             "изпълни кадъра – така ще се прочетат по-точно.").arg(last + 1)));
}

void ScanDialog::updateAlert()
{
    const int retakeRow = m_retakeId ? rowOf(m_retakeId) : -1;
    const int badRow = firstBadRow();
    m_alert->setVisible(retakeRow >= 0 || badRow >= 0);
    m_retake->setVisible(retakeRow < 0);
    m_acceptBad->setVisible(retakeRow < 0);
    m_cancelRetake->setVisible(retakeRow >= 0);
    m_shoot->setText(retakeRow >= 0 ? QStringLiteral("Снимай стр. %1 пак (интервал)").arg(retakeRow + 1)
                                    : QStringLiteral("Снимай (интервал)"));
    if (retakeRow >= 0)
        m_alertText->setText(QStringLiteral("Сложете <b>стр. %1</b> пред камерата и снимайте. Новата снимка ще замени старата.")
                                 .arg(retakeRow + 1));
    else if (badRow >= 0)
        m_alertText->setText(QStringLiteral("<b>Стр. %1</b> е за снимане пак. %2")
                                 .arg(badRow + 1).arg(m_reader->page(idAt(badRow))->problems.join(QLatin1Char(' ')).toHtmlEscaped()));
}

void ScanDialog::updateButtons()
{
    m_shoot->setEnabled(cameraWorks());
    m_remove->setEnabled(!m_pages->selectedItems().isEmpty());
    m_create->setEnabled(m_pages->count() > 0 && m_temp.isValid());
}

void ScanDialog::retake()
{
    const int row = firstBadRow();
    if (row < 0)
        return;
    m_retakeId = idAt(row);
    m_pages->setCurrentRow(row);
    if (!cameraWorks()) { // без камера: новата снимка идва от файл
        addFromFiles();
        m_retakeId = 0;
    }
    updateAlert();
}

void ScanDialog::cancelRetake()
{
    m_retakeId = 0;
    updateAlert();
}

void ScanDialog::acceptBadPage()
{
    const int row = firstBadRow();
    if (row >= 0)
        m_reader->accept(idAt(row));
}

// --- спорни места -----------------------------------------------------

QList<ScanDialog::Place> ScanDialog::places(bool onlyOpen) const
{
    QList<Place> result;
    for (int row = 0; row < m_pages->count(); ++row) {
        const int id = idAt(row);
        const ScannedPage *page = m_reader->page(id);
        if (!page || !page->isReady() || page->isBad())
            continue; // лошата снимка ще се смени - не питаме за думите в нея
        for (int i = 0; i < page->text.disputes.size(); ++i) {
            if (!onlyOpen || page->text.disputes[i].answer == Dispute::Answer::Open)
                result << Place{id, i};
        }
    }
    return result;
}

void ScanDialog::showPlace(const Place &place)
{
    m_place = place;
    m_review->showDispute(rowOf(place.id) + 1, *m_reader->page(place.id), place.index);
}

void ScanDialog::showNextOpen()
{
    const QList<Place> open = places(true);
    if (open.isEmpty()) {
        m_place = {};
        m_review->showMessage(m_pages->count() == 0
                                  ? QStringLiteral("Страниците се четат, докато снимате следващите.\nНесигурните места ще се покажат тук.")
                                  : QStringLiteral("Няма места за проверка."));
        return;
    }
    // Първото след сегашното, а ако няма такова - отначало.
    const int row = rowOf(m_place.id);
    const auto next = std::find_if(open.begin(), open.end(), [&](const Place &p) {
        const int r = rowOf(p.id);
        return r > row || (r == row && p.index > m_place.index);
    });
    showPlace(next == open.end() ? open.first() : *next);
}

void ScanDialog::stepPlace(int step)
{
    const QList<Place> all = places(false);
    const qsizetype at = all.indexOf(m_place);
    if (at >= 0 && at + step >= 0 && at + step < all.size())
        showPlace(all.at(at + step));
}

void ScanDialog::showSelectedPage()
{
    const int id = idAt(m_pages->currentRow());
    const QList<Place> all = places(false);
    const auto openHere = [&](const Place &p) {
        return p.id == id && m_reader->page(id)->text.disputes[p.index].answer == Dispute::Answer::Open;
    };
    auto place = std::find_if(all.begin(), all.end(), openHere);
    if (place == all.end())
        place = std::find_if(all.begin(), all.end(), [id](const Place &p) { return p.id == id; });
    if (place != all.end())
        showPlace(*place);
}

void ScanDialog::onAnswer(Dispute::Answer answer, const QString &typed)
{
    if (!m_reader->page(m_place.id))
        return;
    m_reader->answer(m_place.id, m_place.index, answer, typed);
    showNextOpen();
}

// --- проверката с ИИ --------------------------------------------------

void ScanDialog::openVisionSettings()
{
    if (VisionSettingsDialog(this).exec() != QDialog::Accepted)
        return;
    m_visionProblem.clear();
    m_reader->setVision(VisionSettings::load());
    m_reader->checkMissing(); // и вече снимани страници
    updateCheckRow();
}

void ScanDialog::updateCheckRow()
{
    const QList<int> unverified = m_reader->unverified();
    // Пак има смисъл да се опита само с Google - връзката може да се е върнала.
    m_checkMissing->setVisible(m_reader->usesVision() && !unverified.isEmpty());
    m_checkMissing->setText(QStringLiteral("Провери пак (%1)").arg(unverified.size()));
    if (!m_visionProblem.isEmpty())
        m_checkStatus->setText(colored(kBad, QStringLiteral("Google спря да проверява. %1").arg(m_visionProblem)));
    else if (!unverified.isEmpty())
        m_checkStatus->setText(colored(kWarning, QStringLiteral("Без проверка от ИИ: %1. %2")
                                                     .arg(counted(int(unverified.size()), QStringLiteral("страница"), QStringLiteral("страници")),
                                                          m_reader->page(unverified.first())->note)));
    else if (m_reader->usesVision())
        m_checkStatus->setText(QStringLiteral("Google проверява (%1 от %2 за месеца).")
                                   .arg(VisionUsage().used()).arg(VisionSettings::load().monthlyLimit));
    else
        m_checkStatus->setText(QStringLiteral("ИИ проверява прочетеното на този компютър, без интернет."));
}

// --- PDF --------------------------------------------------------------

// Изчаква страниците, които още се четат. false = библиотекарят се е отказал.
bool ScanDialog::waitForReading()
{
    const int total = m_reader->unfinished();
    if (total == 0)
        return true;
    QProgressDialog progress(QStringLiteral("Дочитане на последните страници…"), QStringLiteral("Откажи"), 0, total, this);
    progress.setWindowTitle(windowTitle());
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setValue(0);
    QEventLoop loop;
    connect(m_reader, &PageReader::changed, &loop, [&] {
        const int left = m_reader->unfinished();
        if (left == 0)
            loop.quit();
        else
            progress.setValue(qMax(0, total - left));
    });
    connect(&progress, &QProgressDialog::canceled, &loop, &QEventLoop::quit);
    loop.exec();
    return m_reader->unfinished() == 0;
}

bool ScanDialog::confirmUnresolved()
{
    QStringList bad, open;
    int openPlaces = 0;
    for (int row = 0; row < m_pages->count(); ++row) {
        const ScannedPage *page = m_reader->page(idAt(row));
        if (page->isBad()) {
            bad << QString::number(row + 1);
        } else if (page->text.open() > 0) {
            open << QString::number(row + 1);
            openPlaces += page->text.open();
        }
    }
    if (bad.isEmpty() && open.isEmpty())
        return true;
    // Дългият списък не помага - страниците и без това са отбелязани.
    const auto pages = [](const QStringList &numbers) {
        return numbers.mid(0, 8).join(QStringLiteral(", ")) + (numbers.size() > 8 ? QStringLiteral(" и други") : QString());
    };
    QStringList text;
    if (!bad.isEmpty())
        text << QStringLiteral("За снимане пак: стр. %1.").arg(pages(bad));
    if (!open.isEmpty())
        text << QStringLiteral("%1 за проверка: стр. %2. Там ще остане прочетеното от програмата.").arg(placesText(openPlaces), pages(open));
    QMessageBox box(QMessageBox::Question, windowTitle(), text.join(QLatin1Char('\n')), QMessageBox::NoButton, this);
    box.setInformativeText(QStringLiteral("Да създам ли PDF файла въпреки това?"));
    QPushButton *anyway = box.addButton(QStringLiteral("Създай така"), QMessageBox::AcceptRole);
    box.setDefaultButton(box.addButton(QStringLiteral("Върни се"), QMessageBox::RejectRole));
    box.exec();
    return box.clickedButton() == anyway;
}

void ScanDialog::createPdf()
{
    if (!waitForReading() || !confirmUnresolved())
        return;
    QString error;
    const QByteArray font = Ocr::invisibleFont(&error);
    if (font.isEmpty()) {
        QMessageBox::warning(this, windowTitle(), error);
        return;
    }
    CoverGuess cover;
    if (m_firstIsCover->isChecked())
        cover = Ocr::guessFromCover(Ocr::linesOf(m_reader->page(idAt(0))->text.result()));

    // Страниците вече са прочетени - остава само да се запишат.
    const int count = m_pages->count();
    QProgressDialog progress(QStringLiteral("Създаване на PDF файла…"), QStringLiteral("Откажи"), 0, count, this);
    progress.setWindowTitle(windowTitle());
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(500);
    const QString path = m_temp.filePath(QStringLiteral("scan.pdf"));
    SearchablePdf pdf(path, font);
    bool ok = true;
    for (int row = 0; ok && row < count; ++row) {
        progress.setValue(row); // обработва и натискането на "Откажи"
        if (progress.wasCanceled())
            return;
        const ScannedPage *page = m_reader->page(idAt(row));
        ok = pdf.addPage(QImage(page->imagePath), page->text.result());
    }
    ok = ok && pdf.finish(cover.title, cover.author);
    progress.setValue(count);
    if (!ok) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("PDF файлът не може да бъде записан. %1").arg(pdf.errorString()));
        return;
    }
    m_pdfPath = path;
    m_cover = cover;
    accept();
}

#include "visionsettingsdialog.h"

#include "visionclient.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace {

// Малка картинка с една дума - с нея се пробва дали ключът работи.
QImage testImage()
{
    QImage image(320, 120, QImage::Format_Grayscale8);
    image.fill(Qt::white);
    QPainter painter(&image);
    QFont font = painter.font();
    font.setPixelSize(56);
    painter.setFont(font);
    painter.drawText(image.rect(), Qt::AlignCenter, QStringLiteral("книга"));
    return image;
}

} // namespace

VisionSettingsDialog::VisionSettingsDialog(QWidget *parent)
    : QDialog(parent)
    , m_settings(VisionSettings::load())
{
    setWindowTitle(QStringLiteral("Проверка с Google"));

    auto *what = new QLabel(QStringLiteral(
        "Google Vision прочита всяка сканирана страница отделно от програмата. Където двата прочита се "
        "различават и не е ясно кой е верният, програмата пита вас.<br><br>"
        "<b>Снимките на страниците се изпращат до Google</b> през интернет. Според Google те само се прочитат "
        "и не се съхраняват."));
    what->setWordWrap(true);
    m_enabled = new QCheckBox(QStringLiteral("Проверявай страниците с Google, докато сканирам"));
    m_enabled->setChecked(m_settings.enabled);

    m_key = new QLineEdit;
    m_key->setEchoMode(QLineEdit::Password); // ключът не се показва на екрана
    m_testButton = new QPushButton(QStringLiteral("Пробвай ключа"));
    m_forget = new QPushButton(QStringLiteral("Изтрий ключа"));
    m_result = new QLabel;
    m_result->setWordWrap(true);
    auto *keyRow = new QHBoxLayout;
    keyRow->addWidget(m_testButton);
    keyRow->addWidget(m_forget);
    keyRow->addWidget(m_result, 1);

    m_limit = new QSpinBox;
    m_limit->setRange(1, 100000);
    m_limit->setSingleStep(100);
    m_limit->setSuffix(QStringLiteral(" страници"));
    m_limit->setValue(m_settings.monthlyLimit);
    m_usage = new QLabel;
    m_usage->setWordWrap(true);

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("API ключ:"), m_key);
    form->addRow(QString(), keyRow);
    form->addRow(QStringLiteral("Лимит за месец:"), m_limit);
    form->addRow(QString(), m_usage);

    auto *stepsBox = new QGroupBox(QStringLiteral("Как се прави ключ"));
    auto *steps = new QLabel(QStringLiteral(
        "<ol style='margin-left: -20px'>"
        "<li>Влезте в <a href='https://console.cloud.google.com/'>Google Cloud</a> и изберете проект (или направете нов).</li>"
        "<li>Свържете проекта с платежна сметка от <a href='https://console.cloud.google.com/billing'>Billing</a>. "
        "Google я иска и за безплатните страници.</li>"
        "<li>Включете <a href='https://console.cloud.google.com/apis/library/vision.googleapis.com'>Cloud Vision API</a> "
        "с бутона „Enable“.</li>"
        "<li>В <a href='https://console.cloud.google.com/apis/credentials'>Credentials</a> изберете „Create credentials“, "
        "после „API key“. Ограничете ключа само за „Cloud Vision API“.</li>"
        "<li>Копирайте ключа, поставете го горе и натиснете „Пробвай ключа“.</li>"
        "</ol>"
        "Ключът е като парола. Програмата го пази шифрован и само на този компютър - не го пращайте на никого."));
    steps->setWordWrap(true);
    steps->setOpenExternalLinks(true);
    auto *stepsLayout = new QVBoxLayout(stepsBox);
    stepsLayout->addWidget(steps);

    auto *saveButton = new QPushButton(QStringLiteral("Запиши"));
    auto *cancel = new QPushButton(QStringLiteral("Отказ"));
    for (QPushButton *b : {m_testButton, m_forget, cancel})
        b->setAutoDefault(false);
    saveButton->setDefault(true);
    auto *bottom = new QHBoxLayout;
    bottom->addStretch();
    bottom->addWidget(saveButton);
    bottom->addWidget(cancel);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(what);
    layout->addWidget(m_enabled);
    layout->addLayout(form);
    layout->addWidget(stepsBox);
    layout->addLayout(bottom);

    connect(m_key, &QLineEdit::textChanged, this, &VisionSettingsDialog::updateTexts);
    connect(m_limit, &QSpinBox::valueChanged, this, &VisionSettingsDialog::updateTexts);
    connect(m_testButton, &QPushButton::clicked, this, &VisionSettingsDialog::testKey);
    connect(m_forget, &QPushButton::clicked, this, &VisionSettingsDialog::forgetKey);
    connect(saveButton, &QPushButton::clicked, this, &VisionSettingsDialog::save);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    updateTexts();
    setMinimumWidth(640);
    resize(660, layout->totalHeightForWidth(660)); // текстовете се пренасят - височината зависи от ширината
}

QString VisionSettingsDialog::typedOrSavedKey() const
{
    const QString typed = m_key->text().trimmed();
    return typed.isEmpty() ? m_settings.apiKey : typed;
}

void VisionSettingsDialog::updateTexts()
{
    const bool saved = !m_settings.apiKey.isEmpty();
    m_key->setPlaceholderText(saved ? QStringLiteral("записан е (поставете нов, за да го смените)")
                                    : QStringLiteral("поставете ключа тук"));
    m_forget->setVisible(saved);
    m_testButton->setEnabled(!m_test && !typedOrSavedKey().isEmpty());

    QString usage = QStringLiteral("Изпратени страници този месец: %1. Безплатни са първите %2.")
                        .arg(VisionUsage().used()).arg(VisionSettings::kFreePages);
    if (m_limit->value() > VisionSettings::kFreePages)
        usage += QStringLiteral(" <b>За останалите Google таксува около 1,50 $ на 1000 страници.</b>");
    else
        usage += QStringLiteral(" На лимита програмата спира да изпраща.");
    m_usage->setText(usage);
}

void VisionSettingsDialog::showResult(const QString &text, bool good)
{
    m_result->setStyleSheet(good ? QStringLiteral("color: #2E7D32;") : QStringLiteral("color: #B03030;"));
    m_result->setText(text);
}

void VisionSettingsDialog::testKey()
{
    VisionSettings settings = m_settings;
    settings.apiKey = typedOrSavedKey();
    settings.monthlyLimit = m_limit->value();
    m_test = new VisionClient(settings, VisionUsage(), this);
    const auto finish = [this](const QString &text, bool good) {
        m_test->deleteLater();
        m_test = nullptr;
        showResult(text, good);
        updateTexts();
    };
    connect(m_test, &VisionClient::finished, this, [finish](int, const QList<OcrWord> &words) {
        const bool read = !words.isEmpty() && words.first().text.contains(QStringLiteral("книга"), Qt::CaseInsensitive);
        finish(read ? QStringLiteral("Ключът работи.")
                    : QStringLiteral("Ключът работи, но пробната дума не е прочетена вярно."), true);
    });
    connect(m_test, &VisionClient::failed, this, [finish](int, const VisionError &error) { finish(error.message, false); });
    m_test->read(0, Vision::prepare(testImage()));
    m_testButton->setEnabled(false);
    m_result->setStyleSheet(QString());
    m_result->setText(QStringLiteral("Питам Google…"));
}

void VisionSettingsDialog::forgetKey()
{
    if (QMessageBox::question(this, windowTitle(), QStringLiteral("Да изтрия ли записания ключ от този компютър?"))
        != QMessageBox::Yes)
        return;
    VisionSettings settings = m_settings;
    settings.apiKey.clear();
    settings.enabled = false; // без ключ няма с какво да се проверява
    QString error;
    if (!settings.save(&error)) {
        QMessageBox::warning(this, windowTitle(), error);
        return;
    }
    m_settings = settings;
    m_enabled->setChecked(false);
    m_key->clear();
    showResult(QStringLiteral("Ключът е изтрит от компютъра. Ако вече не ви трябва, изтрийте го и в Google Cloud."), true);
    updateTexts();
}

void VisionSettingsDialog::save()
{
    VisionSettings settings = m_settings;
    settings.enabled = m_enabled->isChecked();
    settings.apiKey = typedOrSavedKey();
    settings.monthlyLimit = m_limit->value();
    if (settings.enabled && settings.apiKey.isEmpty()) {
        showResult(QStringLiteral("За проверката е нужен API ключ."), false);
        m_key->setFocus();
        return;
    }
    QString error;
    if (!settings.save(&error)) {
        QMessageBox::warning(this, windowTitle(), error);
        return;
    }
    accept();
}

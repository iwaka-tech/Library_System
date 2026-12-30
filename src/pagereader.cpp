#include "pagereader.h"

#include "neuralreader.h"

#include <QMetaObject>
#include <QPointer>
#include <QThread>

#include <algorithm>
#include <utility>

namespace {

// Качество на записаната снимка - на око не се различава от оригинала.
constexpr int kPhotoQuality = 92;

} // namespace

std::optional<QList<OcrWord>> PageReader::readWithNetwork(const QImage &page, const QList<OcrWord> &words, QString *error,
                                                          const std::atomic_bool *stop)
{
    const NeuralReader *network = NeuralReader::shared(error);
    return network ? network->read(page, words, error, stop) : std::nullopt;
}

PageReader::PageReader(QObject *parent, ReadFunction read, CheckFunction check)
    : QObject(parent)
    , m_read(std::move(read))
    , m_check(std::move(check))
{
    // Всяка страница са два процеса на Tesseract. Оставяме свободни ядра за
    // камерата и прозореца: при 12 ядра - 3 страници наведнъж, при 4 - една.
    m_pool.setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 4, 1, 3));
}

PageReader::~PageReader()
{
    for (const Job &job : std::as_const(m_jobs))
        *job.stop = true;
    m_pool.clear();       // още незапочнатите
    m_pool.waitForDone(); // започнатите виждат stop и свършват веднага
}

void PageReader::setVision(const VisionSettings &settings, const VisionUsage &usage)
{
    const QList<int> waiting = closeVision();
    if (settings.isReady()) {
        m_vision = new VisionClient(settings, usage, this);
        connect(m_vision, &VisionClient::finished, this,
                [this](int id, const QList<OcrWord> &words) { onChecked(id, words, SecondReader::Google); });
        connect(m_vision, &VisionClient::failed, this, &PageReader::onVisionFailed);
    }
    for (int id : waiting)
        startCheck(id);
}

QList<int> PageReader::closeVision()
{
    QList<int> waiting;
    if (!m_vision)
        return waiting;
    m_vision->disconnect(this);
    m_vision->deleteLater(); // не delete: може да сме извикани от негов сигнал
    m_vision = nullptr;
    for (auto it = m_jobs.cbegin(); it != m_jobs.cend(); ++it) {
        if (it->page.state == ScannedPage::State::Checking && it->atGoogle)
            waiting << it.key();
    }
    return waiting;
}

int PageReader::add(const QString &imagePath)
{
    const int id = ++m_lastId;
    Job job;
    job.page.imagePath = imagePath;
    m_jobs.insert(id, job);
    // Тази функция се изпълнява в друга нишка - затова не пипа m_jobs, а
    // получава копия и връща резултата със съобщение до главната нишка.
    m_pool.start([this, id, imagePath, stop = job.stop, read = m_read] {
        if (*stop)
            return;
        PageReading reading = read(QImage(imagePath), stop.get());
        if (*stop)
            return;
        if (reading.rotated != 0 && !reading.page.save(imagePath, "JPG", kPhotoQuality))
            reading.error = QStringLiteral("Изправената снимка не може да бъде записана.");
        reading.page = {}; // не пазим снимките в паметта - книгата може да е 300 страници
        QMetaObject::invokeMethod(this, [this, id, reading] { onRead(id, reading); }, Qt::QueuedConnection);
    });
    return id;
}

void PageReader::remove(int id)
{
    const auto it = m_jobs.constFind(id);
    if (it == m_jobs.constEnd())
        return;
    *it->stop = true;
    m_jobs.erase(it);
}

const ScannedPage *PageReader::page(int id) const
{
    const auto it = m_jobs.constFind(id);
    return it == m_jobs.constEnd() ? nullptr : &it->page;
}

int PageReader::unfinished() const
{
    return int(std::count_if(m_jobs.begin(), m_jobs.end(), [](const Job &job) { return !job.page.isReady(); }));
}

void PageReader::onRead(int id, const PageReading &reading)
{
    const auto it = m_jobs.find(id);
    if (it == m_jobs.end())
        return; // премахната е, докато се е чела
    ScannedPage &page = it->page;
    page.rotated = reading.rotated;
    page.words = reading.words;
    page.text = OcrCompare::alone(reading.words);
    page.problems = reading.error.isEmpty() ? reading.problems : QStringList{reading.error};
    page.tooFar = reading.tooFar;
    // Лошата снимка ще се прави наново - съобщаваме веднага, без да чакаме ИИ.
    // Празните листове и чистите картинки също няма какво да се проверяват.
    if (page.problems.isEmpty() && !page.words.isEmpty())
        startCheck(id);
    else
        finish(id);
}

void PageReader::startCheck(int id)
{
    Job &job = m_jobs[id];
    if (!m_vision && !m_check) {
        finish(id);
        return;
    }
    job.page.state = ScannedPage::State::Checking;
    job.page.note.clear();
    job.atGoogle = m_vision != nullptr;
    if (job.atGoogle)
        sendToGoogle(id);
    else
        checkHere(id);
    emit changed(id);
}

void PageReader::checkHere(int id)
{
    const Job &job = m_jobs[id];
    m_pool.start([this, id, path = job.page.imagePath, words = job.page.words, stop = job.stop, check = m_check] {
        if (*stop)
            return;
        QString error;
        const auto second = check(QImage(path), words, &error, stop.get());
        if (*stop)
            return;
        QMetaObject::invokeMethod(this, [this, id, second, error] {
            if (second) {
                onChecked(id, *second, SecondReader::Network);
            } else if (const auto it = m_jobs.find(id); it != m_jobs.end()) {
                it->page.note = error; // остава нашият прочит, непроверен
                finish(id);
            }
        }, Qt::QueuedConnection);
    });
}

void PageReader::sendToGoogle(int id)
{
    const Job &job = m_jobs[id];
    // Смаляването на снимката трае десети от секундата - и то е в отделна нишка.
    m_pool.start([this, id, path = job.page.imagePath, stop = job.stop, client = QPointer<VisionClient>(m_vision)] {
        if (*stop)
            return;
        const Vision::Upload upload = Vision::prepare(QImage(path));
        QMetaObject::invokeMethod(this, [this, id, upload, client] {
            // Ако междувременно проверката е сменена, за страницата вече се е
            // погрижила setVision().
            if (m_jobs.contains(id) && client && client == m_vision)
                m_vision->read(id, upload);
        }, Qt::QueuedConnection);
    });
}

void PageReader::onChecked(int id, const QList<OcrWord> &words, SecondReader by)
{
    const auto it = m_jobs.find(id);
    if (it == m_jobs.end())
        return;
    ScannedPage &page = it->page;
    page.checkedBy = by;
    page.text = OcrCompare::compare(page.words, words, by);
    if (page.text.tooManyDisputes() && !page.accepted)
        page.problems << QStringLiteral("Двата прочита се разминават на %1 места. По-бързо е да я снимате пак.").arg(page.text.disputes.size());
    finish(id);
}

void PageReader::onVisionFailed(int id, const VisionError &error)
{
    // Ако и следващите страници ще получат същия отказ, спираме да пращаме.
    // Оттам нататък, а и за страниците, които вече са на път, проверява мрежата.
    const QList<int> pages = error.stopAll ? closeVision() : QList<int>{id};
    for (int page : pages) {
        const auto it = m_jobs.find(page);
        if (it == m_jobs.end())
            continue;
        if (error.stopAll && m_check) {
            startCheck(page);
            continue;
        }
        it->page.note = error.message;
        finish(page);
    }
    if (error.stopAll)
        emit visionStopped(error.message);
}

void PageReader::finish(int id)
{
    m_jobs[id].page.state = ScannedPage::State::Ready;
    emit changed(id);
}

void PageReader::answer(int id, int dispute, Dispute::Answer answer, const QString &typed)
{
    const auto it = m_jobs.find(id);
    if (it == m_jobs.end() || dispute < 0 || dispute >= it->page.text.disputes.size())
        return;
    Dispute &d = it->page.text.disputes[dispute];
    d.answer = answer;
    d.typed = typed;
    emit changed(id);
}

void PageReader::takeAllFromGoogle(int id)
{
    const auto it = m_jobs.find(id);
    if (it == m_jobs.end() || it->page.checkedBy != SecondReader::Google)
        return;
    for (Dispute &d : it->page.text.disputes) {
        if (d.answer == Dispute::Answer::Open)
            d.answer = Dispute::Answer::Other;
    }
    emit changed(id);
}

void PageReader::accept(int id, bool accepted)
{
    const auto it = m_jobs.find(id);
    if (it == m_jobs.end())
        return;
    it->page.accepted = accepted;
    // Сега вече има смисъл и ИИ да я прочете.
    if (accepted && it->page.isReady() && !it->page.checkedBy && !it->page.words.isEmpty())
        startCheck(id);
    else
        emit changed(id);
}

QList<int> PageReader::unverified() const
{
    QList<int> ids;
    for (auto it = m_jobs.cbegin(); it != m_jobs.cend(); ++it) {
        const ScannedPage &page = it->page;
        if (page.isReady() && !page.isBad() && !page.checkedBy && !page.words.isEmpty())
            ids << it.key();
    }
    std::sort(ids.begin(), ids.end()); // в реда, в който са снимани
    return ids;
}

void PageReader::checkMissing()
{
    if (!m_vision)
        return;
    const QList<int> ids = unverified();
    for (int id : ids) {
        ScannedPage &page = m_jobs[id].page;
        page.words = page.text.result(); // вече дадените отговори остават в сила
        startCheck(id);
    }
}

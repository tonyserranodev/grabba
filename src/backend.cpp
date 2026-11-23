#include "backend.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUuid>
#include <QUrl>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace {
constexpr int kMaxNameBytes = 180;

bool isForbiddenNameChar(QChar ch)
{
    return ch == QLatin1Char('/') || ch == QLatin1Char('\\') || ch == QLatin1Char(':') ||
           ch == QLatin1Char('*') || ch == QLatin1Char('?') || ch == QLatin1Char('"') ||
           ch == QLatin1Char('<') || ch == QLatin1Char('>') || ch == QLatin1Char('|') ||
           ch.category() == QChar::Other_Control;
}

bool isTrimmedNameChar(QChar ch)
{
    return ch == QLatin1Char(' ') || ch == QLatin1Char('.');
}

QString environmentFirst(const char *name, const QString &fallback)
{
    const QString value = qEnvironmentVariable(name);
    return value.isEmpty() ? fallback : value;
}

QString resolveYtdlp(const QString &path)
{
    if (!path.isEmpty())
        return path;
    return environmentFirst("GRABBA_YTDLP", QStandardPaths::findExecutable("yt-dlp"));
}

QString resolveFfmpeg(const QString &path)
{
    if (!path.isEmpty())
        return path;
    return environmentFirst("GRABBA_FFMPEG", QStandardPaths::findExecutable("ffmpeg"));
}

QString resolveDestination(const QString &path)
{
    if (!path.isEmpty())
        return path;
    return environmentFirst("GRABBA_DESTINATION", QDir::homePath() + "/Samples");
}

QString resolveCacheRoot(const QString &path)
{
    if (!path.isEmpty())
        return path;
    return environmentFirst("GRABBA_CACHE",
                            QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) +
                                "/grabba");
}

QString firstErrorLine(const QByteArray &output)
{
    QString last;
    const QStringList lines = QString::fromUtf8(output).split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty())
            continue;
        last = line;
        if (line.startsWith(QStringLiteral("ERROR:"), Qt::CaseInsensitive))
            return line;
    }
    return last.isEmpty() ? QStringLiteral("yt-dlp failed.") : last;
}
} // namespace

QString Backend::normalizeUrl(const QString &input)
{
    const QString text = input.trimmed();
    const int http = text.indexOf(QStringLiteral("http://"));
    const int https = text.indexOf(QStringLiteral("https://"));
    if (http < 0 && https < 0)
        return text;

    const int start = http < 0 ? https : (https < 0 ? http : qMin(http, https));
    int end = start;
    while (end < text.size() && !text.at(end).isSpace())
        ++end;

    QString url = text.mid(start, end - start);
    while (!url.isEmpty() && QStringLiteral(".,;:!?)]}'\"").contains(url.at(url.size() - 1)))
        url.chop(1);
    return url;
}

QString Backend::sanitizeName(const QString &title)
{
    QString cleaned;
    bool pendingSpace = false;
    for (QChar ch : title) {
        if (isForbiddenNameChar(ch))
            continue;
        if (ch.isSpace()) {
            pendingSpace = !cleaned.isEmpty();
            continue;
        }
        if (pendingSpace) {
            cleaned += QLatin1Char(' ');
            pendingSpace = false;
        }
        cleaned += ch;
    }

    int first = 0;
    int last = cleaned.size() - 1;
    while (first <= last && isTrimmedNameChar(cleaned.at(first)))
        ++first;
    while (last >= first && isTrimmedNameChar(cleaned.at(last)))
        --last;

    QString name;
    int bytes = 0;
    for (int i = first; i <= last;) {
        const QChar ch = cleaned.at(i);
        int width = 1;
        if (ch.isHighSurrogate() && i + 1 <= last && cleaned.at(i + 1).isLowSurrogate())
            width = 2;
        const int size = cleaned.mid(i, width).toUtf8().size();
        if (bytes + size > kMaxNameBytes)
            break;
        name += cleaned.mid(i, width);
        bytes += size;
        i += width;
    }

    return name.isEmpty() ? QStringLiteral("video") : name;
}

bool Backend::targetExists(const QString &directory, const QString &name)
{
    const QDir dir(directory);
    const QFileInfoList entries = dir.entryInfoList(QDir::Files);
    for (const QFileInfo &entry : entries) {
        if (entry.completeBaseName() == name)
            return true;
    }
    return false;
}

QStringList Backend::resolveArguments(const QString &url)
{
    return {QStringLiteral("--no-playlist"), QStringLiteral("--skip-download"),
            QStringLiteral("--no-warnings"), QStringLiteral("--print"),
            QStringLiteral("%(title)s"), QStringLiteral("--"), url};
}

QStringList Backend::downloadArguments(const QString &url, const QString &name, const QString &cacheDir)
{
    return {QStringLiteral("--newline"), QStringLiteral("--no-playlist"),
            QStringLiteral("--no-warnings"), QStringLiteral("-f"),
            QStringLiteral("bestvideo*+bestaudio/best"), QStringLiteral("--progress-template"),
            QStringLiteral("download:%(progress.downloaded_bytes)s/%(progress.total_bytes_estimate)s/"
                           "%(progress.speed)s/%(progress.eta)s"),
            QStringLiteral("-o"), cacheDir + QLatin1Char('/') + name + QStringLiteral(".%(ext)s"),
            QStringLiteral("--"), url};
}

Backend::Backend(const QString &ytdlp, const QString &ffmpeg, const QString &destination,
                 const QString &cacheRoot, int resolveTimeoutMs, int stallTimeoutMs, QObject *parent)
    : QObject(parent),
      m_ytdlp(resolveYtdlp(ytdlp)),
      m_ffmpeg(resolveFfmpeg(ffmpeg)),
      m_destination(resolveDestination(destination)),
      m_cacheRoot(resolveCacheRoot(cacheRoot)),
      m_resolveTimeoutMs(resolveTimeoutMs),
      m_stallTimeoutMs(stallTimeoutMs)
{
    m_resolveTimeout.setSingleShot(true);
    m_resolveTimeout.setInterval(m_resolveTimeoutMs);
    connect(&m_process, &QProcess::finished, this, &Backend::onResolveFinished);
    connect(&m_process, &QProcess::errorOccurred, this, &Backend::onProcessError);
    connect(&m_resolveTimeout, &QTimer::timeout, this, &Backend::onResolveTimeout);
    connect(&m_downloadProcess, &QProcess::finished, this, &Backend::onDownloadFinished);
    connect(&m_downloadProcess, &QProcess::errorOccurred, this, &Backend::onDownloadProcessError);
}

bool Backend::busy() const
{
    return m_status == Resolving || m_status == Downloading;
}

bool Backend::canDownload() const
{
    return m_status == Ready && !m_fileName.isEmpty();
}

void Backend::setStatus(Status status)
{
    if (m_status == status)
        return;
    m_status = status;
    emit statusChanged();
    emit busyChanged();
    emit canDownloadChanged();
}

void Backend::fail(const QString &message)
{
    m_errorMessage = message;
    emit errorMessageChanged();
    setStatus(Error);
    emit resolved(false);
}

void Backend::setUrl(const QString &url)
{
    if (busy())
        return;
    ++m_generation; // any in-flight process now belongs to the previous URL
    m_url = normalizeUrl(url);
    m_title.clear();
    m_outputPath.clear();
    emit outputPathChanged();
    m_errorMessage.clear();
    m_nameEdited = false;
    setStatus(Empty);
    emit urlChanged();
    emit titleChanged();
    emit errorMessageChanged();
}

void Backend::setFileName(const QString &name)
{
    m_fileName = name;
    m_nameEdited = true;
    emit fileNameChanged();
    emit canDownloadChanged();
}

void Backend::resolve()
{
    if (busy() || m_process.state() != QProcess::NotRunning)
        return;
    if (m_url.isEmpty() || (!m_url.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive) &&
                            !m_url.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive))) {
        fail(QStringLiteral("That doesn't look like a link."));
        return;
    }

    ++m_generation;
    m_processGeneration = m_generation;
    m_errorMessage.clear();
    emit errorMessageChanged();
    setStatus(Resolving);
    m_resolveTimeout.start();
    m_process.start(m_ytdlp, resolveArguments(m_url));
    if (m_status != Resolving) // a synchronous FailedToStart already stopped it
        m_resolveTimeout.stop();
}

QString Backend::parseTitle(const QByteArray &output)
{
    const QStringList lines = QString::fromUtf8(output).split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty())
            return trimmed;
    }
    return QString();
}

void Backend::onResolveFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (m_status != Resolving || m_processGeneration != m_generation)
        return;
    m_resolveTimeout.stop();

    const QByteArray output = m_process.readAllStandardOutput();
    const QByteArray errors = m_process.readAllStandardError();
    if (exitCode != 0 || exitStatus != QProcess::NormalExit) {
        fail(firstErrorLine(errors));
        return;
    }

    const QString title = parseTitle(output);
    if (title.isEmpty()) {
        fail(QStringLiteral("yt-dlp did not return a title."));
        return;
    }

    m_title = title;
    emit titleChanged();
    if (!m_nameEdited) {
        m_fileName = sanitizeName(title);
        emit fileNameChanged();
    }
    setStatus(Ready);
    emit resolved(true);
}

void Backend::onProcessError(QProcess::ProcessError error)
{
    if (m_status != Resolving || m_processGeneration != m_generation || error != QProcess::FailedToStart)
        return;
    m_resolveTimeout.stop();
    fail(QStringLiteral("yt-dlp could not be started."));
}

void Backend::onResolveTimeout()
{
    if (m_status != Resolving || m_processGeneration != m_generation)
        return;

    // Reap the process before notifying: a statusChanged/resolved slot may
    // reenter setUrl()+resolve(), and QProcess cannot start a second process.
    // The generation bump also discards the finished() delivered by the wait.
    ++m_generation;
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(1000);
    }
    fail(QStringLiteral("The link took too long to answer."));
}

void Backend::resetProgress()
{
    m_progress = 0.0;
    m_stage.clear();
    m_speed.clear();
    m_eta.clear();
}

void Backend::removeCache()
{
    if (m_cacheDir.isEmpty())
        return;
    QDir(m_cacheDir).removeRecursively();
    m_cacheDir.clear();
}

void Backend::finishWithError(const QString &message)
{
    ++m_generation; // discard callbacks from a process that is winding down
    if (m_downloadProcess.state() != QProcess::NotRunning) {
        m_downloadProcess.kill();
        m_downloadProcess.waitForFinished(1000);
    }
    removeCache();
    m_errorMessage = message;
    emit errorMessageChanged();
    setStatus(Error);
    emit finished(false);
}

void Backend::download()
{
    if (busy())
        return;
    if (m_url.isEmpty()) {
        finishWithError(QStringLiteral("Paste a link first."));
        return;
    }
    if (m_fileName.isEmpty()) {
        finishWithError(QStringLiteral("Give the file a name first."));
        return;
    }
    if (!QFileInfo(m_ffmpeg).isExecutable()) {
        finishWithError(QStringLiteral("ffmpeg is required to merge the video and audio."));
        return;
    }
    if (targetExists(m_destination, m_fileName)) {
        finishWithError(QString("A file named \"%1\" already exists in ~/Samples.").arg(m_fileName));
        return;
    }

    const QString cacheDir = m_cacheRoot + QLatin1Char('/') +
                             QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!QDir().mkpath(cacheDir)) {
        finishWithError(QStringLiteral("The download cache could not be created."));
        return;
    }
    m_cacheDir = cacheDir;

    ++m_generation;
    m_processGeneration = m_generation;
    m_errorMessage.clear();
    m_outputPath.clear();
    emit errorMessageChanged();
    emit outputPathChanged();
    resetProgress();
    setStatus(Downloading);
    m_downloadProcess.start(m_ytdlp, downloadArguments(m_url, m_fileName, cacheDir));
    if (m_status != Downloading) // a synchronous FailedToStart already stopped it
        removeCache();
}

void Backend::openDestination()
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_destination));
}

void Backend::onDownloadFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (m_status != Downloading || m_processGeneration != m_generation)
        return;

    if (exitCode != 0 || exitStatus != QProcess::NormalExit) {
        finishWithError(firstErrorLine(m_downloadProcess.readAllStandardError()));
        return;
    }

    const QString file = findDownloadedFile(m_cacheDir);
    if (file.isEmpty()) {
        finishWithError(QStringLiteral("yt-dlp finished but produced no file."));
        return;
    }

    QString error;
    const QString target = m_destination + QLatin1Char('/') + QFileInfo(file).fileName();
    if (!moveWithoutReplacing(file, target, &error)) {
        finishWithError(error.isEmpty() ? QStringLiteral("Could not save the file.") : error);
        return;
    }

    m_outputPath = target;
    emit outputPathChanged();
    removeCache();
    setStatus(Done);
    emit finished(true);
}

void Backend::onDownloadProcessError(QProcess::ProcessError error)
{
    if (m_status != Downloading || m_processGeneration != m_generation ||
        error != QProcess::FailedToStart)
        return;
    finishWithError(QStringLiteral("yt-dlp could not be started."));
}

QString Backend::findDownloadedFile(const QString &directory)
{
    const QDir dir(directory);
    const QFileInfoList entries =
        dir.entryInfoList(QDir::Files | QDir::Hidden | QDir::NoSymLinks);
    QString largest;
    qint64 largestSize = -1;
    for (const QFileInfo &entry : entries) {
        const QString name = entry.fileName();
        if (name.startsWith(QLatin1Char('.')) ||
            name.endsWith(QStringLiteral(".part")) ||
            name.endsWith(QStringLiteral(".ytdl")) ||
            name.endsWith(QStringLiteral(".temp")))
            continue;
        if (entry.size() > largestSize) {
            largestSize = entry.size();
            largest = entry.absoluteFilePath();
        }
    }
    return largest;
}

bool Backend::moveWithoutReplacing(const QString &source, const QString &target, QString *error)
{
    // A hard link is an atomic no-replace move: it fails if the name is taken.
    // QFile::link() makes a *symbolic* link on Unix, which would dangle once the
    // cache is removed, so use the real link() syscall there.
#ifdef Q_OS_UNIX
    if (::link(QFile::encodeName(source).constData(), QFile::encodeName(target).constData()) == 0) {
        QFile::remove(source);
        return true;
    }
#endif
    if (QFileInfo::exists(target)) {
        if (error)
            *error = QStringLiteral("the name is already taken");
        return false;
    }

    // Different filesystems: create the target exclusively, then copy.
    QFile input(source);
    QFile output(target);
    if (!input.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("could not read the downloaded file.");
        return false;
    }
    if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        if (error)
            *error = QStringLiteral("could not create the destination file.");
        return false;
    }

    const auto copyFailed = [&](const QString &message) {
        output.close();
        output.remove();
        if (error)
            *error = message;
        return false;
    };

    QByteArray buffer(64 * 1024, Qt::Uninitialized);
    while (true) {
        const qint64 read = input.read(buffer.data(), buffer.size());
        if (read < 0)
            return copyFailed(QStringLiteral("could not read the downloaded file."));
        if (read == 0)
            break;
        qint64 written = 0;
        while (written < read) {
            const qint64 n = output.write(buffer.constData() + written, read - written);
            if (n <= 0)
                return copyFailed(QStringLiteral("could not write the destination file."));
            written += n;
        }
    }
    if (!output.flush() || output.error() != QFileDevice::NoError)
        return copyFailed(QStringLiteral("could not write the destination file."));

    output.close();
    input.close();
    QFile::remove(source);
    return true;
}

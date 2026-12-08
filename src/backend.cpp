#include "backend.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUuid>
#include <QUrl>

#include "settings.h"

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace {
constexpr int kMaxNameBytes = 180;
// ffmpeg merging two streams or decoding audio can stay silent for minutes; it
// is not a network stall, so give that phase its own, much longer, watchdog.
constexpr int kMergeTimeoutMs = 10 * 60 * 1000;

bool isAudioFormat(const QString &format)
{
    return format == QStringLiteral("audio-wav") || format == QStringLiteral("audio-flac");
}

QString audioExtension(const QString &format)
{
    return format == QStringLiteral("audio-flac") ? QStringLiteral("flac") : QStringLiteral("wav");
}

QString formatSelector(const QString &format)
{
    if (isAudioFormat(format))
        return QStringLiteral("bestaudio/best");
    if (format == QStringLiteral("video-2160p"))
        return QStringLiteral("bestvideo*[height<=2160]+bestaudio/best[height<=2160]");
    if (format == QStringLiteral("video-1440p"))
        return QStringLiteral("bestvideo*[height<=1440]+bestaudio/best[height<=1440]");
    if (format == QStringLiteral("video-1080p"))
        return QStringLiteral("bestvideo*[height<=1080]+bestaudio/best[height<=1080]");
    if (format == QStringLiteral("video-720p"))
        return QStringLiteral("bestvideo*[height<=720]+bestaudio/best[height<=720]");
    if (format == QStringLiteral("video-480p"))
        return QStringLiteral("bestvideo*[height<=480]+bestaudio/best[height<=480]");
    // video-best, and a defensive fallback for ids that bypass validation.
    return QStringLiteral("bestvideo*+bestaudio/best");
}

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
    const QString environment = environmentFirst("GRABBA_YTDLP", QString());
    if (!environment.isEmpty())
        return environment;
    const QString bundled = Backend::findBundled(QCoreApplication::applicationDirPath(),
                                                 QStringLiteral("yt-dlp"));
    if (!bundled.isEmpty())
        return bundled;
    return QStandardPaths::findExecutable("yt-dlp");
}

QString resolveFfmpeg(const QString &path)
{
    if (!path.isEmpty())
        return path;
    const QString environment = environmentFirst("GRABBA_FFMPEG", QString());
    if (!environment.isEmpty())
        return environment;
    const QString bundled = Backend::findBundled(QCoreApplication::applicationDirPath(),
                                                 QStringLiteral("ffmpeg"));
    if (!bundled.isEmpty())
        return bundled;
    return QStandardPaths::findExecutable("ffmpeg");
}

QString resolveDestination(const QString &path)
{
    if (!path.isEmpty())
        return path;
    const QString environment = environmentFirst("GRABBA_DESTINATION", QString());
    if (!environment.isEmpty())
        return environment;
    const QString saved = Settings::destination();
    if (!saved.isEmpty())
        return saved;
    return QDir::homePath() + "/Samples";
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
    return last.isEmpty() ? QCoreApplication::translate("Backend", "yt-dlp failed.") : last;
}

QString firstNonEmptyLine(const QByteArray &output)
{
    for (const QString &raw : QString::fromUtf8(output).split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        if (!line.isEmpty())
            return line;
    }
    return QString();
}

QString lastNonEmptyLine(const QByteArray &output)
{
    QString last;
    for (const QString &raw : QString::fromUtf8(output).split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        if (!line.isEmpty())
            last = line;
    }
    return last;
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

QString Backend::findBundled(const QString &directory, const QString &name)
{
    return QStandardPaths::findExecutable(name, {directory});
}

QStringList Backend::resolveArguments(const QString &url)
{
    return {QStringLiteral("--no-playlist"), QStringLiteral("--skip-download"),
            QStringLiteral("--no-warnings"), QStringLiteral("--print"),
            QStringLiteral("%(title)s"), QStringLiteral("--"), url};
}

QStringList Backend::downloadArguments(const QString &url, const QString &name,
                                       const QString &cacheDir, const QString &format,
                                       const QString &ffmpegLocation)
{
    // The name is a base name, but yt-dlp still expands its output template.
    // Doubling '%' keeps a literal percent sign (or a title that looks like a
    // placeholder) from being interpreted.
    QString escaped = name;
    escaped.replace(QLatin1Char('%'), QStringLiteral("%%"));

    QStringList arguments = {QStringLiteral("--newline"), QStringLiteral("--no-playlist"),
                             QStringLiteral("--no-warnings"), QStringLiteral("-f"),
                             formatSelector(format)};
    if (isAudioFormat(format)) {
        arguments << QStringLiteral("-x") << QStringLiteral("--audio-format")
                  << audioExtension(format);
    }
    arguments << QStringLiteral("--progress-template")
              // "download:" selects the type; "grabba:" is the sentinel the
              // parser looks for, because yt-dlp strips the type selector.
              << QStringLiteral("download:grabba:%(progress.downloaded_bytes)s/"
                                "%(progress.total_bytes_estimate)s/%(progress.speed)s/"
                                "%(progress.eta)s")
              << QStringLiteral("-o")
              << cacheDir + QLatin1Char('/') + escaped + QStringLiteral(".%(ext)s");
    if (!ffmpegLocation.isEmpty())
        arguments << QStringLiteral("--ffmpeg-location") << ffmpegLocation;
    arguments << QStringLiteral("--") << url;
    return arguments;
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
    m_stallTimeout.setSingleShot(true);
    m_stallTimeout.setInterval(m_stallTimeoutMs);
    m_updateTimeout.setSingleShot(true);
    m_updateTimeout.setInterval(120000);
    connect(&m_process, &QProcess::finished, this, &Backend::onResolveFinished);
    connect(&m_process, &QProcess::errorOccurred, this, &Backend::onProcessError);
    connect(&m_resolveTimeout, &QTimer::timeout, this, &Backend::onResolveTimeout);
    connect(&m_downloadProcess, &QProcess::finished, this, &Backend::onDownloadFinished);
    connect(&m_downloadProcess, &QProcess::errorOccurred, this, &Backend::onDownloadProcessError);
    connect(&m_downloadProcess, &QProcess::readyReadStandardOutput, this,
            &Backend::onDownloadReadyRead);
    connect(&m_stallTimeout, &QTimer::timeout, this, &Backend::onStallTimeout);
    connect(&m_updateProcess, &QProcess::finished, this, &Backend::onUpdateFinished);
    connect(&m_updateProcess, &QProcess::errorOccurred, this, &Backend::onUpdateError);
    connect(&m_updateTimeout, &QTimer::timeout, this, &Backend::onUpdateTimeout);
}

Backend::~Backend()
{
    ++m_generation; // ignore anything the dying processes emit
    m_resolveTimeout.stop();
    m_stallTimeout.stop();
    m_updateTimeout.stop();
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(1000);
    }
    if (m_downloadProcess.state() != QProcess::NotRunning) {
        m_downloadProcess.kill();
        m_downloadProcess.waitForFinished(1000);
    }
    if (m_updateProcess.state() != QProcess::NotRunning) {
        m_updateProcess.kill();
        m_updateProcess.waitForFinished(1000);
    }
    removeCache();
}

bool Backend::busy() const
{
    return m_status == Resolving || m_status == Downloading;
}

bool Backend::canDownload() const
{
    return m_status == Ready && !m_fileName.isEmpty() && !m_updating;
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
    if (m_status == Downloading)
        return;
    if (m_status == Resolving)
        cancel(); // a new link replaces the resolve that is still in flight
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

void Backend::setFormat(const QString &id)
{
    if (m_format == id)
        return;
    m_format = id;
    emit formatChanged();
}

void Backend::setDestination(const QString &path)
{
    if (busy())
        return;
    QString normalized = path.trimmed();
    if (normalized.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive))
        normalized = QUrl(normalized).toLocalFile();
    if (normalized.isEmpty() || normalized == m_destination)
        return;
    m_destination = normalized;
    emit destinationChanged();
    // A download-time Error (name taken, bad folder) is fixable by choosing
    // another folder, just as editing the name clears it.
    if (m_status == Error && !m_title.isEmpty() && !m_fileName.trimmed().isEmpty()) {
        m_errorMessage.clear();
        emit errorMessageChanged();
        setStatus(Ready);
    }
}

void Backend::setFileName(const QString &name)
{
    m_fileName = name;
    m_nameEdited = true;
    emit fileNameChanged();
    // A download-time Error (bad name, name taken) is fixable by editing the
    // name field; a resolve-time Error has no title and stays an Error.
    if (m_status == Error && !m_title.isEmpty() && !m_fileName.trimmed().isEmpty()) {
        m_errorMessage.clear();
        emit errorMessageChanged();
        setStatus(Ready);
    }
    emit canDownloadChanged();
}

void Backend::resolve()
{
    if (busy() || m_updating || m_process.state() != QProcess::NotRunning)
        return;
    if (m_url.isEmpty() || (!m_url.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive) &&
                            !m_url.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive))) {
        fail(tr("That doesn't look like a link."));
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

Backend::Progress Backend::parseProgressLine(const QString &line)
{
    Progress result;
    const QString prefix = QStringLiteral("grabba:");
    const QString text = line.trimmed();
    if (!text.startsWith(prefix))
        return result;

    const QStringList fields = text.mid(prefix.size()).split(QLatin1Char('/'));
    if (fields.size() != 4)
        return result;

    bool downloadedOk = false;
    bool totalOk = false;
    bool speedOk = false;
    bool etaOk = false;
    const qint64 downloaded = fields.at(0).toLongLong(&downloadedOk);
    const qint64 total = fields.at(1).toLongLong(&totalOk);
    const double speed = fields.at(2).toDouble(&speedOk);
    const int eta = fields.at(3).toInt(&etaOk);
    if (!downloadedOk || !totalOk || !speedOk || !etaOk)
        return result; // yt-dlp writes "NA" for unknown values

    result.valid = true;
    result.downloaded = downloaded;
    result.total = total;
    result.speed = speed;
    result.eta = eta;
    return result;
}

QString Backend::formatSpeed(double bytesPerSecond)
{
    if (bytesPerSecond <= 0.0)
        return QString();

    static const char *units[] = {"B/s", "KiB/s", "MiB/s", "GiB/s"};
    int unit = 0;
    double value = bytesPerSecond;
    while (value >= 1024.0 && unit < 3) {
        value /= 1024.0;
        ++unit;
    }
    return QString::number(value, 'f', 1) + QLatin1Char(' ') +
           QString::fromLatin1(units[unit]);
}

QString Backend::formatEta(int seconds)
{
    if (seconds <= 0)
        return QString();

    const int hours = seconds / 3600;
    const int minutes = (seconds / 60) % 60;
    const int secs = seconds % 60;
    const QChar pad = QLatin1Char('0');
    if (hours > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(hours)
            .arg(minutes, 2, 10, pad)
            .arg(secs, 2, 10, pad);
    }
    return QStringLiteral("%1:%2").arg(minutes).arg(secs, 2, 10, pad);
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
        fail(tr("yt-dlp did not return a title."));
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
    fail(tr("yt-dlp could not be started."));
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
    fail(tr("The link took too long to answer."));
}

void Backend::resetProgress()
{
    m_progress = 0.0;
    m_stage.clear();
    m_speed.clear();
    m_eta.clear();
    m_streams = 0;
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
    m_stallTimeout.stop();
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

void Backend::cancel()
{
    if (m_status == Resolving) {
        m_resolveTimeout.stop();
        ++m_generation; // discard the finished() delivered by the kill below
        if (m_process.state() != QProcess::NotRunning) {
            m_process.kill();
            m_process.waitForFinished(1000);
        }
        resetProgress();
        emit progressChanged();
        m_errorMessage.clear();
        emit errorMessageChanged();
        setStatus(Empty);
        emit resolved(false);
        return;
    }
    if (m_status != Downloading)
        return;

    m_stallTimeout.stop();
    ++m_generation; // discard callbacks from the process we are about to kill
    if (m_downloadProcess.state() != QProcess::NotRunning) {
        m_downloadProcess.kill();
        m_downloadProcess.waitForFinished(1000);
    }
    removeCache();
    resetProgress();
    emit progressChanged();
    setStatus(Ready);
    emit finished(false);
}

void Backend::updateYtdlp()
{
    if (busy() || m_updating || m_ytdlp.isEmpty())
        return;
    m_updateMessage.clear();
    m_updateTimedOut = false;
    m_updating = true;
    emit updateMessageChanged();
    emit updatingChanged();
    emit canDownloadChanged();
    m_updateTimeout.start();
    m_updateProcess.start(m_ytdlp, {QStringLiteral("-U")});
}

void Backend::onUpdateFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    m_updateTimeout.stop();
    const QByteArray out = m_updateProcess.readAllStandardOutput();
    const QByteArray err = m_updateProcess.readAllStandardError();
    if (m_updateTimedOut) {
        m_updateMessage = tr("yt-dlp update timed out.");
    } else if (exitCode == 0 && exitStatus == QProcess::NormalExit) {
        QString message = lastNonEmptyLine(out);
        if (message.isEmpty())
            message = lastNonEmptyLine(err);
        m_updateMessage = message.isEmpty() ? tr("yt-dlp is up to date.") : message;
    } else {
        QString message = firstNonEmptyLine(err);
        if (message.isEmpty())
            message = firstNonEmptyLine(out);
        m_updateMessage = message.isEmpty() ? tr("yt-dlp could not be updated.") : message;
    }
    m_updateTimedOut = false;
    m_updating = false;
    emit updatingChanged();
    emit canDownloadChanged();
    emit updateMessageChanged();
}

void Backend::onUpdateError(QProcess::ProcessError error)
{
    if (!m_updating || error != QProcess::FailedToStart)
        return;
    m_updateTimeout.stop();
    m_updateTimedOut = false;
    m_updating = false;
    m_updateMessage = tr("yt-dlp could not be started.");
    emit updatingChanged();
    emit canDownloadChanged();
    emit updateMessageChanged();
}

void Backend::onUpdateTimeout()
{
    if (!m_updating || m_updateProcess.state() == QProcess::NotRunning)
        return;
    m_updateTimedOut = true;
    m_updateProcess.kill();
}

void Backend::onDownloadReadyRead()
{
    if (m_status != Downloading || m_processGeneration != m_generation)
        return;
    // QProcess keeps partial lines in its own buffer, so readLine() handles
    // lines split across several readyRead signals. Draining matters: yt-dlp
    // can otherwise fill the pipe and block forever.
    drainDownloadOutput();
}

void Backend::drainDownloadOutput()
{
    while (m_downloadProcess.canReadLine()) {
        const QString line = QString::fromUtf8(m_downloadProcess.readLine()).trimmed();
        if (!line.isEmpty())
            handleDownloadOutput(line);
    }
}

void Backend::handleDownloadOutput(const QString &line)
{
    m_stallTimeout.start(); // any output proves the download is still alive

    const Progress progress = parseProgressLine(line);
    if (progress.valid) {
        if (progress.total > 0) {
            const double fraction = static_cast<double>(progress.downloaded) /
                                    static_cast<double>(progress.total);
            m_progress = qBound(0.0, fraction, 1.0);
        }
        m_speed = formatSpeed(progress.speed);
        m_eta = formatEta(progress.eta);
        emit progressChanged();
        return;
    }

    if (line.contains(QStringLiteral("[download] Destination:"))) {
        ++m_streams;
        m_stage = isAudioFormat(m_downloadFormat) || m_streams > 1 ? QStringLiteral("audio")
                                                                   : QStringLiteral("video");
        if (m_streams > 1)
            m_progress = 0.0; // each new stream starts its own bar
        m_stallTimeout.setInterval(m_stallTimeoutMs);
        m_stallTimeout.start();
        emit progressChanged();
        return;
    }

    if (line.contains(QStringLiteral("[Merger]"))) {
        m_stage = QStringLiteral("merging");
        m_progress = 1.0;
        // Merging is local work and can be silent for minutes, so restart the
        // watchdog with the longer post-processing timeout instead of the
        // network one.
        m_stallTimeout.setInterval(kMergeTimeoutMs);
        m_stallTimeout.start();
        emit progressChanged();
        return;
    }

    if (line.contains(QStringLiteral("[ExtractAudio]"))) {
        m_stage = QStringLiteral("converting");
        m_progress = 1.0;
        // The network figures belong to the stream that just finished; only
        // the converting label should show while ffmpeg decodes.
        m_speed.clear();
        m_eta.clear();
        // Extracting audio is local work with the same silent-ffmpeg risk as
        // merging, so it restarts the same long watchdog.
        m_stallTimeout.setInterval(kMergeTimeoutMs);
        m_stallTimeout.start();
        emit progressChanged();
        return;
    }
}

void Backend::onStallTimeout()
{
    if (m_status != Downloading || m_processGeneration != m_generation)
        return;
    finishWithError(tr("The download stalled."));
}

void Backend::download()
{
    // Ready is the only state a download may start from: Done and Error must
    // not re-run, and a re-run after Done would only say "already exists".
    if (m_status != Ready || m_updating)
        return;
    if (m_url.isEmpty()) {
        finishWithError(tr("Paste a link first."));
        return;
    }
    if (m_fileName.trimmed().isEmpty()) {
        finishWithError(tr("Give the file a name first."));
        return;
    }
    // The name is a base name, never a path. Reject instead of silently
    // rewriting, so the person knows why their name was not used.
    if (m_fileName.contains(QLatin1Char('/')) || m_fileName.contains(QLatin1Char('\\'))) {
        finishWithError(tr("The file name cannot contain a path separator."));
        return;
    }
    bool hasControl = false;
    for (QChar ch : m_fileName) {
        if (ch.category() == QChar::Other_Control) {
            hasControl = true;
            break;
        }
    }
    if (hasControl) {
        finishWithError(tr("The file name cannot contain control characters."));
        return;
    }
    if (m_fileName.toUtf8().size() > kMaxNameBytes) {
        finishWithError(tr("The file name must be %1 bytes or fewer.").arg(kMaxNameBytes));
        return;
    }
    if (!QFileInfo(m_ffmpeg).isExecutable()) {
        finishWithError(tr("ffmpeg is required to process the download."));
        return;
    }
    if (!QDir().mkpath(m_destination)) {
        finishWithError(tr("The destination folder could not be created: %1").arg(m_destination));
        return;
    }
    if (targetExists(m_destination, m_fileName)) {
        finishWithError(tr("A file named \"%1\" already exists in %2.").arg(m_fileName, m_destination));
        return;
    }

    const QString cacheDir = m_cacheRoot + QLatin1Char('/') +
                             QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!QDir().mkpath(cacheDir)) {
        finishWithError(tr("The download cache could not be created."));
        return;
    }
    m_cacheDir = cacheDir;
    if (m_downloadFormat != m_format) {
        m_downloadFormat = m_format;
        emit downloadFormatChanged();
    }

    ++m_generation;
    m_processGeneration = m_generation;
    m_errorMessage.clear();
    m_outputPath.clear();
    emit errorMessageChanged();
    emit outputPathChanged();
    resetProgress();
    emit progressChanged();
    setStatus(Downloading);
    m_stallTimeout.setInterval(m_stallTimeoutMs);
    m_downloadProcess.start(m_ytdlp,
                            downloadArguments(m_url, m_fileName, cacheDir, m_downloadFormat,
                                              m_ffmpeg));
    if (m_status != Downloading) { // a synchronous FailedToStart already stopped it
        removeCache();
        return;
    }
    m_stallTimeout.start();
}

void Backend::openDestination()
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_destination));
}

void Backend::onDownloadFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (m_status != Downloading || m_processGeneration != m_generation)
        return;

    drainDownloadOutput(); // pick up a final line without a trailing newline
    m_stallTimeout.stop();
    if (exitCode != 0 || exitStatus != QProcess::NormalExit) {
        finishWithError(firstErrorLine(m_downloadProcess.readAllStandardError()));
        return;
    }

    const QString file = findDownloadedFile(m_cacheDir);
    if (file.isEmpty()) {
        finishWithError(tr("yt-dlp finished but produced no file."));
        return;
    }

    QString error;
    const QString target = m_destination + QLatin1Char('/') + QFileInfo(file).fileName();
    if (!moveWithoutReplacing(file, target, &error)) {
        finishWithError(error.isEmpty() ? tr("Could not save the file.") : error);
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
    finishWithError(tr("yt-dlp could not be started."));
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
            *error = QCoreApplication::translate("Backend", "the name is already taken");
        return false;
    }

    // Different filesystems: create the target exclusively, then copy.
    QFile input(source);
    QFile output(target);
    if (!input.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QCoreApplication::translate("Backend", "could not read the downloaded file.");
        return false;
    }
    if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        if (error)
            *error = QCoreApplication::translate("Backend", "could not create the destination file.");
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
            return copyFailed(QCoreApplication::translate("Backend", "could not read the downloaded file."));
        if (read == 0)
            break;
        qint64 written = 0;
        while (written < read) {
            const qint64 n = output.write(buffer.constData() + written, read - written);
            if (n <= 0)
                return copyFailed(QCoreApplication::translate("Backend", "could not write the destination file."));
            written += n;
        }
    }
    if (!output.flush() || output.error() != QFileDevice::NoError)
        return copyFailed(QCoreApplication::translate("Backend", "could not write the destination file."));

    output.close();
    input.close();
    QFile::remove(source);
    return true;
}

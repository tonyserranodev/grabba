#include "backend.h"

#include <QDir>
#include <QFileInfo>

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

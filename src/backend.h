#pragma once
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString url READ url WRITE setUrl NOTIFY urlChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QString fileName READ fileName WRITE setFileName NOTIFY fileNameChanged)
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged)
    Q_PROPERTY(QString destination READ destination NOTIFY destinationChanged)

public:
    enum Status { Empty, Resolving, Ready, Downloading, Done, Error };
    Q_ENUM(Status)

    explicit Backend(const QString &ytdlp = {}, const QString &ffmpeg = {},
                     const QString &destination = {}, const QString &cacheRoot = {},
                     int resolveTimeoutMs = 20000, int stallTimeoutMs = 120000,
                     QObject *parent = nullptr);

    QString url() const { return m_url; }
    QString title() const { return m_title; }
    QString fileName() const { return m_fileName; }
    Status status() const { return m_status; }
    QString errorMessage() const { return m_errorMessage; }
    QString destination() const { return m_destination; }

    bool busy() const;
    bool canDownload() const;

    void setUrl(const QString &url);
    void setFileName(const QString &name);
    Q_INVOKABLE void resolve();

    static QString parseTitle(const QByteArray &output);

    static QString normalizeUrl(const QString &input);
    static QString sanitizeName(const QString &title);
    static bool targetExists(const QString &directory, const QString &name);
    static QStringList resolveArguments(const QString &url);
    static QStringList downloadArguments(const QString &url, const QString &name, const QString &cacheDir);

signals:
    void urlChanged();
    void titleChanged();
    void fileNameChanged();
    void statusChanged();
    void errorMessageChanged();
    void destinationChanged();
    void resolved(bool ok);
    void finished(bool ok);

private:
    void setStatus(Status status);
    void fail(const QString &message);
    void onResolveFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onProcessError(QProcess::ProcessError error);
    void onResolveTimeout();

    QString m_ytdlp;
    QString m_ffmpeg;
    QString m_destination;
    QString m_cacheRoot;
    int m_resolveTimeoutMs;
    int m_stallTimeoutMs;

    QString m_url;
    QString m_title;
    QString m_fileName;
    QString m_outputPath;
    QString m_errorMessage;
    Status m_status = Empty;
    bool m_nameEdited = false;

    // Async callbacks are only honoured while they belong to the current
    // resolve cycle. setUrl() and resolve() bump the generation; the value
    // captured when a process starts is compared in every callback.
    quint64 m_generation = 0;
    quint64 m_processGeneration = 0;

    QProcess m_process;
    QTimer m_resolveTimeout;
};

#pragma once
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString url READ url WRITE setUrl NOTIFY urlChanged)
    Q_PROPERTY(QString format READ format WRITE setFormat NOTIFY formatChanged)
    Q_PROPERTY(QString downloadFormat READ downloadFormat NOTIFY downloadFormatChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QString fileName READ fileName WRITE setFileName NOTIFY fileNameChanged)
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged)
    Q_PROPERTY(QString destination READ destination WRITE setDestination NOTIFY destinationChanged)
    Q_PROPERTY(QUrl destinationUrl READ destinationUrl NOTIFY destinationChanged)
    Q_PROPERTY(QString outputPath READ outputPath NOTIFY outputPathChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool canDownload READ canDownload NOTIFY canDownloadChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString stage READ stage NOTIFY progressChanged)
    Q_PROPERTY(QString speed READ speed NOTIFY progressChanged)
    Q_PROPERTY(QString eta READ eta NOTIFY progressChanged)
    Q_PROPERTY(bool updating READ updating NOTIFY updatingChanged)
    Q_PROPERTY(QString updateMessage READ updateMessage NOTIFY updateMessageChanged)

public:
    enum Status { Empty, Resolving, Ready, Downloading, Done, Error };
    Q_ENUM(Status)

    struct Progress {
        bool valid = false;
        qint64 downloaded = 0;
        qint64 total = 0;
        double speed = 0.0;
        int eta = 0;
    };

    explicit Backend(const QString &ytdlp = {}, const QString &ffmpeg = {},
                     const QString &destination = {}, const QString &cacheRoot = {},
                     int resolveTimeoutMs = 20000, int stallTimeoutMs = 120000,
                     QObject *parent = nullptr);
    ~Backend() override;

    QString url() const { return m_url; }
    QString format() const { return m_format; }
    // The format of the running (or most recent) download, frozen when it
    // started. QML uses it for download-stage labels so a later property
    // change cannot rename the work in progress.
    QString downloadFormat() const { return m_downloadFormat; }
    QString title() const { return m_title; }
    QString fileName() const { return m_fileName; }
    Status status() const { return m_status; }
    QString errorMessage() const { return m_errorMessage; }
    QString destination() const { return m_destination; }
    QUrl destinationUrl() const { return QUrl::fromLocalFile(m_destination); }
    QString outputPath() const { return m_outputPath; }
    double progress() const { return m_progress; }
    QString stage() const { return m_stage; }
    QString speed() const { return m_speed; }
    QString eta() const { return m_eta; }
    bool updating() const { return m_updating; }
    QString updateMessage() const { return m_updateMessage; }

    bool busy() const;
    bool canDownload() const;

    void setUrl(const QString &url);
    void setFormat(const QString &id);
    void setFileName(const QString &name);
    void setDestination(const QString &path);
    Q_INVOKABLE void resolve();
    Q_INVOKABLE void download();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void openDestination();
    Q_INVOKABLE void updateYtdlp();

    static QString parseTitle(const QByteArray &output);
    static Progress parseProgressLine(const QString &line);
    static QString formatSpeed(double bytesPerSecond);
    static QString formatEta(int seconds);

    static QString normalizeUrl(const QString &input);
    static QString sanitizeName(const QString &title);
    static bool targetExists(const QString &directory, const QString &name);
    static QString findBundled(const QString &directory, const QString &name);
    static QStringList resolveArguments(const QString &url);
    static QStringList downloadArguments(const QString &url, const QString &name,
                                         const QString &cacheDir, const QString &format,
                                         const QString &ffmpegLocation = {});
    static QString findDownloadedFile(const QString &directory);
    static bool moveWithoutReplacing(const QString &source, const QString &target, QString *error = nullptr);

signals:
    void urlChanged();
    void formatChanged();
    void downloadFormatChanged();
    void titleChanged();
    void fileNameChanged();
    void statusChanged();
    void errorMessageChanged();
    void destinationChanged();
    void outputPathChanged();
    void busyChanged();
    void canDownloadChanged();
    void progressChanged();
    void updatingChanged();
    void updateMessageChanged();
    void resolved(bool ok);
    void finished(bool ok);

private:
    void setStatus(Status status);
    void fail(const QString &message);
    void finishWithError(const QString &message);
    void removeCache();
    void resetProgress();
    void onResolveFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onDownloadFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onProcessError(QProcess::ProcessError error);
    void onDownloadProcessError(QProcess::ProcessError error);
    void onResolveTimeout();
    void onDownloadReadyRead();
    void drainDownloadOutput();
    void handleDownloadOutput(const QString &line);
    void onStallTimeout();
    void onUpdateFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onUpdateError(QProcess::ProcessError error);
    void onUpdateTimeout();

    QString m_ytdlp;
    QString m_ffmpeg;
    QString m_destination;
    QString m_cacheRoot;
    int m_resolveTimeoutMs;
    int m_stallTimeoutMs;

    QString m_url;
    QString m_format = QStringLiteral("audio-wav");
    QString m_title;
    QString m_fileName;
    QString m_outputPath;
    QString m_errorMessage;
    QString m_cacheDir;
    // The format the running download started with. The live property may
    // change mid-run; this snapshot keeps its arguments and stage labels
    // consistent.
    QString m_downloadFormat = QStringLiteral("audio-wav");
    Status m_status = Empty;
    bool m_nameEdited = false;

    // Values reset for each download and fed by yt-dlp's stdout.
    double m_progress = 0.0;
    QString m_stage;
    QString m_speed;
    QString m_eta;
    int m_streams = 0;

    // Async callbacks are only honoured while they belong to the current
    // resolve/download cycle. setUrl(), resolve() and download() bump the
    // generation; the value captured when a process starts is compared in
    // every callback.
    quint64 m_generation = 0;
    quint64 m_processGeneration = 0;

    QProcess m_process;
    QProcess m_downloadProcess;
    QTimer m_resolveTimeout;
    QTimer m_stallTimeout;
    QProcess m_updateProcess;
    QTimer m_updateTimeout;
    bool m_updating = false;
    bool m_updateTimedOut = false;
    QString m_updateMessage;
};

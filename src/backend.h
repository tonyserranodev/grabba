#pragma once
#include <QObject>
#include <QString>
#include <QStringList>

class Backend : public QObject {
    Q_OBJECT
public:
    enum Status { Empty, Resolving, Ready, Downloading, Done, Error };
    Q_ENUM(Status)
    explicit Backend(QObject *parent = nullptr) : QObject(parent) {}
    Status status() const { return Empty; }

    static QString normalizeUrl(const QString &input);
    static QString sanitizeName(const QString &title);
    static bool targetExists(const QString &directory, const QString &name);
    static QStringList resolveArguments(const QString &url);
    static QStringList downloadArguments(const QString &url, const QString &name, const QString &cacheDir);
};

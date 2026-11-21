#pragma once
#include <QObject>

class Backend : public QObject {
    Q_OBJECT
public:
    enum Status { Empty, Resolving, Ready, Downloading, Done, Error };
    Q_ENUM(Status)
    explicit Backend(QObject *parent = nullptr) : QObject(parent) {}
    Status status() const { return Empty; }
};

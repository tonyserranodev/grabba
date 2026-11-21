#include <QtTest>
#include "backend.h"

class GrabbaTests : public QObject {
    Q_OBJECT
private slots:
    void backendConstructs()
    {
        Backend backend;
        QVERIFY(backend.status() == Backend::Empty);
    }
};

QTEST_MAIN(GrabbaTests)
#include "grabba_tests.moc"

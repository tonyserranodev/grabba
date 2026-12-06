#include "settings.h"

#include <QSettings>

namespace {
constexpr QSettings::Format kFormat = QSettings::IniFormat;
constexpr QSettings::Scope kScope = QSettings::UserScope;
} // namespace

QString Settings::destination()
{
    QSettings settings(kFormat, kScope, QStringLiteral("grabba"), QStringLiteral("grabba"));
    return settings.value(QStringLiteral("destination")).toString();
}

void Settings::setDestination(const QString &path)
{
    QSettings settings(kFormat, kScope, QStringLiteral("grabba"), QStringLiteral("grabba"));
    settings.setValue(QStringLiteral("destination"), path);
}

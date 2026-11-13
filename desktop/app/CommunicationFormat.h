#pragma once
#include <QByteArray>
#include <QString>
namespace linkdeck {
QString normalizedPhoneNumber(const QString &input);
QByteArray smsBMessage(const QString &number, const QString &text);
}

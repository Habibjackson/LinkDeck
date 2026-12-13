#include "NetworkValidation.h"

#include <QBuffer>
#include <QImage>
#include <QImageReader>
#include <QSize>
#include <QUuid>

namespace linkdeck::validation {

bool isBoundedImage(const QByteArray &bytes, const char *format, qsizetype maxBytes,
    int maxWidth, int maxHeight)
{
    if (bytes.isEmpty() || bytes.size() > maxBytes)
        return false;
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, format);
    const QSize size = reader.size();
    return size.width() > 0 && size.height() > 0 && size.width() <= maxWidth
        && size.height() <= maxHeight && !reader.read().isNull();
}

bool isCanonicalUuid(const QString &text)
{
    return QUuid::fromString(text).toString(QUuid::WithoutBraces) == text;
}

} // namespace linkdeck::validation

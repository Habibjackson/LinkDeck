#pragma once

#include <QByteArray>
#include <QString>

namespace linkdeck::validation {

// True when the bytes decode completely as an image of the given format and
// stay within the byte and pixel limits. Empty input is never valid.
bool isBoundedImage(const QByteArray &bytes, const char *format, qsizetype maxBytes,
    int maxWidth, int maxHeight);

// True for a UUID written in canonical hyphenated form without braces.
bool isCanonicalUuid(const QString &text);

} // namespace linkdeck::validation

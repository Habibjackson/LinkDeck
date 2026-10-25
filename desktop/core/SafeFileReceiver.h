#pragma once

#include <QCryptographicHash>
#include <QFile>
#include <QString>
#include <optional>

namespace linkdeck {

struct FileOffer {
    QString id;
    QString fileName;
    qint64 size = -1;
    QString sha256;
    QString senderIdentity;
    QString purpose = QStringLiteral("file");
    QString captureDate;
    QString assetId;
};

class SafeFileReceiver final {
public:
    enum class Error {
        None,
        InvalidOffer,
        IoFailure,
        WrongOffset,
        TooLarge,
        HashMismatch,
        Conflict,
    };

    SafeFileReceiver();
    ~SafeFileReceiver();

    static bool validOffer(const FileOffer &offer);

    // Call only after the user has approved the incoming offer and destination.
    bool accept(const FileOffer &offer, const QString &destinationDirectory);
    bool append(qint64 offset, const QByteArray &chunk);
    std::optional<QString> finish();
    void cancel();

    qint64 confirmedBytes() const;
    Error error() const;
    QString errorDetail() const;

private:
    static QString availableName(const QString &directory, const QString &fileName, int index);
    void fail(Error error, const QString &detail);

    FileOffer m_offer;
    QString m_destinationDirectory;
    QString m_partialPath;
    QFile m_partial;
    QCryptographicHash m_hash;
    qint64 m_confirmedBytes = 0;
    Error m_error = Error::None;
    QString m_errorDetail;
    bool m_active = false;
};

} // namespace linkdeck

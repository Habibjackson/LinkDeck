#include "SafeFileReceiver.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUuid>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace linkdeck {
namespace {
constexpr qsizetype MaxChunkSize = 1024 * 1024;
}

SafeFileReceiver::SafeFileReceiver() : m_hash(QCryptographicHash::Sha256) {}
SafeFileReceiver::~SafeFileReceiver() { m_partial.close(); }

bool SafeFileReceiver::validOffer(const FileOffer &offer)
{
    if (QUuid::fromString(offer.id).toString(QUuid::WithoutBraces) != offer.id || offer.size < 0
        || (!offer.senderIdentity.isEmpty()
            && QUuid::fromString(offer.senderIdentity).toString(QUuid::WithoutBraces)
                != offer.senderIdentity)
        || (offer.purpose != QLatin1String("file")
            && offer.purpose != QLatin1String("photo")
            && offer.purpose != QLatin1String("preview"))
        || offer.fileName.isEmpty() || offer.fileName == QLatin1String(".")
        || offer.fileName == QLatin1String("..") || offer.fileName.contains(QLatin1Char('/'))
        || offer.fileName.contains(QLatin1Char('\\'))
        || offer.fileName.toUtf8().size() > 240)
        return false;
    for (const QChar character : offer.fileName) {
        if (character.isNull() || character.isPrint() == false)
            return false;
    }
    static const QRegularExpression shaPattern(QStringLiteral("^[0-9a-f]{64}$"));
    return shaPattern.match(offer.sha256).hasMatch();
}

void SafeFileReceiver::fail(Error error, const QString &detail)
{
    m_error = error;
    m_errorDetail = detail;
}

bool SafeFileReceiver::accept(const FileOffer &offer, const QString &destinationDirectory)
{
    if (m_active || !validOffer(offer)) {
        fail(Error::InvalidOffer, QStringLiteral("Invalid or already active file offer"));
        return false;
    }
    const QFileInfo directoryInfo(destinationDirectory);
    if (!directoryInfo.exists() || !directoryInfo.isDir() || !directoryInfo.isWritable()) {
        fail(Error::IoFailure, QStringLiteral("Destination directory is unavailable"));
        return false;
    }
    m_offer = offer;
    m_hash.reset();
    m_confirmedBytes = 0;
    m_destinationDirectory = directoryInfo.canonicalFilePath();
    const QByteArray offerIdentity = offer.fileName.toUtf8() + '\0'
        + QByteArray::number(offer.size) + '\0' + offer.sha256.toLatin1()
        + '\0' + offer.senderIdentity.toUtf8() + '\0'
        + offer.purpose.toUtf8() + '\0' + offer.captureDate.toUtf8();
    const QByteArray offerTag = QCryptographicHash::hash(offerIdentity,
        QCryptographicHash::Sha256).toHex().left(32);
    m_partialPath = QDir(m_destinationDirectory).filePath(
        QStringLiteral(".linkdeck-%1-%2.part").arg(offer.id, QString::fromLatin1(offerTag)));
    m_partial.setFileName(m_partialPath);

    const QByteArray pathBytes = QFile::encodeName(m_partialPath);
    int descriptor = ::open(pathBytes.constData(), O_RDWR | O_CLOEXEC | O_NOFOLLOW);
    if (descriptor >= 0) {
        struct stat status {};
        if (::fstat(descriptor, &status) != 0 || !S_ISREG(status.st_mode)
            || status.st_uid != ::geteuid() || status.st_nlink != 1
            || (status.st_mode & 077) != 0 || status.st_size > offer.size) {
            ::close(descriptor);
            fail(Error::InvalidOffer, QStringLiteral("Unsafe or oversized partial file"));
            return false;
        }
        if (!m_partial.open(descriptor, QIODevice::ReadWrite, QFileDevice::AutoCloseHandle)) {
            ::close(descriptor);
            fail(Error::IoFailure, m_partial.errorString());
            return false;
        }
        QByteArray buffer(1024 * 1024, Qt::Uninitialized);
        while (true) {
            const qint64 count = m_partial.read(buffer.data(), buffer.size());
            if (count < 0) {
                m_partial.close();
                fail(Error::IoFailure, QStringLiteral("Cannot read partial file"));
                return false;
            }
            if (count == 0)
                break;
            m_hash.addData(QByteArrayView(buffer.constData(), count));
            m_confirmedBytes += count;
        }
        if (!m_partial.seek(m_confirmedBytes)) {
            m_partial.close();
            fail(Error::IoFailure, QStringLiteral("Cannot seek partial file"));
            return false;
        }
    } else if (errno == ENOENT) {
        descriptor = ::open(pathBytes.constData(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC
            | O_NOFOLLOW, 0600);
        if (descriptor < 0) {
            fail(Error::IoFailure, QString::fromLocal8Bit(std::strerror(errno)));
            return false;
        }
        if (!m_partial.open(descriptor, QIODevice::ReadWrite, QFileDevice::AutoCloseHandle)) {
            ::close(descriptor);
            QFile::remove(m_partialPath);
            fail(Error::IoFailure, m_partial.errorString());
            return false;
        }
    } else {
        fail(Error::IoFailure, QString::fromLocal8Bit(std::strerror(errno)));
        return false;
    }
    m_error = Error::None;
    m_errorDetail.clear();
    m_active = true;
    return true;
}

bool SafeFileReceiver::append(qint64 offset, const QByteArray &chunk)
{
    if (!m_active || offset != m_confirmedBytes) {
        fail(Error::WrongOffset, QStringLiteral("Chunk offset does not match the verified prefix"));
        return false;
    }
    if (chunk.isEmpty() || chunk.size() > MaxChunkSize
        || chunk.size() > m_offer.size - m_confirmedBytes) {
        fail(Error::TooLarge, QStringLiteral("Chunk exceeds the declared transfer size"));
        return false;
    }
    if (m_partial.write(chunk) != chunk.size()) {
        fail(Error::IoFailure, m_partial.errorString());
        return false;
    }
    m_hash.addData(chunk);
    m_confirmedBytes += chunk.size();
    return true;
}

QString SafeFileReceiver::availableName(const QString &directory, const QString &fileName, int index)
{
    const QFileInfo nameInfo(fileName);
    QString candidate = fileName;
    if (index > 0) {
        const QString stem = nameInfo.completeBaseName();
        const QString suffix = nameInfo.completeSuffix();
        candidate = QStringLiteral("%1 (%2)").arg(stem).arg(index);
        if (!suffix.isEmpty())
            candidate += QLatin1Char('.') + suffix;
    }
    return QDir(directory).filePath(candidate);
}

std::optional<QString> SafeFileReceiver::finish()
{
    if (!m_active || m_confirmedBytes != m_offer.size) {
        fail(Error::WrongOffset, QStringLiteral("Transfer is incomplete"));
        return std::nullopt;
    }
    if (QString::fromLatin1(m_hash.result().toHex()) != m_offer.sha256) {
        fail(Error::HashMismatch, QStringLiteral("File integrity check failed"));
        m_partial.close();
        QFile::remove(m_partialPath);
        m_active = false;
        return std::nullopt;
    }
    if (!m_partial.flush() || ::fsync(m_partial.handle()) != 0) {
        fail(Error::IoFailure, QStringLiteral("Cannot flush completed file"));
        return std::nullopt;
    }
    m_partial.close();

    for (int index = 0; index < 1000; ++index) {
        const QString destination = availableName(m_destinationDirectory, m_offer.fileName, index);
        const QByteArray sourceBytes = QFile::encodeName(m_partialPath);
        const QByteArray destinationBytes = QFile::encodeName(destination);
        const int result = int(::syscall(SYS_renameat2, AT_FDCWD, sourceBytes.constData(),
            AT_FDCWD, destinationBytes.constData(), RENAME_NOREPLACE));
        if (result == 0) {
            m_active = false;
            return destination;
        }
        if (errno != EEXIST) {
            fail(Error::IoFailure, QString::fromLocal8Bit(std::strerror(errno)));
            m_active = false;
            return std::nullopt;
        }
    }
    fail(Error::Conflict, QStringLiteral("Too many files have the same name"));
    m_active = false;
    return std::nullopt;
}

void SafeFileReceiver::cancel()
{
    m_partial.close();
    if (!m_partialPath.isEmpty())
        QFile::remove(m_partialPath);
    m_active = false;
}

qint64 SafeFileReceiver::confirmedBytes() const { return m_confirmedBytes; }
SafeFileReceiver::Error SafeFileReceiver::error() const { return m_error; }
QString SafeFileReceiver::errorDetail() const { return m_errorDetail; }

} // namespace linkdeck

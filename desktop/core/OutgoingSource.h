#pragma once

#include <QFile>
#include <QFileInfo>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace linkdeck {

// Opens the queued file without following a final symlink and confirms the
// descriptor still refers to the file that was queued. Returns -1 otherwise.
inline int openUnchangedSource(const QString &path, qint64 size, qint64 modifiedMs)
{
    const QByteArray sourcePath = QFile::encodeName(path);
    const int descriptor = ::open(sourcePath.constData(),
        O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (descriptor < 0)
        return -1;
    struct stat openedInfo {};
    const QString openedPath
        = QFileInfo(QStringLiteral("/proc/self/fd/%1").arg(descriptor)).symLinkTarget();
    const bool unchanged = ::fstat(descriptor, &openedInfo) == 0
        && S_ISREG(openedInfo.st_mode) && openedInfo.st_size == size
        && qint64(openedInfo.st_mtim.tv_sec) * 1000
            + openedInfo.st_mtim.tv_nsec / 1000000 == modifiedMs
        && openedPath == path;
    if (!unchanged) {
        ::close(descriptor);
        return -1;
    }
    return descriptor;
}

} // namespace linkdeck

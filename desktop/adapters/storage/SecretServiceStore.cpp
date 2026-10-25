#include "SecretServiceStore.h"

#include <qt6keychain/keychain.h>

#include <QEventLoop>
#include <QTimer>

namespace linkdeck {
namespace {
const QString ServiceName = QStringLiteral("org.linkdeck.LinkDeck");

SecretError mapError(QKeychain::Error error)
{
    switch (error) {
    case QKeychain::NoError: return SecretError::None;
    case QKeychain::EntryNotFound: return SecretError::NotFound;
    case QKeychain::AccessDeniedByUser:
    case QKeychain::AccessDenied: return SecretError::Denied;
    case QKeychain::NoBackendAvailable: return SecretError::Unavailable;
    default: return SecretError::Other;
    }
}

SecretError runJob(QKeychain::Job &job)
{
    job.setAutoDelete(false);
    job.setInsecureFallback(false);
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    bool finished = false;
    QObject::connect(&job, &QKeychain::Job::finished, &loop,
        [&finished, &loop]() { finished = true; loop.quit(); });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    job.start();
    timeout.start(10000);
    if (!finished)
        loop.exec();
    return finished ? mapError(job.error()) : SecretError::TimedOut;
}
} // namespace

SecretRead SecretServiceStore::read(const QString &key)
{
    if (!QKeychain::isAvailable())
        return {SecretError::Unavailable, {}};
    QKeychain::ReadPasswordJob job(ServiceName);
    job.setKey(key);
    const SecretError error = runJob(job);
    return {error, error == SecretError::None ? job.binaryData() : QByteArray()};
}

SecretError SecretServiceStore::write(const QString &key, const QByteArray &value)
{
    if (!QKeychain::isAvailable())
        return SecretError::Unavailable;
    QKeychain::WritePasswordJob job(ServiceName);
    job.setKey(key);
    job.setBinaryData(value);
    return runJob(job);
}

} // namespace linkdeck

#include "SafeFileReceiver.h"

#include <QCryptographicHash>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

using namespace linkdeck;

class FileReceiverTest : public QObject {
    Q_OBJECT

private slots:
    void validatesAndPublishes();
    void neverOverwrites();
    void rejectsTraversalAndCorruption();
    void resumesVerifiedPrefix();
    void rejectsSymlinkedPartial();
    void differentOfferCannotResume();
    void distinguishesMediaOfferFromFileOffer();
};

static FileOffer offerFor(const QString &name, const QByteArray &bytes)
{
    return {QUuid::createUuid().toString(QUuid::WithoutBraces), name, bytes.size(),
        QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())};
}

void FileReceiverTest::validatesAndPublishes()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray bytes("Verified phone data");
    SafeFileReceiver receiver;
    QVERIFY(receiver.accept(offerFor(QStringLiteral("photo.jpg"), bytes), directory.path()));
    QVERIFY(receiver.append(0, bytes.left(7)));
    QVERIFY(receiver.append(7, bytes.mid(7)));
    const std::optional<QString> destination = receiver.finish();
    QVERIFY(destination.has_value());
    QFile file(*destination);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), bytes);
}

void FileReceiverTest::neverOverwrites()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile existing(directory.filePath(QStringLiteral("same.txt")));
    QVERIFY(existing.open(QIODevice::WriteOnly));
    existing.write("original");
    existing.close();
    SafeFileReceiver receiver;
    const QByteArray bytes("new data");
    QVERIFY(receiver.accept(offerFor(QStringLiteral("same.txt"), bytes), directory.path()));
    QVERIFY(receiver.append(0, bytes));
    const auto destination = receiver.finish();
    QVERIFY(destination.has_value());
    QVERIFY(destination->endsWith(QStringLiteral("same (1).txt")));
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), QByteArray("original"));
}

void FileReceiverTest::rejectsTraversalAndCorruption()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray bytes("data");
    SafeFileReceiver receiver;
    QVERIFY(!receiver.accept(offerFor(QStringLiteral("../escape"), bytes), directory.path()));
    SafeFileReceiver second;
    QVERIFY(second.accept(offerFor(QStringLiteral("safe.txt"), bytes), directory.path()));
    QVERIFY(second.append(0, QByteArray("evil")));
    QVERIFY(!second.finish().has_value());
    QCOMPARE(second.error(), SafeFileReceiver::Error::HashMismatch);
    QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("safe.txt"))));
}

void FileReceiverTest::resumesVerifiedPrefix()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray bytes("a transfer that resumes");
    const FileOffer offer = offerFor(QStringLiteral("resume.txt"), bytes);
    {
        SafeFileReceiver first;
        QVERIFY(first.accept(offer, directory.path()));
        QVERIFY(first.append(0, bytes.left(10)));
    }
    SafeFileReceiver resumed;
    QVERIFY(resumed.accept(offer, directory.path()));
    QCOMPARE(resumed.confirmedBytes(), 10);
    QVERIFY(resumed.append(10, bytes.mid(10)));
    const auto destination = resumed.finish();
    QVERIFY(destination.has_value());
    QFile file(*destination);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), bytes);
}

void FileReceiverTest::rejectsSymlinkedPartial()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray bytes("safe bytes");
    const FileOffer offer = offerFor(QStringLiteral("file.txt"), bytes);
    QString partialPath;
    {
        SafeFileReceiver first;
        QVERIFY(first.accept(offer, directory.path()));
        const QStringList entries = QDir(directory.path()).entryList(QDir::Files | QDir::Hidden
            | QDir::NoDotAndDotDot);
        QCOMPARE(entries.size(), 1);
        partialPath = directory.filePath(entries.first());
    }
    QFile::remove(partialPath);
    QFile target(directory.filePath(QStringLiteral("target.txt")));
    QVERIFY(target.open(QIODevice::WriteOnly));
    target.write("untouched");
    target.close();
    QVERIFY(QFile::link(target.fileName(), partialPath));
    SafeFileReceiver second;
    QVERIFY(!second.accept(offer, directory.path()));
    QVERIFY(target.open(QIODevice::ReadOnly));
    QCOMPARE(target.readAll(), QByteArray("untouched"));
}

void FileReceiverTest::differentOfferCannotResume()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray bytes("original bytes");
    const FileOffer original = offerFor(QStringLiteral("file.txt"), bytes);
    {
        SafeFileReceiver first;
        QVERIFY(first.accept(original, directory.path()));
        QVERIFY(first.append(0, bytes.left(4)));
    }
    FileOffer changed = original;
    changed.fileName = QStringLiteral("other.txt");
    SafeFileReceiver second;
    QVERIFY(second.accept(changed, directory.path()));
    QCOMPARE(second.confirmedBytes(), 0);
}

void FileReceiverTest::distinguishesMediaOfferFromFileOffer()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray bytes("same bytes");
    FileOffer fileOffer = offerFor(QStringLiteral("item.jpg"), bytes);
    FileOffer mediaOffer = fileOffer;
    mediaOffer.purpose = QStringLiteral("photo");
    mediaOffer.captureDate = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
    QVERIFY(SafeFileReceiver::validOffer(mediaOffer));
    FileOffer invalid = mediaOffer;
    invalid.purpose = QStringLiteral("executable");
    QVERIFY(!SafeFileReceiver::validOffer(invalid));
    {
        SafeFileReceiver partial;
        QVERIFY(partial.accept(fileOffer, directory.path()));
        QVERIFY(partial.append(0, bytes.left(4)));
    }
    SafeFileReceiver media;
    QVERIFY(media.accept(mediaOffer, directory.path()));
    QCOMPARE(media.confirmedBytes(), 0);
}

QTEST_MAIN(FileReceiverTest)
#include "test_file_receiver.moc"

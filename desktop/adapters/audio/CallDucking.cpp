#include "CallDucking.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <cmath>

namespace linkdeck {
namespace {
struct Stream {
    int id;
    double volume;
    bool eligible;
};
struct Level {
    double original;
    double lowered;
    bool overridden = false;
};

bool execute(const QString &tool, const QStringList &arguments, QByteArray *output = nullptr)
{
    if (tool.isEmpty()) return false;
    QProcess process;
    process.setStandardErrorFile(QProcess::nullDevice());
    if (!output) process.setStandardOutputFile(QProcess::nullDevice());
    process.start(tool, arguments);
    if (!process.waitForFinished(800)) {
        process.kill();
        process.waitForFinished(200);
        return false;
    }
    if (output) *output = process.readAllStandardOutput();
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

bool snapshot(const QString &dump, QHash<qint64, Stream> &streams)
{
    QByteArray data;
    if (!execute(dump, {}, &data)) return false;
    const auto graph = QJsonDocument::fromJson(data);
    if (!graph.isArray()) return false;
    for (const auto value : graph.array()) {
        const auto node = value.toObject();
        const auto info = node.value("info").toObject();
        const auto props = info.value("props").toObject();
        // Never change hardware sinks, capture nodes, calls or assistive audio.
        if (props.value("media.class") != "Stream/Output/Audio") continue;
        const auto serial = props.value("object.serial").toInteger(-1);
        const int id = node.value("id").toInt(-1);
        const auto role = props.value("media.role").toString().toLower();
        const auto params = info.value("params").toObject().value("Props").toArray().first().toObject();
        const auto volume = params.value("volume").toDouble(-1);
        if (serial < 0 || id < 0 || volume < 0 || volume > 10) continue;
        const bool eligible = info.value("state") == "running" && !params.value("mute").toBool()
            && !props.value("node.name").toString().contains("linkdeck-call-")
            && role != "communication" && role != "phone" && role != "accessibility"
            && role != "alarm" && role != "production";
        streams.insert(serial, {id, volume, eligible});
    }
    return true;
}

// The stream's scalar multiplies the channel levels. Preserve the user's
// per-channel mix, mute state and system output volume.
bool setLevel(const QString &cli, int id, double volume)
{
    return execute(cli, {"set-param", QString::number(id), "Props",
        QStringLiteral("{ volume: %1 }").arg(volume, 0, 'f', 8)});
}
}

CallDucking::~CallDucking()
{
    {
        QMutexLocker guard(&m_lock);
        m_exit = true;
        m_active = false;
        m_changed.wakeOne();
    }
    wait();
}

void CallDucking::setActive(bool active)
{
    QMutexLocker guard(&m_lock);
    if (active == m_active) return;
    m_active = active;
    if (active && !isRunning()) start();
    m_changed.wakeOne();
}

void CallDucking::run()
{
    const auto dump = QStandardPaths::findExecutable("pw-dump");
    const auto cli = QStandardPaths::findExecutable("pw-cli");
    if (dump.isEmpty() || cli.isEmpty()) return;
    QHash<qint64, Level> saved;
    int retries = 0;
    for (;;) {
        QMutexLocker guard(&m_lock);
        while (!m_active && saved.isEmpty() && !m_exit) m_changed.wait(&m_lock);
        if (m_exit && saved.isEmpty()) return;
        const bool active = m_active;
        guard.unlock();
        QHash<qint64, Stream> streams;
        if (snapshot(dump, streams)) {
            // PipeWire can recycle a numeric node ID. Restore only the same serial.
            saved.removeIf([&](const auto &entry) { return !streams.contains(entry.key()); });
            for (auto it = streams.cbegin(); it != streams.cend(); ++it) {
                guard.relock();
                const bool switched = m_active != active;
                guard.unlock();
                if (switched) break;
                auto previous = saved.find(it.key());
                if (previous != saved.end()) {
                    if (std::abs(previous->lowered - it->volume) > 0.00001)
                        previous->overridden = true;
                    if (!active || !it->eligible) {
                        if (previous->overridden || setLevel(cli, it->id, previous->original))
                            saved.erase(previous);
                    }
                } else if (active && it->eligible && it->volume > 0) {
                    const double lowered = it->volume * 0.25;
                    if (setLevel(cli, it->id, lowered))
                        saved.insert(it.key(), {it->volume, lowered});
                }
            }
        }
        guard.relock();
        if (m_active != active) continue;
        if (active) retries = 0;
        else if (saved.isEmpty() || ++retries >= 3) {
            saved.clear();
            continue;
        }
        m_changed.wait(&m_lock, active ? 1000 : 150);
    }
}
}

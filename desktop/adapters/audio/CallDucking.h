#pragma once
#include <QMutex>
#include <QThread>
#include <QWaitCondition>

namespace linkdeck {

// Run PipeWire tools off the UI thread and serialize changes across route switches.
class CallDucking final : private QThread {
public:
    ~CallDucking() override;
    void setActive(bool active);

private:
    void run() override;
    QMutex m_lock;
    QWaitCondition m_changed;
    bool m_active = false;
    bool m_exit = false;
};
}

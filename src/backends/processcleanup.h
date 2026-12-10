#pragma once

#include <QProcess>

namespace MeoProcessCleanup {

inline void stopForDestruction(QProcess *process, int terminateTimeoutMs = 1000, int killTimeoutMs = 500)
{
    if (!process)
        return;
    process->disconnect();
    if (process->state() != QProcess::NotRunning) {
        process->terminate();
        if (!process->waitForFinished(terminateTimeoutMs)) {
            process->kill();
            process->waitForFinished(killTimeoutMs);
        }
    }
}

inline void stopForDestruction(QProcess &process, int terminateTimeoutMs = 1000, int killTimeoutMs = 500)
{
    stopForDestruction(&process, terminateTimeoutMs, killTimeoutMs);
}

} // namespace MeoProcessCleanup

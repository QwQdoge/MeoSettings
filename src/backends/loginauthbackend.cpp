#include "loginauthbackend.h"

#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>

#include <utility>

namespace {
constexpr auto kFaillockConfPath = "/etc/security/faillock.conf";
}

LoginAuthBackend::LoginAuthBackend(QObject *parent)
    : QObject(parent)
{
    refresh();
}

QString LoginAuthBackend::provider() const { return m_provider; }

QString LoginAuthBackend::providerLabel() const
{
    if (m_provider == QLatin1String("plasma-login-manager")) {
        return tr("Plasma Login Manager");
    }
    if (m_provider == QLatin1String("sddm")) {
        return tr("SDDM compatibility adapter");
    }
    return tr("No supported login manager detected");
}

bool LoginAuthBackend::passwordFallbackAvailable() const { return !m_provider.isEmpty(); }

bool LoginAuthBackend::loginFingerprintSupported() const
{
    // Login PAM policy is deliberately not guessed from a device or a package.
    // The transaction service publishes it only after it has validated a
    // password-preserving PAM configuration.
    return false;
}

bool LoginAuthBackend::faillockAvailable() const { return m_faillockAvailable; }
int LoginAuthBackend::faillockDeny() const { return m_faillockDeny; }
int LoginAuthBackend::faillockUnlockTime() const { return m_faillockUnlockTime; }
int LoginAuthBackend::faillockFailInterval() const { return m_faillockFailInterval; }
int LoginAuthBackend::faillockCurrentFailures() const { return m_faillockCurrentFailures; }
bool LoginAuthBackend::faillockBusy() const { return m_faillockBusy; }
QString LoginAuthBackend::faillockError() const { return m_faillockError; }

void LoginAuthBackend::readFaillockState()
{
    const bool hasConf = QFileInfo::exists(QString::fromLatin1(kFaillockConfPath));
    const QString faillockBin = QStandardPaths::findExecutable(QStringLiteral("faillock"));
    m_faillockAvailable = hasConf || !faillockBin.isEmpty();

    // Arch Linux pam_faillock defaults when keys are commented out.
    int deny = 3;
    int unlockTime = 600;
    int failInterval = 900;

    if (hasConf) {
        QFile file(QString::fromLatin1(kFaillockConfPath));
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QTextStream in(&file);
            static const QRegularExpression kvRe(QStringLiteral(R"(^\s*([a-z_]+)\s*=\s*(\d+)\s*$)"));
            while (!in.atEnd()) {
                const QString line = in.readLine().trimmed();
                if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
                    continue;
                }
                const auto match = kvRe.match(line);
                if (!match.hasMatch()) {
                    continue;
                }
                const QString key = match.captured(1);
                bool ok = false;
                const int val = match.captured(2).toInt(&ok);
                if (!ok) {
                    continue;
                }
                if (key == QLatin1String("deny")) {
                    deny = val;
                } else if (key == QLatin1String("unlock_time")) {
                    unlockTime = val;
                } else if (key == QLatin1String("fail_interval")) {
                    failInterval = val;
                }
            }
        }
    }

    int failures = 0;
    const QString user = qEnvironmentVariable("USER");
    if (!faillockBin.isEmpty() && !user.isEmpty()) {
        QProcess proc;
        proc.start(faillockBin, {QStringLiteral("--user"), user});
        if (proc.waitForFinished(2000) && proc.exitCode() == 0) {
            const QString out = QString::fromUtf8(proc.readAllStandardOutput());
            const QStringList lines = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            for (const QString &line : lines) {
                if (line.contains(QLatin1String(" V")) || line.trimmed().endsWith(QLatin1Char('V'))) {
                    ++failures;
                }
            }
        }
    }

    m_faillockDeny = deny;
    m_faillockUnlockTime = unlockTime;
    m_faillockFailInterval = failInterval;
    m_faillockCurrentFailures = failures;
}

void LoginAuthBackend::refresh()
{
    QString next;
    if (QFileInfo::exists(QStringLiteral("/usr/bin/plasmalogin"))
        && QFileInfo::exists(QStringLiteral("/usr/lib/systemd/system/plasmalogin.service"))) {
        next = QStringLiteral("plasma-login-manager");
    } else if (QFileInfo::exists(QStringLiteral("/usr/bin/sddm"))
               && QFileInfo::exists(QStringLiteral("/usr/lib/systemd/system/sddm.service"))) {
        next = QStringLiteral("sddm");
    }
    m_provider = std::move(next);
    readFaillockState();
    Q_EMIT changed();
}

void LoginAuthBackend::applyFaillockPolicy(int deny, int unlockTimeSeconds, int failIntervalSeconds)
{
    if (m_faillockBusy) {
        return;
    }
    if (deny < 0 || deny > 20 || unlockTimeSeconds < 0 || unlockTimeSeconds > 86400
        || failIntervalSeconds < 60 || failIntervalSeconds > 86400) {
        m_faillockError = tr("Password limit values are out of range.");
        Q_EMIT changed();
        return;
    }
    const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    if (pkexec.isEmpty()) {
        m_faillockError = tr("Polkit (pkexec) is not available to update /etc/security/faillock.conf.");
        Q_EMIT changed();
        return;
    }

    m_faillockBusy = true;
    m_faillockError.clear();
    Q_EMIT changed();

    const QString script = QStringLiteral(
        "set -e; "
        "conf='/etc/security/faillock.conf'; "
        "tmp=\"$(mktemp)\"; "
        "if [ -f \"$conf\" ]; then "
        "  grep -Ev '^[[:space:]]*(deny|unlock_time|fail_interval)[[:space:]]*=' \"$conf\" > \"$tmp\" || true; "
        "fi; "
        "printf '\\n# Managed by Meo Settings\\ndeny = %1\\nunlock_time = %2\\nfail_interval = %3\\n' >> \"$tmp\"; "
        "install -m 0644 \"$tmp\" \"$conf\"; "
        "rm -f \"$tmp\""
    ).arg(deny).arg(unlockTimeSeconds).arg(failIntervalSeconds);

    auto *proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, proc](int exitCode, QProcess::ExitStatus exitStatus) {
        m_faillockBusy = false;
        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
            m_faillockError = err.isEmpty()
                ? tr("Failed to update /etc/security/faillock.conf (authorization cancelled or denied).")
                : err;
        }
        proc->deleteLater();
        readFaillockState();
        Q_EMIT changed();
    });
    proc->start(pkexec, {QStringLiteral("/bin/sh"), QStringLiteral("-c"), script});
}

void LoginAuthBackend::resetCurrentUserFaillock()
{
    if (m_faillockBusy) {
        return;
    }
    const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    const QString faillockBin = QStandardPaths::findExecutable(QStringLiteral("faillock"));
    const QString user = qEnvironmentVariable("USER");
    if (pkexec.isEmpty() || faillockBin.isEmpty() || user.isEmpty()) {
        m_faillockError = tr("Unable to run faillock reset on this system.");
        Q_EMIT changed();
        return;
    }

    m_faillockBusy = true;
    m_faillockError.clear();
    Q_EMIT changed();

    auto *proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, proc](int exitCode, QProcess::ExitStatus exitStatus) {
        m_faillockBusy = false;
        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
            m_faillockError = err.isEmpty()
                ? tr("Failed to reset faillock counter.")
                : err;
        }
        proc->deleteLater();
        readFaillockState();
        Q_EMIT changed();
    });
    proc->start(pkexec, {faillockBin, QStringLiteral("--user"), user, QStringLiteral("--reset")});
}

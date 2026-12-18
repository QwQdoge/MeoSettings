#include "appearancebackend.h"
#include "processcleanup.h"
#include <KConfigGroup>
#include <KSharedConfig>
#include <QStandardPaths>
#include <QFileInfo>
#include <QFile>
#include <QDir>
#include <QTime>
#include <csignal>
#include <unistd.h>

AppearanceBackend::AppearanceBackend(QObject *parent) : BackendBase(parent)
{
    m_process.setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
    m_timeout.setSingleShot(true); m_timeout.setInterval(60000);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        if (m_process.processId() > 0) ::kill(-pid_t(m_process.processId()), SIGKILL);
        m_process.kill(); setError(tr("The appearance tool timed out. Some layers may have changed; use Restore previous appearance if available."));
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) { m_timeout.stop(); setBusy(false); setError(m_process.errorString()); }
    });
    connect(&m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, [this](int code, QProcess::ExitStatus result) {
        m_timeout.stop(); setBusy(false);
        if (code || result != QProcess::NormalExit) {
            if (error().isEmpty()) setError(tr("Appearance was only partially applied: %1. Restore the previous appearance before retrying.")
                .arg(QString::fromUtf8(m_process.readAllStandardError()).trimmed().left(2048)));
        } else {
            m_status = m_liveModeSwitch
                ? tr("Appearance updated.")
                : tr("Appearance saved. Sign out and back in to reload every desktop component.");
        }
        refresh();
    });
    refresh();
}

bool AppearanceBackend::hasComponent(const QString &path) const
{
    return !QStandardPaths::locate(QStandardPaths::GenericDataLocation, path).isEmpty();
}
void AppearanceBackend::refresh()
{
    auto config = KSharedConfig::openConfig(QStringLiteral("meo-desktoprc"));
    config->reparseConfiguration();
    const KConfigGroup themeGroup(config, QStringLiteral("Theme"));
    m_autoMode = themeGroup.readEntry("AutoSwitch", false);
    const QString schedule = themeGroup.readEntry("AutoSchedule", QStringLiteral("sunset"));
    m_autoSchedule = (schedule == QStringLiteral("custom")) ? schedule : QStringLiteral("sunset");
    const QString darkStart = themeGroup.readEntry("DarkStart", QStringLiteral("19:00"));
    m_darkStartTime = QTime::fromString(darkStart, QStringLiteral("HH:mm")).isValid()
        ? darkStart : QStringLiteral("19:00");
    const QString lightStart = themeGroup.readEntry("LightStart", QStringLiteral("07:00"));
    m_lightStartTime = QTime::fromString(lightStart, QStringLiteral("HH:mm")).isValid()
        ? lightStart : QStringLiteral("07:00");

    setAvailable(QFileInfo(QStringLiteral("/usr/bin/meo-desktop-apply")).isExecutable()
        && QFileInfo(QStringLiteral("/usr/bin/meo-theme-mode")).isExecutable()
        && hasComponent(QStringLiteral("plasma/look-and-feel/org.meo.desktop/contents/defaults")));
    Q_EMIT changed();
}
bool AppearanceBackend::recoveryAvailable() const
{
    const QString state = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/meo-desktop");
    QFile marker(state + QStringLiteral("/last-backup"));
    if (!marker.open(QIODevice::ReadOnly)) return false;
    const QString path = QString::fromUtf8(marker.read(4096)).trimmed();
    return path.startsWith(state + QStringLiteral("/backups/")) && path.endsWith(QStringLiteral("-theme-apply"))
        && !QFileInfo(path).isSymLink() && QFileInfo(path + QStringLiteral("/appearance-manifest")).isFile();
}
void AppearanceBackend::run(const QString &tool, const QStringList &arguments)
{
    if (busy()) return;
    clearError(); m_status.clear(); Q_EMIT changed(); setBusy(true);
    m_liveModeSwitch = (tool == QStringLiteral("/usr/bin/meo-theme-mode"));
    m_process.start(tool, arguments); m_timeout.start();
}
void AppearanceBackend::applyPreset()
{
    if (!available()) { setError(tr("Install the Meo desktop preset and its application tools first.")); return; }
    // The installed Meo owner makes the recovery snapshot, applies Look-and-Feel
    // and KWin defaults, without resetting panels or enabling input frameworks.
    run(QStringLiteral("/usr/bin/meo-desktop-apply"), {QStringLiteral("--appearance-only"), QStringLiteral("--quiet")});
}
void AppearanceBackend::applyMode(const QString &mode)
{
    if (!QStringList{QStringLiteral("light"), QStringLiteral("dark")}.contains(mode)) { setError(tr("Choose light or dark appearance.")); return; }
    const QString suffix = mode == QStringLiteral("dark") ? QStringLiteral("Dark") : QStringLiteral("Light");
    if (!available() || !hasComponent(QStringLiteral("color-schemes/Meo") + suffix + QStringLiteral(".colors"))
        || !hasComponent(QStringLiteral("plasma/desktoptheme/Meo") + suffix + QStringLiteral("/metadata.json"))
        || !hasComponent(mode == QStringLiteral("dark") ? QStringLiteral("icons/MeoSymbolsDark/index.theme") : QStringLiteral("icons/MeoSymbols/index.theme"))) {
        setError(tr("The matching Meo color, desktop or icon variant is not installed.")); return;
    }
    auto config = KSharedConfig::openConfig(QStringLiteral("meo-desktoprc"));
    config->group(QStringLiteral("Theme")).writeEntry("AutoSwitch", false, KConfig::Notify);
    config->sync();
    run(QStringLiteral("/usr/bin/meo-theme-mode"), {mode});
}
void AppearanceBackend::setAutoTheme(bool enabled, const QString &schedule,
                                     const QString &darkStart, const QString &lightStart)
{
    const QString normalizedSchedule = (schedule == QStringLiteral("custom"))
        ? QStringLiteral("custom") : QStringLiteral("sunset");
    const QString effectiveDark = darkStart.trimmed().isEmpty() ? m_darkStartTime : darkStart.trimmed();
    const QString effectiveLight = lightStart.trimmed().isEmpty() ? m_lightStartTime : lightStart.trimmed();
    if (!QTime::fromString(effectiveDark, QStringLiteral("HH:mm")).isValid()
        || !QTime::fromString(effectiveLight, QStringLiteral("HH:mm")).isValid()) {
        setError(tr("Enter valid 24-hour times such as 19:00 and 07:00."));
        return;
    }

    clearError();
    auto config = KSharedConfig::openConfig(QStringLiteral("meo-desktoprc"));
    KConfigGroup group = config->group(QStringLiteral("Theme"));
    group.writeEntry("AutoSwitch", enabled, KConfig::Notify);
    group.writeEntry("AutoSchedule", normalizedSchedule, KConfig::Notify);
    group.writeEntry("DarkStart", effectiveDark, KConfig::Notify);
    group.writeEntry("LightStart", effectiveLight, KConfig::Notify);
    if (!config->sync()) {
        setError(tr("Could not save automatic appearance schedule."));
        return;
    }

    if (enabled && !QStandardPaths::findExecutable(QStringLiteral("systemctl")).isEmpty()) {
        QProcess::startDetached(QStringLiteral("systemctl"),
                                {QStringLiteral("--user"), QStringLiteral("enable"),
                                 QStringLiteral("--now"), QStringLiteral("meo-theme-auto.timer")});
    }

    refresh();
    if (enabled && available()) {
        run(QStringLiteral("/usr/bin/meo-theme-mode"), {QStringLiteral("--auto")});
    } else if (!enabled) {
        m_status = tr("Automatic light and dark switching turned off.");
        Q_EMIT changed();
    }
}
void AppearanceBackend::restore()
{
    if (!recoveryAvailable()) { setError(tr("No Meo appearance snapshot is available.")); return; }
    run(QStringLiteral("/usr/bin/meo-desktop-apply"), {QStringLiteral("--restore-latest"), QStringLiteral("--quiet")});
}

AppearanceBackend::~AppearanceBackend()
{
    m_timeout.stop();
    MeoProcessCleanup::stopForDestruction(m_process);
}

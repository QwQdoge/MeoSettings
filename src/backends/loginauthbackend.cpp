#include "loginauthbackend.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>
#include <QUrl>

#include <utility>

namespace {
constexpr auto kFaillockConfPath = "/etc/security/faillock.conf";
constexpr auto kPlasmaLoginConfPath = "/etc/plasmalogin.conf";

QString extractWallpaperImage(const QString &iniPath)
{
    QFile file(iniPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    QTextStream in(&file);
    bool inWallpaperGroup = false;
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            inWallpaperGroup = line.contains(QLatin1String("[Wallpaper][org.kde.image][General]"));
            continue;
        }
        if (inWallpaperGroup && line.startsWith(QLatin1String("Image="))) {
            QString val = line.mid(6).trimmed();
            if (val.startsWith(QLatin1String("file://"))) {
                val = QUrl(val).toLocalFile();
            }
            if (!val.isEmpty()) {
                return val;
            }
        }
    }
    return {};
}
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

QString LoginAuthBackend::loginWallpaper() const { return m_loginWallpaper; }
QString LoginAuthBackend::desktopWallpaper() const { return m_desktopWallpaper; }
bool LoginAuthBackend::loginAppearanceBusy() const { return m_loginAppearanceBusy; }
QString LoginAuthBackend::loginAppearanceError() const { return m_loginAppearanceError; }
QString LoginAuthBackend::loginAppearanceStatus() const { return m_loginAppearanceStatus; }

void LoginAuthBackend::readLoginWallpaperState()
{
    m_loginWallpaper = extractWallpaperImage(QString::fromLatin1(kPlasmaLoginConfPath));
    const QString desktopRc = QStandardPaths::locate(
        QStandardPaths::GenericConfigLocation,
        QStringLiteral("plasma-org.kde.plasma.desktop-appletsrc"));
    QString desktopWall = desktopRc.isEmpty() ? QString() : extractWallpaperImage(desktopRc);
    if (!desktopWall.isEmpty() && !QFileInfo::exists(desktopWall)) {
        const QString pkgPath = QStringLiteral("/usr/share/wallpapers/") + desktopWall;
        if (QFileInfo::exists(pkgPath)) {
            desktopWall = pkgPath;
        }
    }
    if (desktopWall.isEmpty() || !QFileInfo::exists(desktopWall)) {
        const QString meoDefault = QStringLiteral("/usr/share/wallpapers/MeoArch/meoarch_default.jpg");
        if (QFileInfo::exists(meoDefault)) {
            desktopWall = meoDefault;
        }
    }
    m_desktopWallpaper = desktopWall;
}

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
    readLoginWallpaperState();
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

void LoginAuthBackend::syncDesktopToLogin()
{
    readLoginWallpaperState();
    runLoginWallpaperSync(m_desktopWallpaper, false);
}

void LoginAuthBackend::setCustomLoginWallpaper(const QUrl &imageUrl)
{
    const QString localPath = imageUrl.isLocalFile() ? imageUrl.toLocalFile() : imageUrl.toString();
    if (localPath.isEmpty() || !QFileInfo::exists(localPath)) {
        m_loginAppearanceError = tr("Selected wallpaper file does not exist.");
        Q_EMIT changed();
        return;
    }
    runLoginWallpaperSync(localPath, false);
}

void LoginAuthBackend::resetLoginWallpaper()
{
    runLoginWallpaperSync(QString(), true);
}

void LoginAuthBackend::runLoginWallpaperSync(const QString &wallpaperPath, bool resetToDefault)
{
    if (m_loginAppearanceBusy) {
        return;
    }
    const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    if (pkexec.isEmpty()) {
        m_loginAppearanceError = tr("Polkit (pkexec) is not available to update login screen settings.");
        Q_EMIT changed();
        return;
    }

    const QString kdeglobals = QStandardPaths::locate(
        QStandardPaths::GenericConfigLocation, QStringLiteral("kdeglobals"));

    m_loginAppearanceBusy = true;
    m_loginAppearanceError.clear();
    m_loginAppearanceStatus.clear();
    Q_EMIT changed();

    const QString script = QStringLiteral(
        "set -e\n"
        "WALL_SRC=\"$1\"\n"
        "KDEGLOBALS_SRC=\"$2\"\n"
        "RESET_FLAG=\"$3\"\n"
        "CONF='/etc/plasmalogin.conf'\n"
        "PL_HOME=\"$(getent passwd plasmalogin | cut -d: -f6 || true)\"\n"
        "if [ -z \"$PL_HOME\" ]; then PL_HOME='/var/lib/plasmalogin'; fi\n"
        "install -d -o plasmalogin -g plasmalogin -m 0755 \"$PL_HOME/.config\" \"$PL_HOME/wallpapers\"\n"
        "if [ -n \"$KDEGLOBALS_SRC\" ] && [ -f \"$KDEGLOBALS_SRC\" ]; then\n"
        "  install -o plasmalogin -g plasmalogin -m 0644 \"$KDEGLOBALS_SRC\" \"$PL_HOME/.config/kdeglobals\"\n"
        "fi\n"
        "SCHEME_DIR=\"$(dirname \"$KDEGLOBALS_SRC\")/../.local/share/color-schemes\"\n"
        "NEWEST_DYNAMIC=\"$(ls -t \"$SCHEME_DIR\"/MeoDynamic*.colors 2>/dev/null | head -n 1 || true)\"\n"
        "if [ -n \"$NEWEST_DYNAMIC\" ] && [ -f \"$NEWEST_DYNAMIC\" ]; then\n"
        "  install -o plasmalogin -g plasmalogin -m 0644 \"$NEWEST_DYNAMIC\" \"$PL_HOME/.config/kdeglobals\"\n"
        "fi\n"
        "python3 - \"$CONF\" \"$WALL_SRC\" \"$PL_HOME/wallpapers\" \"$RESET_FLAG\" <<'PY'\n"
        "import os, shutil, sys\n"
        "conf_path, wall_src, wall_dir, reset_flag = sys.argv[1:5]\n"
        "lines = open(conf_path, 'r', encoding='utf-8').read().splitlines() if os.path.exists(conf_path) else []\n"
        "out = []\n"
        "skip_group = False\n"
        "for line in lines:\n"
        "    s = line.strip()\n"
        "    if s.startswith('[') and s.endswith(']'):\n"
        "        skip_group = (s == '[Greeter][Wallpaper][org.kde.image][General]')\n"
        "    if not skip_group:\n"
        "        out.append(line)\n"
        "if reset_flag != '1' and wall_src and os.path.exists(wall_src):\n"
        "    base = os.path.basename(wall_src.rstrip('/'))\n"
        "    dest = os.path.join(wall_dir, base)\n"
        "    if os.path.isdir(wall_src):\n"
        "        if os.path.exists(dest):\n"
        "            shutil.rmtree(dest)\n"
        "        shutil.copytree(wall_src, dest)\n"
        "    else:\n"
        "        shutil.copy2(wall_src, dest)\n"
        "    out.extend([\n"
        "        '',\n"
        "        '[Greeter][Wallpaper][org.kde.image][General]',\n"
        "        f'Image=file://{dest}',\n"
        "    ])\n"
        "with open(conf_path, 'w', encoding='utf-8') as f:\n"
        "    f.write('\\n'.join(out).strip() + '\\n')\n"
        "PY\n"
        "chown -R plasmalogin:plasmalogin \"$PL_HOME/wallpapers\" \"$PL_HOME/.config\"\n"
        "chmod 0644 \"$CONF\"\n"
    );

    auto *proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, proc, resetToDefault](int exitCode, QProcess::ExitStatus exitStatus) {
        m_loginAppearanceBusy = false;
        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
            m_loginAppearanceError = err.isEmpty()
                ? tr("Failed to update login screen wallpaper and dynamic colors (authorization cancelled or denied).")
                : err;
        } else {
            m_loginAppearanceStatus = resetToDefault
                ? tr("Login screen wallpaper reset to system default.")
                : tr("Login screen wallpaper and dynamic colors updated.");
        }
        proc->deleteLater();
        readLoginWallpaperState();
        Q_EMIT changed();
    });
    proc->start(pkexec, {
        QStringLiteral("/bin/sh"),
        QStringLiteral("-c"),
        script,
        QStringLiteral("meo-login-sync"),
        wallpaperPath,
        kdeglobals,
        resetToDefault ? QStringLiteral("1") : QStringLiteral("0"),
    });
}

#include "configbackend.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryFile>

#include <algorithm>
#include <utility>

namespace
{
constexpr auto kPacmanConfig = "/etc/pacman.conf";
constexpr auto kGrubConfig = "/etc/default/grub";
constexpr auto kNvidiaConfig = "/etc/modprobe.d/meo-nvidia.conf";

QString userConfigPath(const QString &relative)
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    return QDir(base).filePath(relative);
}

QVariantMap makeConfig(QString id, QString title, QString subtitle, QString icon,
                       QString path, QString scope, QString managedBy, QString documentation)
{
    return {
        {QStringLiteral("id"), std::move(id)},
        {QStringLiteral("title"), std::move(title)},
        {QStringLiteral("subtitle"), std::move(subtitle)},
        {QStringLiteral("icon"), std::move(icon)},
        {QStringLiteral("path"), std::move(path)},
        {QStringLiteral("scope"), std::move(scope)},
        {QStringLiteral("privileged"), scope == QLatin1String("system")},
        {QStringLiteral("managedBy"), std::move(managedBy)},
        {QStringLiteral("documentation"), std::move(documentation)},
    };
}

QString readTextFile(const QString &path)
{
    QFile file(path);
    if (file.exists() && file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString::fromUtf8(file.readAll());
    }
    return {};
}

bool isSafeUnitName(const QString &unit)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9@._:-]{1,128}\\.service$"));
    return re.match(unit).hasMatch();
}

QString setOrToggleIniKey(const QString &content, const QString &key, bool enabled, const QString &sectionHint = QStringLiteral("[options]"))
{
    QStringList lines = content.split(QLatin1Char('\n'));
    const QRegularExpression activeRe(QStringLiteral("^\\s*%1\\s*$").arg(QRegularExpression::escape(key)));
    const QRegularExpression commentedRe(QStringLiteral("^\\s*#\\s*%1\\s*$").arg(QRegularExpression::escape(key)));
    bool found = false;
    for (QString &line : lines) {
        if (activeRe.match(line).hasMatch()) {
            line = enabled ? key : (QStringLiteral("#") + key);
            found = true;
            break;
        }
        if (commentedRe.match(line).hasMatch()) {
            line = enabled ? key : (QStringLiteral("#") + key);
            found = true;
            break;
        }
    }
    if (!found && enabled) {
        int insertIdx = lines.size();
        for (int i = 0; i < lines.size(); ++i) {
            if (lines[i].trimmed() == sectionHint) {
                insertIdx = i + 1;
                break;
            }
        }
        lines.insert(insertIdx, key);
    }
    return lines.join(QLatin1Char('\n'));
}

QString setKeyValueLine(const QString &content, const QString &key, const QString &value, const QString &sep = QStringLiteral(" = "), const QString &sectionHint = QStringLiteral("[options]"))
{
    QStringList lines = content.split(QLatin1Char('\n'));
    const QRegularExpression re(QStringLiteral("^\\s*#?\\s*%1\\s*=.*$").arg(QRegularExpression::escape(key)));
    bool found = false;
    for (QString &line : lines) {
        if (re.match(line).hasMatch()) {
            line = key + sep + value;
            found = true;
            break;
        }
    }
    if (!found) {
        int insertIdx = lines.size();
        if (!sectionHint.isEmpty()) {
            for (int i = 0; i < lines.size(); ++i) {
                if (lines[i].trimmed() == sectionHint) {
                    insertIdx = i + 1;
                    break;
                }
            }
        }
        lines.insert(insertIdx, key + sep + value);
    }
    return lines.join(QLatin1Char('\n'));
}
} // namespace

ConfigBackend::ConfigBackend(QObject *parent)
    : BackendBase(parent)
    , m_configurations{
          makeConfig(QStringLiteral("pacman.conf"), tr("Pacman"),
                     tr("Package manager options, ParallelDownloads, Color, and [multilib]"),
                     QStringLiteral("inventory_2"), QString::fromLatin1(kPacmanConfig),
                     QStringLiteral("system"), QStringLiteral("Arch / Meo"),
                     QStringLiteral("https://wiki.archlinux.org/title/Pacman")),
          makeConfig(QStringLiteral("grub.default"), tr("GRUB Bootloader"),
                     tr("Default boot entry, menu timeout, and kernel parameters"),
                     QStringLiteral("restart_alt"), QString::fromLatin1(kGrubConfig),
                     QStringLiteral("system"), QStringLiteral("GRUB"),
                     QStringLiteral("https://wiki.archlinux.org/title/GRUB")),
          makeConfig(QStringLiteral("paru.conf"), tr("Paru (AUR)"),
                     tr("AUR helper behavior: BottomUp, SudoLoop, CleanAfter, Devel"),
                     QStringLiteral("extension"), userConfigPath(QStringLiteral("paru/paru.conf")),
                     QStringLiteral("user"), QStringLiteral("User"),
                     QStringLiteral("https://github.com/Morganamilo/paru")),
          makeConfig(QStringLiteral("yay.json"), tr("Yay (AUR)"),
                     tr("Yay AUR helper settings: CleanAfter, SudoLoop, Devel"),
                     QStringLiteral("extension"), userConfigPath(QStringLiteral("yay/config.json")),
                     QStringLiteral("user"), QStringLiteral("User"),
                     QStringLiteral("https://github.com/Jguer/yay")),
          makeConfig(QStringLiteral("omnistore.config"), tr("OmniStore"),
                     tr("Unified software store package sources (Pacman, AUR, Flatpak, AppImage)"),
                     QStringLiteral("storefront"), userConfigPath(QStringLiteral("omnistore/config.json")),
                     QStringLiteral("user"), QStringLiteral("OmniStore"),
                     QStringLiteral("https://meoarch.org/docs/")),
          makeConfig(QStringLiteral("nvidia.modprobe"), tr("NVIDIA"),
                     tr("Kernel module parameters for NVIDIA DRM modeset"),
                     QStringLiteral("memory"), QString::fromLatin1(kNvidiaConfig),
                     QStringLiteral("system"), QStringLiteral("Meo"),
                     QStringLiteral("https://wiki.archlinux.org/title/NVIDIA")),
      }
{
    setAvailable(true);
}

QVariantList ConfigBackend::configurations() const { return m_configurations; }

QVariantMap ConfigBackend::configuration(const QString &id) const
{
    for (const auto &entry : m_configurations) {
        const auto candidate = entry.toMap();
        if (candidate.value(QStringLiteral("id")) == id) {
            return candidate;
        }
    }
    return {};
}

QString ConfigBackend::backupPathFor(const QString &id) const
{
    const QString stateBase = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    QDir dir(QDir(stateBase).filePath(QStringLiteral("meo-settings/config-backups")));
    dir.mkpath(QStringLiteral("."));
    return dir.filePath(id + QStringLiteral(".bak"));
}

bool ConfigBackend::hasBackup(const QString &id) const
{
    return !configuration(id).isEmpty() && QFileInfo::exists(backupPathFor(id));
}

QVariantMap ConfigBackend::read(const QString &id) const
{
    const auto item = configuration(id);
    if (item.isEmpty()) {
        return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), tr("Unknown configuration provider.")}};
    }
    const auto path = item.value(QStringLiteral("path")).toString();
    auto result = item;
    result.insert(QStringLiteral("content"), readTextFile(path));
    result.insert(QStringLiteral("exists"), QFileInfo::exists(path));
    result.insert(QStringLiteral("hasBackup"), hasBackup(id));
    result.insert(QStringLiteral("valid"), true);
    return result;
}

QVariantMap ConfigBackend::readFields(const QString &id) const
{
    const QString content = read(id).value(QStringLiteral("content")).toString();
    QVariantMap fields;

    if (id == QLatin1String("pacman.conf")) {
        const QRegularExpression colorRe(QStringLiteral("(?m)^\\s*Color\\s*$"));
        const QRegularExpression verboseRe(QStringLiteral("(?m)^\\s*VerbosePkgLists\\s*$"));
        const QRegularExpression candyRe(QStringLiteral("(?m)^\\s*ILoveCandy\\s*$"));
        const QRegularExpression multilibRe(QStringLiteral("(?m)^\\s*\\[multilib\\]\\s*$"));
        const QRegularExpression parallelRe(QStringLiteral("(?m)^\\s*ParallelDownloads\\s*=\\s*(\\d+)"));
        const auto pm = parallelRe.match(content);
        fields.insert(QStringLiteral("color"), colorRe.match(content).hasMatch());
        fields.insert(QStringLiteral("verbosePkgLists"), verboseRe.match(content).hasMatch());
        fields.insert(QStringLiteral("iLoveCandy"), candyRe.match(content).hasMatch());
        fields.insert(QStringLiteral("multilib"), multilibRe.match(content).hasMatch());
        fields.insert(QStringLiteral("parallelDownloads"), pm.hasMatch() ? std::clamp(pm.captured(1).toInt(), 1, 16) : 5);
        return fields;
    }

    if (id == QLatin1String("grub.default")) {
        const QRegularExpression defRe(QStringLiteral("(?m)^\\s*GRUB_DEFAULT=(.*)$"));
        const QRegularExpression toRe(QStringLiteral("(?m)^\\s*GRUB_TIMEOUT=(\\d+)"));
        const QRegularExpression cmdRe(QStringLiteral("(?m)^\\s*GRUB_CMDLINE_LINUX_DEFAULT=\"([^\"]*)\""));
        const auto dm = defRe.match(content);
        const auto tm = toRe.match(content);
        const auto cm = cmdRe.match(content);
        fields.insert(QStringLiteral("grubDefault"), dm.hasMatch() ? dm.captured(1).trimmed().remove(QLatin1Char('"')) : QStringLiteral("0"));
        fields.insert(QStringLiteral("grubTimeout"), tm.hasMatch() ? std::clamp(tm.captured(1).toInt(), 0, 30) : 5);
        fields.insert(QStringLiteral("cmdlineDefault"), cm.hasMatch() ? cm.captured(1) : QStringLiteral("quiet splash"));
        return fields;
    }

    if (id == QLatin1String("paru.conf")) {
        fields.insert(QStringLiteral("bottomUp"), QRegularExpression(QStringLiteral("(?m)^\\s*BottomUp\\s*$")).match(content).hasMatch());
        fields.insert(QStringLiteral("sudoLoop"), QRegularExpression(QStringLiteral("(?m)^\\s*SudoLoop\\s*$")).match(content).hasMatch());
        fields.insert(QStringLiteral("cleanAfter"), QRegularExpression(QStringLiteral("(?m)^\\s*CleanAfter\\s*$")).match(content).hasMatch());
        fields.insert(QStringLiteral("devel"), QRegularExpression(QStringLiteral("(?m)^\\s*Devel\\s*$")).match(content).hasMatch());
        return fields;
    }

    if (id == QLatin1String("yay.json")) {
        const QJsonObject obj = QJsonDocument::fromJson(content.toUtf8()).object();
        fields.insert(QStringLiteral("cleanAfter"), obj.value(QStringLiteral("cleanAfter")).toBool(false));
        fields.insert(QStringLiteral("sudoloop"), obj.value(QStringLiteral("sudoloop")).toBool(false));
        fields.insert(QStringLiteral("devel"), obj.value(QStringLiteral("devel")).toBool(false));
        fields.insert(QStringLiteral("bottomup"), obj.value(QStringLiteral("sortmode")).toInt(0) == 0);
        return fields;
    }

    if (id == QLatin1String("omnistore.config")) {
        const QJsonObject obj = QJsonDocument::fromJson(content.toUtf8()).object();
        const QJsonObject sources = obj.value(QStringLiteral("search")).toObject().value(QStringLiteral("sources")).toObject();
        fields.insert(QStringLiteral("pacman"), sources.value(QStringLiteral("pacman")).toBool(true));
        fields.insert(QStringLiteral("aur"), sources.value(QStringLiteral("aur")).toBool(true));
        fields.insert(QStringLiteral("flatpak"), sources.value(QStringLiteral("flatpak")).toBool(true));
        fields.insert(QStringLiteral("appimage"), sources.value(QStringLiteral("appimage")).toBool(false));
        return fields;
    }

    if (id == QLatin1String("nvidia.modprobe")) {
        fields.insert(QStringLiteral("modeset"), content.contains(QLatin1String("modeset=1")));
        fields.insert(QStringLiteral("fbdev"), content.contains(QLatin1String("fbdev=1")));
        return fields;
    }

    return fields;
}

QString ConfigBackend::composeFromFields(const QString &id, const QVariantMap &fields) const
{
    QString content = read(id).value(QStringLiteral("content")).toString();

    if (id == QLatin1String("pacman.conf")) {
        if (content.trimmed().isEmpty()) {
            content = QStringLiteral("[options]\nArchitecture = auto\n");
        }
        content = setOrToggleIniKey(content, QStringLiteral("Color"), fields.value(QStringLiteral("color")).toBool());
        content = setOrToggleIniKey(content, QStringLiteral("VerbosePkgLists"), fields.value(QStringLiteral("verbosePkgLists")).toBool());
        content = setOrToggleIniKey(content, QStringLiteral("ILoveCandy"), fields.value(QStringLiteral("iLoveCandy")).toBool());
        content = setKeyValueLine(content, QStringLiteral("ParallelDownloads"),
                                  QString::number(std::clamp(fields.value(QStringLiteral("parallelDownloads"), 5).toInt(), 1, 16)));
        const bool multilib = fields.value(QStringLiteral("multilib")).toBool();
        QStringList lines = content.split(QLatin1Char('\n'));
        bool foundMultilib = false;
        for (int i = 0; i < lines.size(); ++i) {
            const QString t = lines[i].trimmed();
            if (t == QLatin1String("[multilib]") || t == QLatin1String("#[multilib]")) {
                foundMultilib = true;
                lines[i] = multilib ? QStringLiteral("[multilib]") : QStringLiteral("#[multilib]");
                if (i + 1 < lines.size() && lines[i + 1].contains(QLatin1String("mirrorlist"))) {
                    lines[i + 1] = multilib ? QStringLiteral("Include = /etc/pacman.d/mirrorlist")
                                            : QStringLiteral("#Include = /etc/pacman.d/mirrorlist");
                }
                break;
            }
        }
        if (!foundMultilib && multilib) {
            lines << QString() << QStringLiteral("[multilib]") << QStringLiteral("Include = /etc/pacman.d/mirrorlist");
        }
        return lines.join(QLatin1Char('\n'));
    }

    if (id == QLatin1String("grub.default")) {
        if (content.trimmed().isEmpty()) {
            content = QStringLiteral("GRUB_DEFAULT=0\nGRUB_TIMEOUT=5\nGRUB_CMDLINE_LINUX_DEFAULT=\"quiet splash\"\n");
        }
        const QString defVal = fields.value(QStringLiteral("grubDefault"), QStringLiteral("0")).toString().trimmed();
        const int timeout = std::clamp(fields.value(QStringLiteral("grubTimeout"), 5).toInt(), 0, 30);
        const QString cmdline = fields.value(QStringLiteral("cmdlineDefault"), QStringLiteral("quiet splash")).toString().trimmed();
        content = setKeyValueLine(content, QStringLiteral("GRUB_DEFAULT"), defVal.isEmpty() ? QStringLiteral("0") : defVal, QStringLiteral("="), QString());
        content = setKeyValueLine(content, QStringLiteral("GRUB_TIMEOUT"), QString::number(timeout), QStringLiteral("="), QString());
        content = setKeyValueLine(content, QStringLiteral("GRUB_CMDLINE_LINUX_DEFAULT"),
                                  QStringLiteral("\"%1\"").arg(cmdline), QStringLiteral("="), QString());
        return content;
    }

    if (id == QLatin1String("paru.conf")) {
        if (content.trimmed().isEmpty()) {
            content = QStringLiteral("[options]\n");
        }
        content = setOrToggleIniKey(content, QStringLiteral("BottomUp"), fields.value(QStringLiteral("bottomUp")).toBool());
        content = setOrToggleIniKey(content, QStringLiteral("SudoLoop"), fields.value(QStringLiteral("sudoLoop")).toBool());
        content = setOrToggleIniKey(content, QStringLiteral("CleanAfter"), fields.value(QStringLiteral("cleanAfter")).toBool());
        content = setOrToggleIniKey(content, QStringLiteral("Devel"), fields.value(QStringLiteral("devel")).toBool());
        return content;
    }

    if (id == QLatin1String("yay.json")) {
        QJsonObject obj = QJsonDocument::fromJson(content.toUtf8()).object();
        obj.insert(QStringLiteral("cleanAfter"), fields.value(QStringLiteral("cleanAfter")).toBool());
        obj.insert(QStringLiteral("sudoloop"), fields.value(QStringLiteral("sudoloop")).toBool());
        obj.insert(QStringLiteral("devel"), fields.value(QStringLiteral("devel")).toBool());
        obj.insert(QStringLiteral("sortmode"), fields.value(QStringLiteral("bottomup")).toBool() ? 0 : 1);
        return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    }

    if (id == QLatin1String("omnistore.config")) {
        QJsonObject obj = QJsonDocument::fromJson(content.toUtf8()).object();
        QJsonObject search = obj.value(QStringLiteral("search")).toObject();
        QJsonObject sources = search.value(QStringLiteral("sources")).toObject();
        sources.insert(QStringLiteral("pacman"), fields.value(QStringLiteral("pacman"), true).toBool());
        sources.insert(QStringLiteral("aur"), fields.value(QStringLiteral("aur"), true).toBool());
        sources.insert(QStringLiteral("flatpak"), fields.value(QStringLiteral("flatpak"), true).toBool());
        sources.insert(QStringLiteral("appimage"), fields.value(QStringLiteral("appimage"), false).toBool());
        search.insert(QStringLiteral("sources"), sources);
        obj.insert(QStringLiteral("search"), search);
        return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    }

    if (id == QLatin1String("nvidia.modprobe")) {
        QStringList opts;
        if (fields.value(QStringLiteral("modeset"), true).toBool())
            opts << QStringLiteral("modeset=1");
        if (fields.value(QStringLiteral("fbdev"), false).toBool())
            opts << QStringLiteral("fbdev=1");
        return opts.isEmpty()
            ? QStringLiteral("# Managed by Meo Settings\n")
            : QStringLiteral("options nvidia_drm %1\n").arg(opts.join(QLatin1Char(' ')));
    }

    return content;
}

QVariantMap ConfigBackend::validate(const QString &id, const QString &content) const
{
    const auto item = configuration(id);
    if (item.isEmpty()) {
        return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), tr("Unknown configuration provider.")}};
    }
    if (content.contains(QChar::Null) || content.size() > 64 * 1024) {
        return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), tr("Configuration text is not safe to submit.")}};
    }
    if (id == QLatin1String("nvidia.modprobe") && content.contains(QLatin1String("install "))) {
        return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), tr("Meo-managed NVIDIA configuration cannot define executable install hooks.")}};
    }
    if (id == QLatin1String("yay.json") || id == QLatin1String("omnistore.config")) {
        QJsonParseError err{};
        const auto doc = QJsonDocument::fromJson(content.toUtf8(), &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), tr("Configuration must be a valid JSON object.")}};
        }
    }
    if (id == QLatin1String("grub.default") && (content.contains(QLatin1String("$(")) || content.contains(QLatin1Char('`')))) {
        return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), tr("GRUB configuration cannot contain shell command substitution.")}};
    }
    return {{QStringLiteral("valid"), true}, {QStringLiteral("error"), QString()}};
}

QVariantMap ConfigBackend::preview(const QString &id, const QString &content) const
{
    auto validation = validate(id, content);
    if (!validation.value(QStringLiteral("valid")).toBool()) {
        return validation;
    }
    const auto before = read(id).value(QStringLiteral("content")).toString();
    return {{QStringLiteral("valid"), true}, {QStringLiteral("id"), id},
            {QStringLiteral("before"), before}, {QStringLiteral("after"), content},
            {QStringLiteral("changed"), before != content},
            {QStringLiteral("requiresRecoveryPoint"), true},
            {QStringLiteral("requiresRestart"), id == QLatin1String("nvidia.modprobe") || id == QLatin1String("grub.default")}};
}

void ConfigBackend::apply(const QString &id, const QString &content)
{
    const auto request = preview(id, content);
    if (!request.value(QStringLiteral("valid")).toBool()) {
        setError(request.value(QStringLiteral("error")).toString());
        return;
    }
    Q_EMIT transactionRequested(id, QStringLiteral("apply"), request);
}

bool ConfigBackend::writeFilePrivileged(const QString &path, const QString &content, const bool rebuildGrub)
{
    const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    if (pkexec.isEmpty()) {
        setError(tr("Polkit (pkexec) is not installed, so system files cannot be modified."));
        return false;
    }
    QTemporaryFile tmp;
    if (!tmp.open()) {
        setError(tr("Could not create a temporary staging file."));
        return false;
    }
    tmp.write(content.toUtf8());
    tmp.flush();

    QString script = QStringLiteral("install -Dm644 \"$1\" \"$2\"");
    if (rebuildGrub) {
        script += QStringLiteral(" && if command -v grub-mkconfig >/dev/null 2>&1; then grub-mkconfig -o /boot/grub/grub.cfg; fi");
    }
    QProcess proc;
    proc.start(pkexec, {QStringLiteral("/bin/sh"), QStringLiteral("-c"), script, QStringLiteral("meo-config-apply"), tmp.fileName(), path});
    if (!proc.waitForFinished(120000) || proc.exitCode() != 0) {
        setError(tr("Applying %1 was cancelled or failed.").arg(path));
        return false;
    }
    return true;
}

bool ConfigBackend::applyDirect(const QString &id, const QString &content)
{
    clearError();
    const auto item = configuration(id);
    const auto validation = validate(id, content);
    if (item.isEmpty() || !validation.value(QStringLiteral("valid")).toBool()) {
        setError(validation.value(QStringLiteral("error"), tr("Invalid configuration.")).toString());
        Q_EMIT changed();
        return false;
    }

    const QString path = item.value(QStringLiteral("path")).toString();
    const QString before = readTextFile(path);
    if (!before.isEmpty()) {
        QSaveFile bak(backupPathFor(id));
        if (bak.open(QIODevice::WriteOnly | QIODevice::Text)) {
            bak.write(before.toUtf8());
            bak.commit();
        }
    }

    if (item.value(QStringLiteral("privileged")).toBool()) {
        if (!writeFilePrivileged(path, content, id == QLatin1String("grub.default"))) {
            Q_EMIT changed();
            return false;
        }
    } else {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile out(path);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) {
            setError(tr("Could not open %1 for writing.").arg(path));
            Q_EMIT changed();
            return false;
        }
        out.write(content.toUtf8());
        if (!out.commit()) {
            setError(tr("Could not save %1.").arg(path));
            Q_EMIT changed();
            return false;
        }
    }

    m_statusMessage = tr("Saved %1 (backup kept for rollback).").arg(item.value(QStringLiteral("title")).toString());
    ++m_revision;
    Q_EMIT changed();
    return true;
}

bool ConfigBackend::restoreBackup(const QString &id)
{
    if (!hasBackup(id)) {
        setError(tr("No backup is available for this configuration."));
        Q_EMIT changed();
        return false;
    }
    const QString bakContent = readTextFile(backupPathFor(id));
    if (applyDirect(id, bakContent)) {
        m_statusMessage = tr("Restored previous backup for %1.").arg(configuration(id).value(QStringLiteral("title")).toString());
        Q_EMIT changed();
        return true;
    }
    return false;
}

void ConfigBackend::rollback(const QString &id)
{
    if (configuration(id).isEmpty()) {
        setError(tr("Unknown configuration provider."));
        return;
    }
    Q_EMIT transactionRequested(id, QStringLiteral("rollback"), {{QStringLiteral("id"), id}});
}

void ConfigBackend::resetToDefault(const QString &id)
{
    if (configuration(id).isEmpty()) {
        setError(tr("Unknown configuration provider."));
        return;
    }
    Q_EMIT transactionRequested(id, QStringLiteral("reset"), {{QStringLiteral("id"), id}});
}

QVariantMap ConfigBackend::getOrigin(const QString &id) const
{
    const auto item = configuration(id);
    if (item.isEmpty()) {
        return {};
    }
    return {{QStringLiteral("id"), id}, {QStringLiteral("path"), item.value(QStringLiteral("path"))},
            {QStringLiteral("managedBy"), item.value(QStringLiteral("managedBy"))}};
}

QVariantMap ConfigBackend::getDocumentation(const QString &id) const
{
    const auto item = configuration(id);
    if (item.isEmpty()) {
        return {};
    }
    return {{QStringLiteral("id"), id}, {QStringLiteral("title"), item.value(QStringLiteral("title"))},
            {QStringLiteral("url"), item.value(QStringLiteral("documentation"))}};
}

QString ConfigBackend::unitSafetyTier(const QString &unitName)
{
    const QString lower = unitName.toLower();
    static const QStringList critical = {
        QStringLiteral("dbus"), QStringLiteral("systemd-logind"), QStringLiteral("systemd-journald"),
        QStringLiteral("systemd-udevd"), QStringLiteral("polkit"), QStringLiteral("sddm"),
        QStringLiteral("plasmalogin"), QStringLiteral("display-manager"), QStringLiteral("getty"),
    };
    for (const QString &c : critical) {
        if (lower.startsWith(c))
            return QStringLiteral("critical");
    }
    static const QStringList important = {
        QStringLiteral("networkmanager"), QStringLiteral("systemd-networkd"), QStringLiteral("systemd-resolved"),
        QStringLiteral("firewalld"), QStringLiteral("nftables"), QStringLiteral("pipewire"), QStringLiteral("wireplumber"),
    };
    for (const QString &imp : important) {
        if (lower.startsWith(imp))
            return QStringLiteral("important");
    }
    return QStringLiteral("normal");
}

void ConfigBackend::refreshSystemdUnits(const QString &scope)
{
    m_systemdScope = (scope == QLatin1String("user")) ? QStringLiteral("user") : QStringLiteral("system");
    m_systemdUnits.clear();
    const QString systemctl = QStandardPaths::findExecutable(QStringLiteral("systemctl"));
    if (systemctl.isEmpty()) {
        Q_EMIT changed();
        return;
    }

    QStringList baseArgs;
    if (m_systemdScope == QLatin1String("user"))
        baseArgs << QStringLiteral("--user");

    QMap<QString, QString> activeMap;
    QMap<QString, QString> descMap;
    {
        QProcess proc;
        proc.start(systemctl, baseArgs + QStringList{QStringLiteral("list-units"), QStringLiteral("--type=service"),
                                                     QStringLiteral("--all"), QStringLiteral("--no-pager"), QStringLiteral("--no-legend")});
        if (proc.waitForFinished(8000)) {
            const auto lines = QString::fromUtf8(proc.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            for (const QString &raw : lines) {
                const QString trimmed = raw.trimmed();
                const QStringList parts = trimmed.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
                if (parts.size() >= 4) {
                    const QString unit = parts[0].startsWith(QChar(0x25CF)) && parts.size() >= 5 ? parts[1] : parts[0];
                    const int idx = parts[0].startsWith(QChar(0x25CF)) ? 1 : 0;
                    if (parts.size() > idx + 3 && unit.endsWith(QLatin1String(".service"))) {
                        activeMap.insert(unit, parts[idx + 2]);
                        descMap.insert(unit, parts.mid(idx + 4).join(QLatin1Char(' ')));
                    }
                }
            }
        }
    }

    QProcess proc;
    proc.start(systemctl, baseArgs + QStringList{QStringLiteral("list-unit-files"), QStringLiteral("--type=service"),
                                                 QStringLiteral("--no-pager"), QStringLiteral("--no-legend")});
    if (proc.waitForFinished(8000)) {
        const auto lines = QString::fromUtf8(proc.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &raw : lines) {
            const QStringList parts = raw.trimmed().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
            if (parts.size() < 2)
                continue;
            const QString unit = parts[0];
            if (!unit.endsWith(QLatin1String(".service")) || unit.contains(QLatin1Char('@')))
                continue;
            const QString state = parts[1];
            const QString active = activeMap.value(unit, QStringLiteral("inactive"));
            const QString tier = unitSafetyTier(unit);
            m_systemdUnits.push_back(QVariantMap{
                {QStringLiteral("unit"), unit},
                {QStringLiteral("enabledState"), state},
                {QStringLiteral("enabled"), state == QLatin1String("enabled")},
                {QStringLiteral("activeState"), active},
                {QStringLiteral("active"), active == QLatin1String("active")},
                {QStringLiteral("description"), descMap.value(unit)},
                {QStringLiteral("tier"), tier},
                {QStringLiteral("editable"), tier != QLatin1String("critical")},
            });
            if (m_systemdUnits.size() >= 300)
                break;
        }
    }
    ++m_revision;
    Q_EMIT changed();
}

QString ConfigBackend::readUnitLogs(const QString &unit, const QString &scope) const
{
    if (!isSafeUnitName(unit)) {
        return tr("Invalid service name.");
    }
    const QString journalctl = QStandardPaths::findExecutable(QStringLiteral("journalctl"));
    if (journalctl.isEmpty()) {
        return tr("journalctl is not available.");
    }
    QStringList args{QStringLiteral("-u"), unit, QStringLiteral("-n"), QStringLiteral("40"), QStringLiteral("--no-pager")};
    if (scope == QLatin1String("user"))
        args.prepend(QStringLiteral("--user"));
    QProcess proc;
    proc.start(journalctl, args);
    if (!proc.waitForFinished(6000)) {
        return tr("Timed out reading journal logs.");
    }
    const QString out = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
    return out.isEmpty() ? tr("No recent log entries for %1.").arg(unit) : out;
}

bool ConfigBackend::controlUnit(const QString &unit, const QString &action, const QString &scope)
{
    clearError();
    static const QStringList allowedActions = {
        QStringLiteral("start"), QStringLiteral("stop"), QStringLiteral("restart"),
        QStringLiteral("enable"), QStringLiteral("disable"),
    };
    if (!isSafeUnitName(unit) || !allowedActions.contains(action)) {
        setError(tr("Unsupported service action."));
        Q_EMIT changed();
        return false;
    }
    if (unitSafetyTier(unit) == QLatin1String("critical")) {
        setError(tr("%1 is a critical system service and cannot be modified here.").arg(unit));
        Q_EMIT changed();
        return false;
    }
    const QString systemctl = QStandardPaths::findExecutable(QStringLiteral("systemctl"));
    if (systemctl.isEmpty()) {
        setError(tr("systemctl is not available."));
        Q_EMIT changed();
        return false;
    }
    QProcess proc;
    if (scope == QLatin1String("user")) {
        proc.start(systemctl, {QStringLiteral("--user"), action, unit});
    } else {
        const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
        if (pkexec.isEmpty()) {
            setError(tr("Polkit (pkexec) is required to control system services."));
            Q_EMIT changed();
            return false;
        }
        proc.start(pkexec, {systemctl, action, unit});
    }
    if (!proc.waitForFinished(30000) || proc.exitCode() != 0) {
        setError(tr("Could not %1 %2.").arg(action, unit));
        Q_EMIT changed();
        return false;
    }
    m_statusMessage = tr("Applied '%1' to %2.").arg(action, unit);
    refreshSystemdUnits(scope);
    return true;
}

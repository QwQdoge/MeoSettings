#include "configbackend.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryFile>

#include <algorithm>
#include <unistd.h>
#include <utility>

namespace
{
constexpr auto kNvidiaFallbackPath = "/etc/modprobe.d/meo-nvidia.conf";

QString expandSchemaPath(QString path)
{
    const QString configHome = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    path.replace(QStringLiteral("$XDG_CONFIG_HOME"), configHome);
    if (path.startsWith(QStringLiteral("~/"))) {
        path = QDir::homePath() + path.mid(1);
    }
    return path;
}

QString readTextFile(const QString &path)
{
    QFile file(path);
    if (file.exists() && file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString::fromUtf8(file.readAll());
    }
    return {};
}

bool isSupportedFormat(const QString &fmt)
{
    return fmt == QLatin1String("ini") || fmt == QLatin1String("json")
        || fmt == QLatin1String("env") || fmt == QLatin1String("modprobe");
}

QString localizedString(const QJsonObject &obj, const QString &key, const QString &localeName)
{
    const QJsonObject trObj = obj.value(QStringLiteral("translations")).toObject().value(localeName).toObject();
    const QString localized = trObj.value(key).toString();
    return localized.isEmpty() ? obj.value(key).toString() : localized;
}

bool isSafeUnitName(const QString &unit)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9@._:-]{1,128}\\.service$"));
    return re.match(unit).hasMatch();
}

QString setOrToggleIniFlag(const QString &content, const QString &key, bool enabled, const QString &sectionName)
{
    const QString sectionHeader = QStringLiteral("[%1]").arg(sectionName.isEmpty() ? QStringLiteral("options") : sectionName);
    QStringList lines = content.split(QLatin1Char('\n'));
    const QRegularExpression re(QStringLiteral("^\\s*#?\\s*%1\\s*$").arg(QRegularExpression::escape(key)));
    bool found = false;
    for (QString &line : lines) {
        if (re.match(line).hasMatch()) {
            line = enabled ? key : (QStringLiteral("#") + key);
            found = true;
            break;
        }
    }
    if (!found && enabled) {
        int insertIdx = lines.size();
        for (int i = 0; i < lines.size(); ++i) {
            if (lines[i].trimmed() == sectionHeader) {
                insertIdx = i + 1;
                break;
            }
        }
        if (insertIdx == lines.size() && !content.contains(sectionHeader)) {
            lines << sectionHeader;
            insertIdx = lines.size();
        }
        lines.insert(insertIdx, key);
    }
    return lines.join(QLatin1Char('\n'));
}

QString setKeyValueLine(const QString &content, const QString &key, const QString &value,
                        const QString &sep, const QString &sectionName)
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
        if (!sectionName.isEmpty()) {
            const QString header = QStringLiteral("[%1]").arg(sectionName);
            bool foundHeader = false;
            for (int i = 0; i < lines.size(); ++i) {
                if (lines[i].trimmed() == header) {
                    insertIdx = i + 1;
                    foundHeader = true;
                    break;
                }
            }
            if (!foundHeader) {
                lines << header;
                insertIdx = lines.size();
            }
        }
        lines.insert(insertIdx, key + sep + value);
    }
    return lines.join(QLatin1Char('\n'));
}

QJsonValue readJsonPath(const QJsonObject &root, const QString &dotPath)
{
    const QStringList parts = dotPath.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    QJsonValue cur = root;
    for (const QString &part : parts) {
        if (!cur.isObject())
            return {};
        cur = cur.toObject().value(part);
    }
    return cur;
}

QJsonObject writeJsonPath(QJsonObject obj, const QStringList &parts, int idx, const QJsonValue &val)
{
    if (idx >= parts.size())
        return obj;
    const QString &k = parts[idx];
    if (idx == parts.size() - 1) {
        obj.insert(k, val);
    } else {
        obj.insert(k, writeJsonPath(obj.value(k).toObject(), parts, idx + 1, val));
    }
    return obj;
}

QString prettifyAppName(QString raw)
{
    raw.replace(QLatin1Char('_'), QLatin1Char(' '));
    raw.replace(QLatin1Char('-'), QLatin1Char(' '));
    if (!raw.isEmpty())
        raw[0] = raw[0].toUpper();
    return raw;
}

bool isIgnoredConfigDirName(const QString &name)
{
    static const QStringList ignored = {
        QStringLiteral("cache"), QStringLiteral("gpucache"), QStringLiteral("code cache"),
        QStringLiteral("cacheddata"), QStringLiteral("logs"), QStringLiteral("crashpad"),
        QStringLiteral("blob_storage"), QStringLiteral("session storage"),
        QStringLiteral("local storage"), QStringLiteral("indexeddb"),
        QStringLiteral("cookies"), QStringLiteral("dconf"), QStringLiteral("pulse"),
        QStringLiteral("ibus"), QStringLiteral("systemd"), QStringLiteral("autostart"),
        QStringLiteral("menus"), QStringLiteral("mime"), QStringLiteral("fontconfig"),
    };
    return name.startsWith(QLatin1Char('.')) || ignored.contains(name.toLower());
}

bool isCandidateConfigFile(const QFileInfo &fi)
{
    if (!fi.isFile() || fi.size() <= 0 || fi.size() > 256 * 1024)
        return false;
    const QString name = fi.fileName();
    const QString lower = name.toLower();
    if (lower.startsWith(QLatin1Char('.')) || lower.endsWith(QStringLiteral(".bak"))
        || lower.endsWith(QStringLiteral(".old")) || lower.endsWith(QStringLiteral(".log"))
        || lower.endsWith(QStringLiteral(".lock")) || lower.endsWith(QStringLiteral(".db"))
        || lower.endsWith(QStringLiteral(".sqlite")) || lower.endsWith(QStringLiteral(".png"))
        || lower.endsWith(QStringLiteral(".jpg")) || lower.endsWith(QStringLiteral(".svg"))
        || lower.endsWith(QStringLiteral(".desktop")) || lower.endsWith(QStringLiteral(".cache")))
        return false;

    const QString ext = fi.suffix().toLower();
    if (ext == QLatin1String("json") || ext == QLatin1String("ini")
        || ext == QLatin1String("conf") || ext == QLatin1String("cfg")
        || ext == QLatin1String("env") || ext == QLatin1String("toml")
        || ext == QLatin1String("yaml") || ext == QLatin1String("yml")
        || ext == QLatin1String("lua") || ext == QLatin1String("kdl"))
        return true;
    if (lower.endsWith(QStringLiteral("rc")) && lower.size() > 2)
        return true;
    if (lower == QLatin1String("config") || lower == QLatin1String("settings"))
        return true;
    return false;
}

bool looksLikeIniContent(const QString &content)
{
    int kvLines = 0;
    int nonEmpty = 0;
    const QStringList lines = content.split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const QString t = raw.trimmed();
        if (t.isEmpty() || t.startsWith(QLatin1Char('#')) || t.startsWith(QLatin1Char(';')))
            continue;
        ++nonEmpty;
        if (t.startsWith(QLatin1Char('[')) && t.endsWith(QLatin1Char(']'))) {
            ++kvLines;
        } else if (t.contains(QLatin1Char('='))) {
            const QString key = t.section(QLatin1Char('='), 0, 0).trimmed();
            if (!key.isEmpty() && !key.contains(QLatin1Char(' ')) && !key.contains(QLatin1Char('{')))
                ++kvLines;
        }
        if (nonEmpty >= 20)
            break;
    }
    return kvLines > 0 && kvLines * 2 >= nonEmpty;
}

QStringList normalizedAppTokens(const QString &appId, const QString &appName)
{
    QStringList tokens;
    auto pushToken = [&tokens](QString t) {
        t = t.trimmed().toLower();
        if (t.isEmpty() || tokens.contains(t))
            return;
        tokens.push_back(t);
        const QString compact = QString(t).remove(QLatin1Char(' ')).remove(QLatin1Char('-')).remove(QLatin1Char('_'));
        if (!compact.isEmpty() && !tokens.contains(compact))
            tokens.push_back(compact);
    };
    pushToken(appId);
    if (appId.contains(QLatin1Char('.'))) {
        const QString tail = appId.section(QLatin1Char('.'), -1);
        pushToken(tail);
    }
    if (appId.endsWith(QStringLiteral(".desktop"), Qt::CaseInsensitive)) {
        pushToken(appId.left(appId.size() - 8));
    }
    pushToken(appName);
    return tokens;
}

QSet<QString> detectGpuVendors()
{
    QSet<QString> vendors;
    const QDir drm(QStringLiteral("/sys/class/drm"));
    for (const QFileInfo &entry : drm.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString name = entry.fileName();
        if (!name.startsWith(QLatin1String("card")) || name.contains(QLatin1Char('-')))
            continue;
        const QString vendor = readTextFile(entry.filePath() + QStringLiteral("/device/vendor")).trimmed().toLower();
        if (vendor == QLatin1String("0x10de"))
            vendors.insert(QStringLiteral("nvidia"));
        else if (vendor == QLatin1String("0x1002"))
            vendors.insert(QStringLiteral("amd"));
        else if (vendor == QLatin1String("0x8086"))
            vendors.insert(QStringLiteral("intel"));
    }
    return vendors;
}

bool evaluateWhenCondition(const QJsonObject &whenObj, const QSet<QString> &gpuVendors, const QString &configPath)
{
    if (whenObj.isEmpty())
        return true;
    const QString reqGpu = whenObj.value(QStringLiteral("gpuVendor")).toString().trimmed().toLower();
    if (!reqGpu.isEmpty()) {
        // Show if matching GPU hardware is detected, or if the user already has that config file.
        if (!gpuVendors.contains(reqGpu) && !QFileInfo::exists(configPath))
            return false;
    }
    const QString reqCmd = whenObj.value(QStringLiteral("command")).toString().trimmed();
    if (!reqCmd.isEmpty() && QStandardPaths::findExecutable(reqCmd).isEmpty() && !QFileInfo::exists(configPath))
        return false;
    const QString reqFile = whenObj.value(QStringLiteral("fileExists")).toString().trimmed();
    if (!reqFile.isEmpty() && !QFileInfo::exists(expandSchemaPath(reqFile)))
        return false;
    return true;
}
} // namespace

ConfigBackend::ConfigBackend(QObject *parent)
    : BackendBase(parent)
{
    setAvailable(true);
    reloadSchemas();
}

void ConfigBackend::reloadSchemas()
{
    m_configurations.clear();
    const QString localeName = QLocale::system().name();

    QStringList searchDirs;
    const QString envDir = qEnvironmentVariable("MEO_CONFIG_SCHEMAS_DIR");
    if (!envDir.isEmpty())
        searchDirs << envDir;
    for (const QString &dir : QStandardPaths::locateAll(QStandardPaths::GenericDataLocation,
                                                        QStringLiteral("meo-settings/configs"),
                                                        QStandardPaths::LocateDirectory)) {
        searchDirs << dir;
    }
    searchDirs << QStringLiteral("/usr/share/meo-settings/configs");
    searchDirs << QStringLiteral("/root/projects/meo-config-schemas/schemas");

    QMap<QString, QVariantMap> byId;
    const QSet<QString> gpuVendors = detectGpuVendors();
    for (const QString &dirPath : searchDirs) {
        QDir dir(dirPath);
        if (!dir.exists())
            continue;
        for (const QString &fileName : dir.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
            QFile f(dir.filePath(fileName));
            if (!f.open(QIODevice::ReadOnly))
                continue;
            QJsonParseError err{};
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
            if (err.error != QJsonParseError::NoError || !doc.isObject())
                continue;
            const QJsonObject obj = doc.object();
            const QString id = obj.value(QStringLiteral("id")).toString();
            if (id.isEmpty() || byId.contains(id))
                continue;

            const QString schemaVer = obj.value(QStringLiteral("schema")).toString();
            const QString format = obj.value(QStringLiteral("format")).toString();
            const bool supported = (schemaVer == QLatin1String("meo-config/v1")) && isSupportedFormat(format);
            const QString unsupportedReason = supported
                ? QString()
                : tr("Format '%1' (schema '%2') is not supported by this version of Meo Settings.")
                      .arg(format.isEmpty() ? tr("unknown") : format, schemaVer.isEmpty() ? tr("unknown") : schemaVer);

            QVariantList sections;
            for (const QJsonValue &secVal : obj.value(QStringLiteral("sections")).toArray()) {
                const QJsonObject secObj = secVal.toObject();
                QVariantList fields;
                for (const QJsonValue &fldVal : secObj.value(QStringLiteral("fields")).toArray()) {
                    const QJsonObject fObj = fldVal.toObject();
                    QVariantMap fm = fObj.toVariantMap();
                    fm.insert(QStringLiteral("label"), localizedString(fObj, QStringLiteral("label"), localeName));
                    fm.insert(QStringLiteral("description"), localizedString(fObj, QStringLiteral("description"), localeName));
                    fields.push_back(std::move(fm));
                }
                sections.push_back(QVariantMap{
                    {QStringLiteral("title"), localizedString(secObj, QStringLiteral("title"), localeName)},
                    {QStringLiteral("fields"), std::move(fields)},
                });
            }

            const QString scope = obj.value(QStringLiteral("scope")).toString(QStringLiteral("user"));
            const QString expandedPath = expandSchemaPath(obj.value(QStringLiteral("path")).toString());
            const bool available = evaluateWhenCondition(obj.value(QStringLiteral("when")).toObject(), gpuVendors, expandedPath);
            byId.insert(id, QVariantMap{
                {QStringLiteral("id"), id},
                {QStringLiteral("appId"), obj.value(QStringLiteral("appId")).toString()},
                {QStringLiteral("source"), QStringLiteral("schema")},
                {QStringLiteral("category"), scope == QLatin1String("system") ? QStringLiteral("system") : QStringLiteral("app")},
                {QStringLiteral("order"), obj.value(QStringLiteral("order")).toInt(100)},
                {QStringLiteral("title"), localizedString(obj, QStringLiteral("title"), localeName)},
                {QStringLiteral("subtitle"), localizedString(obj, QStringLiteral("subtitle"), localeName)},
                {QStringLiteral("icon"), obj.value(QStringLiteral("icon")).toString(QStringLiteral("tune"))},
                {QStringLiteral("path"), expandedPath},
                {QStringLiteral("format"), format},
                {QStringLiteral("module"), obj.value(QStringLiteral("module")).toString()},
                {QStringLiteral("scope"), scope},
                {QStringLiteral("privileged"), scope == QLatin1String("system")},
                {QStringLiteral("managedBy"), obj.value(QStringLiteral("managedBy")).toString(QStringLiteral("Meo"))},
                {QStringLiteral("postApplyHook"), obj.value(QStringLiteral("postApplyHook")).toString()},
                {QStringLiteral("documentation"), obj.value(QStringLiteral("documentation")).toString()},
                {QStringLiteral("available"), available},
                {QStringLiteral("supported"), supported},
                {QStringLiteral("unsupportedReason"), unsupportedReason},
                {QStringLiteral("sections"), std::move(sections)},
            });
        }
    }

    // Ensure built-in nvidia.modprobe contract remains available even when no external schemas are installed.
    if (!byId.contains(QStringLiteral("nvidia.modprobe"))) {
        byId.insert(QStringLiteral("nvidia.modprobe"), QVariantMap{
            {QStringLiteral("id"), QStringLiteral("nvidia.modprobe")},
            {QStringLiteral("source"), QStringLiteral("schema")},
            {QStringLiteral("category"), QStringLiteral("system")},
            {QStringLiteral("order"), 80},
            {QStringLiteral("title"), tr("NVIDIA")},
            {QStringLiteral("subtitle"), tr("Kernel module parameters for NVIDIA DRM modeset")},
            {QStringLiteral("icon"), QStringLiteral("memory")},
            {QStringLiteral("path"), QString::fromLatin1(kNvidiaFallbackPath)},
            {QStringLiteral("format"), QStringLiteral("modprobe")},
            {QStringLiteral("module"), QStringLiteral("nvidia_drm")},
            {QStringLiteral("scope"), QStringLiteral("system")},
            {QStringLiteral("privileged"), true},
            {QStringLiteral("managedBy"), QStringLiteral("Meo")},
            {QStringLiteral("documentation"), QStringLiteral("https://wiki.archlinux.org/title/NVIDIA")},
            {QStringLiteral("available"), gpuVendors.contains(QStringLiteral("nvidia")) || QFileInfo::exists(QString::fromLatin1(kNvidiaFallbackPath))},
            {QStringLiteral("supported"), true},
            {QStringLiteral("unsupportedReason"), QString()},
            {QStringLiteral("sections"), QVariantList{}},
        });
    }

    QList<QVariantMap> sorted = byId.values();
    std::sort(sorted.begin(), sorted.end(), [](const QVariantMap &a, const QVariantMap &b) {
        const int oa = a.value(QStringLiteral("order"), 100).toInt();
        const int ob = b.value(QStringLiteral("order"), 100).toInt();
        return oa != ob ? oa < ob : a.value(QStringLiteral("title")).toString() < b.value(QStringLiteral("title")).toString();
    });
    for (const QVariantMap &m : sorted) {
        m_configurations.push_back(m);
    }
    scanUserConfigs();
    ++m_revision;
    Q_EMIT changed();
}

QVariantMap ConfigBackend::buildDiscoveredConfig(const QString &filePath,
                                                 const QString &appKey,
                                                 const QString &displayAppName) const
{
    const QFileInfo fi(filePath);
    const QString ext = fi.suffix().toLower();
    const QString content = readTextFile(filePath);
    if (content.contains(QChar::Null))
        return {};

    QString format;
    bool supported = false;
    QString unsupportedReason;

    if (ext == QLatin1String("json")) {
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(content.toUtf8(), &err);
        if (err.error == QJsonParseError::NoError && doc.isObject()) {
            format = QStringLiteral("json");
            supported = true;
        } else {
            format = QStringLiteral("json");
            supported = false;
            unsupportedReason = tr("This JSON file is not a flat/nested object or contains comments (JSONC), which is not supported for graphical form editing.");
        }
    } else if (ext == QLatin1String("env")) {
        format = QStringLiteral("env");
        supported = true;
    } else if (ext == QLatin1String("toml")) {
        format = QStringLiteral("toml");
        supported = false;
        unsupportedReason = tr("TOML format is not supported for graphical editing yet. You can inspect or edit the raw file with automatic backup.");
    } else if (ext == QLatin1String("yaml") || ext == QLatin1String("yml")) {
        format = QStringLiteral("yaml");
        supported = false;
        unsupportedReason = tr("YAML format is not supported for graphical editing yet. You can inspect or edit the raw file with automatic backup.");
    } else if (ext == QLatin1String("lua") || ext == QLatin1String("kdl") || ext == QLatin1String("sh")) {
        format = ext;
        supported = false;
        unsupportedReason = tr("Format '%1' is not supported for graphical editing. You can inspect or edit the raw file.").arg(ext.toUpper());
    } else if (ext == QLatin1String("ini") || ext == QLatin1String("cfg")
               || ext == QLatin1String("conf") || fi.fileName().toLower().endsWith(QStringLiteral("rc"))
               || fi.fileName().compare(QStringLiteral("config"), Qt::CaseInsensitive) == 0) {
        if (looksLikeIniContent(content)) {
            format = QStringLiteral("ini");
            supported = true;
        } else {
            format = ext.isEmpty() ? QStringLiteral("custom") : ext;
            supported = false;
            unsupportedReason = tr("This configuration file uses custom syntax that is not supported for graphical editing. You can inspect or edit the raw file.");
        }
    } else {
        return {};
    }

    QString slug = appKey.toLower() + QLatin1Char('_') + fi.fileName().toLower();
    slug.replace(QRegularExpression(QStringLiteral("[^a-z0-9._-]")), QStringLiteral("_"));
    const QString id = QStringLiteral("discovered:") + slug;
    const QString appTitle = displayAppName.isEmpty() ? prettifyAppName(appKey) : displayAppName;
    const QString title = (fi.fileName().compare(appKey, Qt::CaseInsensitive) == 0
                           || fi.fileName().compare(appKey + QStringLiteral("rc"), Qt::CaseInsensitive) == 0)
        ? appTitle
        : QStringLiteral("%1 · %2").arg(appTitle, fi.fileName());

    const bool isSystemPath = filePath.startsWith(QStringLiteral("/etc/"));
    return QVariantMap{
        {QStringLiteral("id"), id},
        {QStringLiteral("appId"), appKey.toLower()},
        {QStringLiteral("source"), QStringLiteral("discovered")},
        {QStringLiteral("category"), QStringLiteral("app")},
        {QStringLiteral("order"), 500},
        {QStringLiteral("title"), title},
        {QStringLiteral("subtitle"), supported
             ? tr("Auto-detected %1 configuration").arg(format.toUpper())
             : tr("Detected %1 file (raw view only)").arg(format.toUpper())},
        {QStringLiteral("icon"), supported ? QStringLiteral("tune") : QStringLiteral("description")},
        {QStringLiteral("path"), fi.absoluteFilePath()},
        {QStringLiteral("format"), format},
        {QStringLiteral("scope"), isSystemPath ? QStringLiteral("system") : QStringLiteral("user")},
        {QStringLiteral("privileged"), isSystemPath},
        {QStringLiteral("managedBy"), QStringLiteral("Auto-detected")},
        {QStringLiteral("supported"), supported},
        {QStringLiteral("unsupportedReason"), unsupportedReason},
        {QStringLiteral("sections"), QVariantList{}},
    };
}

void ConfigBackend::scanUserConfigs()
{
    QSet<QString> existingPaths;
    QSet<QString> existingIds;
    for (const QVariant &v : m_configurations) {
        const QVariantMap m = v.toMap();
        existingIds.insert(m.value(QStringLiteral("id")).toString());
        const QString p = m.value(QStringLiteral("path")).toString();
        if (!p.isEmpty()) {
            const QString canon = QFileInfo(p).canonicalFilePath();
            existingPaths.insert(canon.isEmpty() ? QFileInfo(p).absoluteFilePath() : canon);
        }
    }

    const QString configHome = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    QDir rootDir(configHome);
    if (!rootDir.exists())
        return;

    QList<QVariantMap> discovered;
    constexpr int kMaxDiscovered = 80;

    auto tryRegister = [&](const QFileInfo &fi, const QString &appKey, const QString &displayName) {
        if (discovered.size() >= kMaxDiscovered)
            return;
        if (!isCandidateConfigFile(fi))
            return;
        const QString canon = fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath();
        if (existingPaths.contains(canon))
            return;
        const QVariantMap cfg = buildDiscoveredConfig(fi.absoluteFilePath(), appKey, displayName);
        if (cfg.isEmpty())
            return;
        const QString id = cfg.value(QStringLiteral("id")).toString();
        if (existingIds.contains(id))
            return;
        existingPaths.insert(canon);
        existingIds.insert(id);
        discovered.push_back(cfg);
    };

    // 1. Top-level files in ~/.config (e.g. meo-shellrc, kdeglobals, kwinrc, gamemode.ini)
    for (const QFileInfo &fi : rootDir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name)) {
        QString key = fi.completeBaseName();
        if (key.endsWith(QStringLiteral("rc")) && key.size() > 2)
            key.chop(2);
        tryRegister(fi, key, prettifyAppName(key));
    }

    // 2. First-level app directories in ~/.config/<app>/
    for (const QFileInfo &dirInfo : rootDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString appDirName = dirInfo.fileName();
        if (isIgnoredConfigDirName(appDirName))
            continue;
        QDir appDir(dirInfo.absoluteFilePath());
        int perAppCount = 0;
        for (const QFileInfo &fi : appDir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name)) {
            if (perAppCount >= 3)
                break;
            const int before = discovered.size();
            tryRegister(fi, appDirName, prettifyAppName(appDirName));
            if (discovered.size() > before)
                ++perAppCount;
        }
    }

    std::sort(discovered.begin(), discovered.end(), [](const QVariantMap &a, const QVariantMap &b) {
        const bool sa = a.value(QStringLiteral("supported")).toBool();
        const bool sb = b.value(QStringLiteral("supported")).toBool();
        if (sa != sb)
            return sa;
        return a.value(QStringLiteral("title")).toString().compare(b.value(QStringLiteral("title")).toString(), Qt::CaseInsensitive) < 0;
    });
    for (const QVariantMap &cfg : discovered) {
        m_configurations.push_back(cfg);
    }
}

QVariantList ConfigBackend::synthesizeSections(const QVariantMap &cfg) const
{
    const QString format = cfg.value(QStringLiteral("format")).toString();
    const QString content = readTextFile(cfg.value(QStringLiteral("path")).toString());
    if (content.isEmpty())
        return {};

    QVariantList sections;
    if (format == QLatin1String("json")) {
        const QJsonObject root = QJsonDocument::fromJson(content.toUtf8()).object();
        QVariantList generalFields;
        const QStringList topKeys = root.keys();
        for (const QString &k : topKeys) {
            const QJsonValue v = root.value(k);
            if (v.isBool()) {
                generalFields.push_back(QVariantMap{
                    {QStringLiteral("key"), k},
                    {QStringLiteral("type"), QStringLiteral("toggle")},
                    {QStringLiteral("label"), prettifyAppName(k)},
                    {QStringLiteral("description"), k},
                    {QStringLiteral("icon"), QStringLiteral("tune")},
                    {QStringLiteral("default"), v.toBool()},
                });
            } else if (v.isDouble() || v.isString()) {
                generalFields.push_back(QVariantMap{
                    {QStringLiteral("key"), k},
                    {QStringLiteral("type"), QStringLiteral("text")},
                    {QStringLiteral("valueKind"), v.isDouble() ? QStringLiteral("number") : QStringLiteral("string")},
                    {QStringLiteral("label"), prettifyAppName(k)},
                    {QStringLiteral("description"), k},
                    {QStringLiteral("icon"), QStringLiteral("edit")},
                    {QStringLiteral("default"), v.isDouble() ? QString::number(v.toDouble()) : v.toString()},
                });
            } else if (v.isObject()) {
                QVariantList subFields;
                const QJsonObject sub = v.toObject();
                for (const QString &sk : sub.keys()) {
                    const QJsonValue sv = sub.value(sk);
                    const QString dotKey = k + QLatin1Char('.') + sk;
                    if (sv.isBool()) {
                        subFields.push_back(QVariantMap{
                            {QStringLiteral("key"), dotKey},
                            {QStringLiteral("type"), QStringLiteral("toggle")},
                            {QStringLiteral("label"), prettifyAppName(sk)},
                            {QStringLiteral("description"), dotKey},
                            {QStringLiteral("icon"), QStringLiteral("tune")},
                            {QStringLiteral("default"), sv.toBool()},
                        });
                    } else if (sv.isDouble() || sv.isString()) {
                        subFields.push_back(QVariantMap{
                            {QStringLiteral("key"), dotKey},
                            {QStringLiteral("type"), QStringLiteral("text")},
                            {QStringLiteral("valueKind"), sv.isDouble() ? QStringLiteral("number") : QStringLiteral("string")},
                            {QStringLiteral("label"), prettifyAppName(sk)},
                            {QStringLiteral("description"), dotKey},
                            {QStringLiteral("icon"), QStringLiteral("edit")},
                            {QStringLiteral("default"), sv.isDouble() ? QString::number(sv.toDouble()) : sv.toString()},
                        });
                    }
                    if (subFields.size() >= 30)
                        break;
                }
                if (!subFields.isEmpty()) {
                    sections.push_back(QVariantMap{
                        {QStringLiteral("title"), prettifyAppName(k)},
                        {QStringLiteral("fields"), std::move(subFields)},
                    });
                }
            }
            if (generalFields.size() >= 40)
                break;
        }
        if (!generalFields.isEmpty()) {
            sections.prepend(QVariantMap{
                {QStringLiteral("title"), tr("General")},
                {QStringLiteral("fields"), std::move(generalFields)},
            });
        }
        return sections;
    }

    if (format == QLatin1String("ini") || format == QLatin1String("env")) {
        QMap<QString, QVariantList> grouped;
        QStringList sectionOrder;
        QString currentSection = tr("General");
        QSet<QString> seenKeys;
        int totalFields = 0;

        for (const QString &rawLine : content.split(QLatin1Char('\n'))) {
            if (totalFields >= 60)
                break;
            const QString line = rawLine.trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char(';')))
                continue;
            if (format == QLatin1String("ini") && line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
                currentSection = line.mid(1, line.size() - 2).trimmed();
                if (!sectionOrder.contains(currentSection))
                    sectionOrder.push_back(currentSection);
                continue;
            }
            const int eq = line.indexOf(QLatin1Char('='));
            if (eq <= 0)
                continue;
            const QString key = line.left(eq).trimmed();
            QString val = line.mid(eq + 1).trimmed();
            if (key.isEmpty() || seenKeys.contains(key))
                continue;
            seenKeys.insert(key);
            if (!sectionOrder.contains(currentSection))
                sectionOrder.push_back(currentSection);

            const bool isBool = (val.compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0
                                 || val.compare(QStringLiteral("false"), Qt::CaseInsensitive) == 0);
            const bool quoted = (val.size() >= 2 && val.startsWith(QLatin1Char('"')) && val.endsWith(QLatin1Char('"')));
            if (quoted)
                val = val.mid(1, val.size() - 2);

            QVariantMap field{
                {QStringLiteral("key"), key},
                {QStringLiteral("section"), currentSection == tr("General") ? QString() : currentSection},
                {QStringLiteral("label"), prettifyAppName(key)},
                {QStringLiteral("description"), key},
                {QStringLiteral("icon"), isBool ? QStringLiteral("tune") : QStringLiteral("edit")},
                {QStringLiteral("quoted"), quoted},
            };
            if (isBool && format == QLatin1String("ini")) {
                field.insert(QStringLiteral("type"), QStringLiteral("toggle"));
                field.insert(QStringLiteral("default"), val.compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0);
            } else {
                field.insert(QStringLiteral("type"), QStringLiteral("text"));
                field.insert(QStringLiteral("default"), val);
            }
            grouped[currentSection].push_back(std::move(field));
            ++totalFields;
        }
        for (const QString &sec : sectionOrder) {
            if (!grouped.value(sec).isEmpty()) {
                sections.push_back(QVariantMap{
                    {QStringLiteral("title"), sec},
                    {QStringLiteral("fields"), grouped.value(sec)},
                });
            }
        }
    }
    return sections;
}

bool ConfigBackend::hasAppConfig(const QString &appId, const QString &appName) const
{
    const QStringList tokens = normalizedAppTokens(appId, appName);
    if (tokens.isEmpty())
        return false;
    for (const QVariant &v : m_configurations) {
        const QVariantMap cfg = v.toMap();
        const QString id = cfg.value(QStringLiteral("id")).toString().toLower();
        const QString cfgAppId = cfg.value(QStringLiteral("appId")).toString().toLower();
        const QString title = cfg.value(QStringLiteral("title")).toString().toLower();
        const QString path = cfg.value(QStringLiteral("path")).toString().toLower();
        for (const QString &tok : tokens) {
            if (id == tok || id.startsWith(tok + QLatin1Char('.')) || cfgAppId == tok
                || title == tok || title.startsWith(tok + QStringLiteral(" "))
                || id == QStringLiteral("discovered:") + tok
                || id.startsWith(QStringLiteral("discovered:") + tok + QLatin1Char('_'))) {
                return true;
            }
            if (tok.size() >= 3
                && (path.contains(QLatin1Char('/') + tok + QLatin1Char('/'))
                    || path.endsWith(QLatin1Char('/') + tok + QStringLiteral("rc"))
                    || path.endsWith(QLatin1Char('/') + tok + QStringLiteral(".conf"))
                    || path.endsWith(QLatin1Char('/') + tok + QStringLiteral(".ini"))
                    || path.endsWith(QLatin1Char('/') + tok + QStringLiteral(".json")))) {
                return true;
            }
        }
    }
    return false;
}

QVariantMap ConfigBackend::openAppConfig(const QString &appId,
                                         const QString &appName,
                                         const QStringList &hintPaths)
{
    const QStringList tokens = normalizedAppTokens(appId, appName);
    const QString displayTitle = !appName.trimmed().isEmpty() ? appName.trimmed() : appId.trimmed();
    QStringList matchedIds;

    auto matchesEntry = [&](const QVariantMap &cfg) -> bool {
        const QString id = cfg.value(QStringLiteral("id")).toString().toLower();
        const QString cfgAppId = cfg.value(QStringLiteral("appId")).toString().toLower();
        const QString title = cfg.value(QStringLiteral("title")).toString().toLower();
        const QString path = cfg.value(QStringLiteral("path")).toString().toLower();
        for (const QString &tok : tokens) {
            if (id == tok || id.startsWith(tok + QLatin1Char('.')) || cfgAppId == tok
                || title == tok || title.startsWith(tok + QStringLiteral(" "))
                || id == QStringLiteral("discovered:") + tok
                || id.startsWith(QStringLiteral("discovered:") + tok + QLatin1Char('_'))) {
                return true;
            }
            if (!tok.isEmpty() && tok.size() >= 3
                && (path.contains(QLatin1Char('/') + tok + QLatin1Char('/'))
                    || path.endsWith(QLatin1Char('/') + tok + QStringLiteral("rc"))
                    || path.endsWith(QLatin1Char('/') + tok + QStringLiteral(".conf"))
                    || path.endsWith(QLatin1Char('/') + tok + QStringLiteral(".ini"))
                    || path.endsWith(QLatin1Char('/') + tok + QStringLiteral(".json")))) {
                return true;
            }
        }
        return false;
    };

    // 1. Check curated schemas first, then already-discovered configs.
    for (const QVariant &v : m_configurations) {
        const QVariantMap cfg = v.toMap();
        if (matchesEntry(cfg))
            matchedIds.push_back(cfg.value(QStringLiteral("id")).toString());
    }

    // 2. If hintPaths were passed (e.g. from OmniStore) or nothing matched yet, probe disk on demand.
    QSet<QString> existingPaths;
    for (const QVariant &v : m_configurations) {
        const QString p = v.toMap().value(QStringLiteral("path")).toString();
        if (!p.isEmpty())
            existingPaths.insert(QFileInfo(p).absoluteFilePath());
    }

    QStringList probeTargets = hintPaths;
    const QString configHome = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    for (const QString &tok : tokens) {
        probeTargets << (configHome + QLatin1Char('/') + tok)
                     << (configHome + QLatin1Char('/') + tok + QStringLiteral("rc"))
                     << (configHome + QLatin1Char('/') + tok + QStringLiteral(".conf"))
                     << (configHome + QLatin1Char('/') + tok + QStringLiteral(".ini"))
                     << (configHome + QLatin1Char('/') + tok + QStringLiteral(".json"))
                     << (QStringLiteral("/etc/") + tok + QStringLiteral(".conf"))
                     << (QStringLiteral("/etc/") + tok);
    }

    bool added = false;
    for (const QString &rawTarget : probeTargets) {
        const QFileInfo target(expandSchemaPath(rawTarget));
        if (!target.exists())
            continue;
        QList<QFileInfo> files;
        if (target.isFile()) {
            files.push_back(target);
        } else if (target.isDir()) {
            QDir d(target.absoluteFilePath());
            for (const QFileInfo &fi : d.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name)) {
                if (files.size() >= 4)
                    break;
                if (isCandidateConfigFile(fi))
                    files.push_back(fi);
            }
        }
        for (const QFileInfo &fi : files) {
            if (!isCandidateConfigFile(fi))
                continue;
            const QString absPath = fi.absoluteFilePath();
            if (existingPaths.contains(absPath)) {
                for (const QVariant &v : m_configurations) {
                    const QVariantMap m = v.toMap();
                    if (QFileInfo(m.value(QStringLiteral("path")).toString()).absoluteFilePath() == absPath) {
                        const QString existingId = m.value(QStringLiteral("id")).toString();
                        if (!matchedIds.contains(existingId))
                            matchedIds.push_back(existingId);
                    }
                }
                continue;
            }
            const QString appKey = !tokens.isEmpty() ? tokens.first() : fi.completeBaseName().toLower();
            const QVariantMap cfg = buildDiscoveredConfig(absPath, appKey, displayTitle);
            if (!cfg.isEmpty()) {
                existingPaths.insert(absPath);
                m_configurations.push_back(cfg);
                matchedIds.push_back(cfg.value(QStringLiteral("id")).toString());
                added = true;
            }
        }
    }

    if (added) {
        ++m_revision;
        Q_EMIT changed();
    }

    if (!matchedIds.isEmpty()) {
        return QVariantMap{
            {QStringLiteral("found"), true},
            {QStringLiteral("id"), matchedIds.first()},
            {QStringLiteral("ids"), matchedIds},
            {QStringLiteral("appName"), displayTitle},
        };
    }

    return QVariantMap{
        {QStringLiteral("found"), false},
        {QStringLiteral("appId"), appId},
        {QStringLiteral("appName"), displayTitle},
        {QStringLiteral("message"),
         tr("No editable configuration files were found for %1 in ~/.config or /etc. Some apps store settings only in a database or only create config files after first launch.")
             .arg(displayTitle.isEmpty() ? tr("this application") : displayTitle)},
    };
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

QVariantList ConfigBackend::schemaSections(const QString &id) const
{
    const QVariantMap cfg = configuration(id);
    if (cfg.isEmpty() || !cfg.value(QStringLiteral("supported")).toBool())
        return {};
    const QVariantList explicitSections = cfg.value(QStringLiteral("sections")).toList();
    if (!explicitSections.isEmpty())
        return explicitSections;
    if (cfg.value(QStringLiteral("source")).toString() == QLatin1String("discovered"))
        return synthesizeSections(cfg);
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
    const QVariantMap meta = configuration(id);
    QVariantMap values;
    if (meta.isEmpty() || !meta.value(QStringLiteral("supported")).toBool())
        return values;

    const QString format = meta.value(QStringLiteral("format")).toString();
    const QString content = readTextFile(meta.value(QStringLiteral("path")).toString());
    const QJsonObject jsonRoot = (format == QLatin1String("json"))
        ? QJsonDocument::fromJson(content.toUtf8()).object()
        : QJsonObject{};

    for (const QVariant &secVar : schemaSections(id)) {
        for (const QVariant &fldVar : secVar.toMap().value(QStringLiteral("fields")).toList()) {
            const QVariantMap f = fldVar.toMap();
            const QString key = f.value(QStringLiteral("key")).toString();
            const QString type = f.value(QStringLiteral("type")).toString();
            const QString mode = f.value(QStringLiteral("mode")).toString();
            const QVariant defVal = f.value(QStringLiteral("default"));

            if (format == QLatin1String("json")) {
                const QJsonValue jv = readJsonPath(jsonRoot, key);
                if (jv.isUndefined() || jv.isNull())
                    values.insert(key, defVal);
                else if (type == QLatin1String("toggle"))
                    values.insert(key, jv.toBool(defVal.toBool()));
                else if (type == QLatin1String("slider"))
                    values.insert(key, jv.toInt(defVal.toInt()));
                else if (jv.isDouble())
                    values.insert(key, QString::number(jv.toDouble()));
                else
                    values.insert(key, jv.toString(defVal.toString()));
            } else if (format == QLatin1String("ini")) {
                if (mode == QLatin1String("ini-section")) {
                    const QString sec = f.value(QStringLiteral("section"), key).toString();
                    const QRegularExpression re(QStringLiteral("(?m)^\\s*\\[%1\\]\\s*$").arg(QRegularExpression::escape(sec)));
                    values.insert(key, re.match(content).hasMatch());
                } else if (mode == QLatin1String("ini-flag")) {
                    const QRegularExpression re(QStringLiteral("(?m)^\\s*%1\\s*$").arg(QRegularExpression::escape(key)));
                    values.insert(key, re.match(content).hasMatch());
                } else {
                    const QRegularExpression re(QStringLiteral("(?m)^\\s*%1\\s*=\\s*(.*)$").arg(QRegularExpression::escape(key)));
                    const auto m = re.match(content);
                    if (!m.hasMatch())
                        values.insert(key, defVal);
                    else if (type == QLatin1String("slider"))
                        values.insert(key, std::clamp(m.captured(1).trimmed().toInt(), f.value(QStringLiteral("min"), 0).toInt(), f.value(QStringLiteral("max"), 100).toInt()));
                    else if (type == QLatin1String("toggle"))
                        values.insert(key, m.captured(1).trimmed().compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0 || m.captured(1).trimmed() == QLatin1String("1"));
                    else
                        values.insert(key, m.captured(1).trimmed());
                }
            } else if (format == QLatin1String("env")) {
                const QRegularExpression re(QStringLiteral("(?m)^\\s*%1=(.*)$").arg(QRegularExpression::escape(key)));
                const auto m = re.match(content);
                if (!m.hasMatch()) {
                    values.insert(key, defVal);
                } else {
                    QString raw = m.captured(1).trimmed();
                    if (raw.size() >= 2 && raw.startsWith(QLatin1Char('"')) && raw.endsWith(QLatin1Char('"')))
                        raw = raw.mid(1, raw.size() - 2);
                    if (type == QLatin1String("slider"))
                        values.insert(key, std::clamp(raw.toInt(), f.value(QStringLiteral("min"), 0).toInt(), f.value(QStringLiteral("max"), 100).toInt()));
                    else
                        values.insert(key, raw);
                }
            } else if (format == QLatin1String("modprobe")) {
                values.insert(key, content.contains(key + QStringLiteral("=1")));
            }
        }
    }
    return values;
}

QString ConfigBackend::composeFromFields(const QString &id, const QVariantMap &fields) const
{
    const QVariantMap meta = configuration(id);
    if (meta.isEmpty() || !meta.value(QStringLiteral("supported")).toBool())
        return {};

    const QString format = meta.value(QStringLiteral("format")).toString();
    QString content = readTextFile(meta.value(QStringLiteral("path")).toString());

    const QVariantList sections = schemaSections(id);

    if (format == QLatin1String("json")) {
        QJsonObject obj = QJsonDocument::fromJson(content.toUtf8()).object();
        for (const QVariant &secVar : sections) {
            for (const QVariant &fldVar : secVar.toMap().value(QStringLiteral("fields")).toList()) {
                const QVariantMap f = fldVar.toMap();
                const QString key = f.value(QStringLiteral("key")).toString();
                const QString type = f.value(QStringLiteral("type")).toString();
                const QVariant val = fields.contains(key) ? fields.value(key) : f.value(QStringLiteral("default"));
                QJsonValue jv;
                if (type == QLatin1String("toggle")) {
                    jv = val.toBool();
                } else if (type == QLatin1String("slider")) {
                    jv = val.toInt();
                } else if (f.value(QStringLiteral("valueKind")).toString() == QLatin1String("number")) {
                    bool ok = false;
                    const double num = val.toString().toDouble(&ok);
                    jv = ok ? QJsonValue(num) : QJsonValue(val.toString());
                } else {
                    jv = val.toString();
                }
                obj = writeJsonPath(obj, key.split(QLatin1Char('.'), Qt::SkipEmptyParts), 0, jv);
            }
        }
        return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    }

    if (format == QLatin1String("modprobe")) {
        const QString mod = meta.value(QStringLiteral("module"), QStringLiteral("nvidia_drm")).toString();
        QStringList opts;
        for (const QVariant &secVar : sections) {
            for (const QVariant &fldVar : secVar.toMap().value(QStringLiteral("fields")).toList()) {
                const QVariantMap f = fldVar.toMap();
                const QString key = f.value(QStringLiteral("key")).toString();
                if (fields.value(key, f.value(QStringLiteral("default"))).toBool())
                    opts << (key + QStringLiteral("=1"));
            }
        }
        return opts.isEmpty() ? QStringLiteral("# Managed by Meo Settings\n")
                              : QStringLiteral("options %1 %2\n").arg(mod, opts.join(QLatin1Char(' ')));
    }

    for (const QVariant &secVar : sections) {
        for (const QVariant &fldVar : secVar.toMap().value(QStringLiteral("fields")).toList()) {
            const QVariantMap f = fldVar.toMap();
            const QString key = f.value(QStringLiteral("key")).toString();
            const QString type = f.value(QStringLiteral("type")).toString();
            const QString mode = f.value(QStringLiteral("mode")).toString();
            const QString sec = f.value(QStringLiteral("section")).toString();
            const QVariant val = fields.contains(key) ? fields.value(key) : f.value(QStringLiteral("default"));

            if (format == QLatin1String("ini")) {
                if (mode == QLatin1String("ini-section")) {
                    const bool enabled = val.toBool();
                    const QString targetSec = sec.isEmpty() ? key : sec;
                    const QString incLine = f.value(QStringLiteral("includeLine")).toString();
                    QStringList lines = content.split(QLatin1Char('\n'));
                    bool found = false;
                    for (int i = 0; i < lines.size(); ++i) {
                        const QString t = lines[i].trimmed();
                        if (t == QStringLiteral("[%1]").arg(targetSec) || t == QStringLiteral("#[%1]").arg(targetSec)) {
                            found = true;
                            lines[i] = enabled ? QStringLiteral("[%1]").arg(targetSec) : QStringLiteral("#[%1]").arg(targetSec);
                            if (!incLine.isEmpty() && i + 1 < lines.size() && lines[i + 1].contains(QLatin1String("Include"))) {
                                lines[i + 1] = enabled ? incLine : (QStringLiteral("#") + incLine);
                            }
                            break;
                        }
                    }
                    if (!found && enabled) {
                        lines << QString() << QStringLiteral("[%1]").arg(targetSec);
                        if (!incLine.isEmpty())
                            lines << incLine;
                    }
                    content = lines.join(QLatin1Char('\n'));
                } else if (mode == QLatin1String("ini-flag")) {
                    content = setOrToggleIniFlag(content, key, val.toBool(), sec);
                } else {
                    const QString textVal = (type == QLatin1String("slider"))
                        ? QString::number(val.toInt())
                        : (type == QLatin1String("toggle") ? (val.toBool() ? QStringLiteral("true") : QStringLiteral("false")) : val.toString());
                    content = setKeyValueLine(content, key, textVal, QStringLiteral(" = "), sec);
                }
            } else if (format == QLatin1String("env")) {
                QString textVal = (type == QLatin1String("slider")) ? QString::number(val.toInt()) : val.toString();
                if (f.value(QStringLiteral("quoted")).toBool())
                    textVal = QStringLiteral("\"%1\"").arg(textVal);
                content = setKeyValueLine(content, key, textVal, QStringLiteral("="), QString());
            }
        }
    }
    return content;
}

QVariantMap ConfigBackend::validate(const QString &id, const QString &content) const
{
    const auto item = configuration(id);
    if (item.isEmpty()) {
        return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), tr("Unknown configuration provider.")}};
    }
    if (!item.value(QStringLiteral("supported")).toBool()
        && item.value(QStringLiteral("source")).toString() != QLatin1String("discovered")) {
        return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), item.value(QStringLiteral("unsupportedReason")).toString()}};
    }
    if (content.contains(QChar::Null) || content.size() > 64 * 1024) {
        return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), tr("Configuration text is not safe to submit.")}};
    }
    if (id == QLatin1String("nvidia.modprobe") && content.contains(QLatin1String("install "))) {
        return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), tr("Meo-managed NVIDIA configuration cannot define executable install hooks.")}};
    }
    if (item.value(QStringLiteral("format")).toString() == QLatin1String("json")) {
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

bool ConfigBackend::writeFilePrivileged(const QString &path, const QString &content, const QString &postApplyHook)
{
    const bool alreadyRoot = (::geteuid() == 0);
    const QString pkexec = alreadyRoot ? QString() : QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    if (!alreadyRoot && pkexec.isEmpty()) {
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
    if (postApplyHook == QLatin1String("grub-mkconfig")) {
        script += QStringLiteral(" && if command -v grub-mkconfig >/dev/null 2>&1; then grub-mkconfig -o /boot/grub/grub.cfg; fi");
    }
    QProcess proc;
    if (alreadyRoot) {
        proc.start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), script, QStringLiteral("meo-config-apply"), tmp.fileName(), path});
    } else {
        proc.start(pkexec, {QStringLiteral("/bin/sh"), QStringLiteral("-c"), script, QStringLiteral("meo-config-apply"), tmp.fileName(), path});
    }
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
        if (!writeFilePrivileged(path, content, item.value(QStringLiteral("postApplyHook")).toString())) {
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
    } else if (::geteuid() == 0) {
        proc.start(systemctl, {action, unit});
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

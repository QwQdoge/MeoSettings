#include "updatesbackend.h"
#include "processcleanup.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>
#include <utility>

namespace
{
constexpr qsizetype kMaximumOutputBytes = 2 * 1024 * 1024;
constexpr int kMaximumUpdates = 256;
constexpr int kStageTimeoutMs = 15'000;
constexpr auto kMeoReleaseCatalog = "/usr/share/meo-release/package-catalog.json";
constexpr auto kPacmanSyncDirectory = "/var/lib/pacman/sync";

const QRegularExpression kPackageNameExpression(
    QStringLiteral("^[A-Za-z0-9@._+:-]{1,128}$"));
const QRegularExpression kUpdateLineExpression(
    QStringLiteral("^([A-Za-z0-9@._+:-]+)\\s+([^\\s]+)\\s+->\\s+([^\\s]+)\\s*$"));
QString safeText(const QString &value, const int maximum)
{
    const QString trimmed = value.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > maximum
        || std::any_of(trimmed.cbegin(), trimmed.cend(), [](const QChar character) {
               return character.isNull() || character.category() == QChar::Other_Control;
           })) {
        return {};
    }
    return trimmed;
}

bool isKdePackage(const QString &name)
{
    static const QStringList prefixes{
        QStringLiteral("plasma-"), QStringLiteral("kde-"), QStringLiteral("kf6-"),
        QStringLiteral("kcm"), QStringLiteral("kwin"), QStringLiteral("kirigami"),
        QStringLiteral("breeze"), QStringLiteral("discover"), QStringLiteral("dolphin"),
        QStringLiteral("konsole"), QStringLiteral("ark"), QStringLiteral("okular"),
        QStringLiteral("spectacle"), QStringLiteral("sddm-kcm"), QStringLiteral("kglobalaccel"),
        QStringLiteral("kservice"), QStringLiteral("kconfig"), QStringLiteral("kpackage"),
        QStringLiteral("kio"), QStringLiteral("baloo"), QStringLiteral("oxygen"),
    };
    const QString normalized = name.toCaseFolded();
    return std::any_of(prefixes.cbegin(), prefixes.cend(), [&normalized](const QString &prefix) {
        return normalized.startsWith(prefix);
    });
}

bool isMeoRepository(const QString &repository)
{
    const QString normalized = repository.toCaseFolded();
    return normalized == QLatin1String("meo") || normalized == QLatin1String("meo-beta");
}

bool isDistributionRepository(const QString &repository)
{
    static const QStringList names{
        QStringLiteral("core"), QStringLiteral("extra"), QStringLiteral("multilib"),
        QStringLiteral("core-testing"), QStringLiteral("extra-testing"),
        QStringLiteral("multilib-testing"), QStringLiteral("testing"),
        QStringLiteral("cachyos"), QStringLiteral("cachyos-v3"),
        QStringLiteral("cachyos-v4"), QStringLiteral("cachyos-core-v3"),
        QStringLiteral("cachyos-extra-v3"), QStringLiteral("cachyos-core-v4"),
        QStringLiteral("cachyos-extra-v4"),
    };
    return names.contains(repository.toCaseFolded());
}

QString repositoryKind(const QString &repository)
{
    if (isMeoRepository(repository)) {
        return QStringLiteral("meo");
    }
    return isDistributionRepository(repository) ? QStringLiteral("system") : QStringLiteral("custom");
}

QString repositoryDescription(const QString &kind)
{
    if (kind == QLatin1String("meo")) {
        return QObject::tr("Meo repository");
    }
    if (kind == QLatin1String("custom")) {
        return QObject::tr("Custom configured repository");
    }
    return QObject::tr("Distribution repository");
}

QProcessEnvironment cLocaleEnvironment()
{
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C"));
    return environment;
}

QString valueAfterColon(const QString &line, const QString &label)
{
    if (!line.startsWith(label)) {
        return {};
    }
    const int separator = line.indexOf(QLatin1Char(':'));
    if (separator < 0) {
        return {};
    }
    return safeText(line.mid(separator + 1), 256);
}
} // namespace

QVariantMap SystemUpdatesContract::parsePacmanUpdateLine(const QString &line)
{
    const auto match = kUpdateLineExpression.match(line);
    if (!match.hasMatch()) {
        return {};
    }
    const QString packageName = safeText(match.captured(1), 128);
    const QString installedVersion = safeText(match.captured(2), 256);
    const QString availableVersion = safeText(match.captured(3), 256);
    if (packageName.isEmpty() || installedVersion.isEmpty() || availableVersion.isEmpty()
        || !kPackageNameExpression.match(packageName).hasMatch()) {
        return {};
    }
    return {
        {QStringLiteral("id"), packageName},
        {QStringLiteral("name"), packageName},
        {QStringLiteral("installedVersion"), installedVersion},
        {QStringLiteral("availableVersion"), availableVersion},
    };
}

QVariantMap SystemUpdatesContract::syncInfoForPackage(const QByteArray &output, const QString &packageName)
{
    const QString wanted = safeText(packageName, 128);
    if (wanted.isEmpty()) {
        return {};
    }

    QString currentName;
    QString currentRepository;
    const auto flushRecord = [&]() -> QVariantMap {
        if (currentName == wanted && !currentRepository.isEmpty()) {
            return {{QStringLiteral("name"), currentName},
                    {QStringLiteral("repository"), currentRepository}};
        }
        return {};
    };
    const auto lines = QString::fromUtf8(output).split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty()) {
            const QVariantMap record = flushRecord();
            if (!record.isEmpty()) {
                return record;
            }
            currentName.clear();
            currentRepository.clear();
            continue;
        }
        const QString name = valueAfterColon(line, QStringLiteral("Name"));
        if (!name.isEmpty()) {
            const QVariantMap record = flushRecord();
            if (!record.isEmpty()) {
                return record;
            }
            currentName = name;
            continue;
        }
        const QString repository = valueAfterColon(line, QStringLiteral("Repository"));
        if (!repository.isEmpty()) {
            currentRepository = repository;
        }
    }
    return flushRecord();
}

QStringList SystemUpdatesContract::officialPackageNames(const QByteArray &catalog)
{
    const QJsonDocument document = QJsonDocument::fromJson(catalog);
    if (!document.isObject()) {
        return {};
    }
    const QJsonObject object = document.object();
    const double version = object.value(QStringLiteral("schemaVersion")).toDouble(-1);
    QStringList candidates;
    if (version == 1 && object.value(QStringLiteral("packages")).isObject()) {
        // Current meo-release publishes a unified package map, not the older
        // compact officialPackages list from the release branch.
        const QJsonObject packages = object.value(QStringLiteral("packages")).toObject();
        for (auto entry = packages.begin(); entry != packages.end(); ++entry) {
            if (!entry.value().isObject()) {
                return {};
            }
            candidates.push_back(entry.key());
        }
    } else if (version == 2 && object.value(QStringLiteral("officialPackages")).isArray()) {
        for (const QJsonValue &entry : object.value(QStringLiteral("officialPackages")).toArray()) {
            if (!entry.isString()) {
                return {};
            }
            candidates.push_back(entry.toString());
        }
    } else {
        return {};
    }
    if (candidates.isEmpty() || candidates.size() > 4096) {
        return {};
    }
    QStringList names;
    for (const QString &entry : candidates) {
        const QString name = safeText(entry, 128).toCaseFolded();
        if (!kPackageNameExpression.match(name).hasMatch() || names.contains(name)) {
            return {};
        }
        names.push_back(name);
    }
    return names;
}

QString SystemUpdatesContract::channelForRepositories(const QStringList &repositories)
{
    const int betaIndex = repositories.indexOf(QStringLiteral("meo-beta"));
    const int stableIndex = repositories.indexOf(QStringLiteral("meo"));
    if (betaIndex >= 0) {
        return stableIndex >= 0 && betaIndex < stableIndex ? QStringLiteral("beta")
                                                            : QStringLiteral("invalid");
    }
    return stableIndex >= 0 ? QStringLiteral("stable") : QStringLiteral("unconfigured");
}

QString SystemUpdatesContract::updateFamily(const QString &packageName, const QString &repository,
                                             const QStringList &foreignPackages,
                                             const QStringList &configuredRepositories,
                                             const QStringList &officialPackages)
{
    const QString name = packageName.toCaseFolded();
    const QString sourceRepository = repository.toCaseFolded();
    if (officialPackages.contains(name) && isMeoRepository(sourceRepository)) {
        return QStringLiteral("meo");
    }
    if (foreignPackages.contains(name)) {
        return QStringLiteral("aur");
    }
    if (isKdePackage(name)) {
        return QStringLiteral("kde");
    }
    if (!sourceRepository.isEmpty() && configuredRepositories.contains(sourceRepository)
        && isCustomRepository(sourceRepository)) {
        return QStringLiteral("custom");
    }
    return QStringLiteral("system");
}

bool SystemUpdatesContract::isCustomRepository(const QString &repository)
{
    return !repository.isEmpty() && !isDistributionRepository(repository)
        && !isMeoRepository(repository);
}

QVariantMap SystemUpdatesContract::parseSharedUpdateState(const QByteArray &payload)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return {};
    }
    const QJsonObject object = document.object();
    if (object.value(QStringLiteral("schema")).toString() != QLatin1String("org.meo.update-state")
        || object.value(QStringLiteral("version")).toInt() != 1
        || !object.value(QStringLiteral("sources")).isObject()
        || !object.value(QStringLiteral("updates")).isArray()) {
        return {};
    }
    const int count = object.value(QStringLiteral("count")).toInt(-1);
    if (count < 0 || count != object.value(QStringLiteral("updates")).toArray().size()) {
        return {};
    }
    QVariantList sources;
    const QJsonObject sourceCounts = object.value(QStringLiteral("sources")).toObject();
    for (auto iterator = sourceCounts.constBegin(); iterator != sourceCounts.constEnd(); ++iterator) {
        const QString sourceId = safeText(iterator.key(), 128);
        const int sourceCount = iterator.value().toInt(-1);
        if (sourceId.isEmpty() || sourceCount < 0) {
            return {};
        }
        sources.push_back(QVariantMap{{QStringLiteral("id"), sourceId},
                                      {QStringLiteral("count"), sourceCount}});
    }
    return {{QStringLiteral("count"), count},
            {QStringLiteral("checkedAt"), safeText(object.value(QStringLiteral("checked_at")).toString(), 128)},
            {QStringLiteral("sources"), sources}};
}

UpdatesBackend::UpdatesBackend(QObject *parent)
    : BackendBase(parent)
    , m_process(new QProcess(this))
    , m_timeoutTimer(new QTimer(this))
{
    m_timeoutTimer->setSingleShot(true);
    m_process->setProcessChannelMode(QProcess::SeparateChannels);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &UpdatesBackend::captureStandardOutput);
    connect(m_process, &QProcess::readyReadStandardError, this, &UpdatesBackend::discardStandardError);
    connect(m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            &UpdatesBackend::finishStage);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        if (m_operationActive) {
            finishWithError(tr("The package metadata inspector could not be started."));
        }
    });
    connect(m_timeoutTimer, &QTimer::timeout, this, &UpdatesBackend::stageTimedOut);
    // Keep construction cheap. Reading update candidates can launch a chain of
    // helpers with a 15-second timeout per stage, so only probe local
    // capabilities here. The Updates page requests the snapshot after it has
    // painted its shell.
    updateRuntimeAvailability();
    updateCachedMetadataTimestamp();
    setAvailable(pacmanAvailable());
}

QVariantList UpdatesBackend::updates() const { return m_updates; }
QVariantList UpdatesBackend::configuredRepositories() const { return m_configuredRepositories; }
QString UpdatesBackend::updateChannel() const { return m_updateChannel; }
QVariantList UpdatesBackend::aurUpdates() const { return m_aurUpdates; }
QVariantList UpdatesBackend::flatpakUpdates() const { return m_flatpakUpdates; }
QVariantList UpdatesBackend::firmwareUpdates() const { return m_firmwareUpdates; }
QString UpdatesBackend::cachedMetadataTimestamp() const { return m_cachedMetadataTimestamp; }
QString UpdatesBackend::installStatus() const { return m_installStatus; }

QVariantList UpdatesBackend::integratedSources() const
{
    QVariantList list;
    list.push_back(QVariantMap{
        {QStringLiteral("id"), QStringLiteral("system")},
        {QStringLiteral("title"), tr("System & Meo packages")},
        {QStringLiteral("tool"), orchestratorAvailable() ? QStringLiteral("meo-update + pacman") : QStringLiteral("pacman")},
        {QStringLiteral("icon"), QStringLiteral("system_update")},
        {QStringLiteral("available"), pacmanAvailable()},
        {QStringLiteral("count"), updateCount()},
        {QStringLiteral("statusText"), !pacmanAvailable()
                                           ? tr("Not installed")
                                           : (updateCount() > 0 ? tr("%n update(s) ready", "", updateCount())
                                                                : tr("Up to date"))},
    });
    list.push_back(QVariantMap{
        {QStringLiteral("id"), QStringLiteral("flatpak")},
        {QStringLiteral("title"), tr("Flatpak applications")},
        {QStringLiteral("tool"), QStringLiteral("flatpak")},
        {QStringLiteral("icon"), QStringLiteral("apps")},
        {QStringLiteral("available"), flatpakAvailable()},
        {QStringLiteral("count"), flatpakUpdateCount()},
        {QStringLiteral("statusText"), !flatpakAvailable()
                                           ? tr("Not installed")
                                           : (flatpakUpdateCount() > 0 ? tr("%n update(s) ready", "", flatpakUpdateCount())
                                                                       : tr("Up to date"))},
    });
    list.push_back(QVariantMap{
        {QStringLiteral("id"), QStringLiteral("firmware")},
        {QStringLiteral("title"), tr("Device firmware")},
        {QStringLiteral("tool"), QStringLiteral("fwupd")},
        {QStringLiteral("icon"), QStringLiteral("memory")},
        {QStringLiteral("available"), fwupdAvailable()},
        {QStringLiteral("count"), firmwareUpdateCount()},
        {QStringLiteral("statusText"), !fwupdAvailable()
                                           ? tr("Not installed")
                                           : (firmwareUpdateCount() > 0 ? tr("%n update(s) ready", "", firmwareUpdateCount())
                                                                        : tr("Up to date"))},
    });
    list.push_back(QVariantMap{
        {QStringLiteral("id"), QStringLiteral("aur")},
        {QStringLiteral("title"), tr("AUR community packages")},
        {QStringLiteral("tool"), aurHelperAvailable() ? QFileInfo(m_aurHelperPath).fileName() : QStringLiteral("paru / yay")},
        {QStringLiteral("icon"), QStringLiteral("extension")},
        {QStringLiteral("available"), aurHelperAvailable()},
        {QStringLiteral("count"), aurUpdateCount()},
        {QStringLiteral("statusText"), !aurHelperAvailable()
                                           ? tr("Not installed")
                                           : (!m_hasAurSnapshot
                                                  ? tr("On-demand check")
                                                  : (aurUpdateCount() > 0 ? tr("%n update(s) ready", "", aurUpdateCount())
                                                                          : tr("Up to date")))},
    });
    return list;
}

QString UpdatesBackend::summary() const
{
    if (!pacmanAvailable() && !flatpakAvailable() && !fwupdAvailable()) {
        return tr("No supported update tools are installed");
    }
    if (m_installing) {
        return m_installStatus.isEmpty() ? tr("Installing updates…") : m_installStatus;
    }
    if (m_operationActive && !m_checkingAur) {
        return m_checkingOnline ? tr("Checking all update sources…")
                                : tr("Refreshing update status…");
    }
    if (!m_hasNativeSnapshot) {
        return tr("Ready to check for updates");
    }
    const int total = totalUpdateCount();
    if (total == 0) {
        return tr("You’re up to date");
    }
    return tr("%n update(s) available across your system", "", total);
}

QString UpdatesBackend::aurSummary() const
{
    if (!aurHelperAvailable()) {
        return tr("No supported AUR helper is installed");
    }
    if (m_checkingAur) {
        return tr("Checking AUR update candidates");
    }
    if (!m_hasAurSnapshot) {
        return tr("AUR updates have not been checked in this Settings session");
    }
    if (m_aurUpdates.isEmpty()) {
        return tr("No AUR update candidates were reported");
    }
    return tr("%n AUR update candidate(s)", "", m_aurUpdates.size());
}

int UpdatesBackend::updateCount() const { return m_updates.size(); }
int UpdatesBackend::flatpakUpdateCount() const { return m_flatpakUpdates.size(); }
int UpdatesBackend::firmwareUpdateCount() const { return m_firmwareUpdates.size(); }
int UpdatesBackend::totalUpdateCount() const
{
    return m_updates.size() + m_flatpakUpdates.size() + m_firmwareUpdates.size() + m_aurUpdates.size();
}
int UpdatesBackend::meoUpdateCount() const { return m_meoUpdateCount; }
int UpdatesBackend::kdeUpdateCount() const { return m_kdeUpdateCount; }
int UpdatesBackend::systemUpdateCount() const { return m_systemUpdateCount; }
int UpdatesBackend::customRepositoryUpdateCount() const { return m_customRepositoryUpdateCount; }
int UpdatesBackend::aurUpdateCount() const { return m_aurUpdates.size(); }
bool UpdatesBackend::pacmanAvailable() const { return !m_pacmanPath.isEmpty(); }
bool UpdatesBackend::flatpakAvailable() const { return !m_flatpakPath.isEmpty(); }
bool UpdatesBackend::fwupdAvailable() const { return !m_fwupdmgrPath.isEmpty(); }
bool UpdatesBackend::aurHelperAvailable() const { return !m_aurHelperPath.isEmpty(); }
bool UpdatesBackend::checkingAur() const { return m_checkingAur; }
bool UpdatesBackend::checkingOnline() const { return m_checkingOnline; }
bool UpdatesBackend::installing() const { return m_installing; }
bool UpdatesBackend::canCheckOnline() const
{
    return orchestratorAvailable() || flatpakAvailable() || fwupdAvailable() || pacmanAvailable();
}
bool UpdatesBackend::canInstallUpdates() const
{
    return orchestratorAvailable()
        || (flatpakAvailable() && !m_flatpakUpdates.isEmpty())
        || (fwupdAvailable() && !m_firmwareUpdates.isEmpty());
}
bool UpdatesBackend::orchestratorAvailable() const { return !m_orchestratorPath.isEmpty(); }
int UpdatesBackend::orchestratedUpdateCount() const { return m_orchestratedUpdateCount; }
QString UpdatesBackend::orchestratorCheckedAt() const { return m_orchestratorCheckedAt; }
QVariantList UpdatesBackend::orchestratorSources() const { return m_orchestratorSources; }

void UpdatesBackend::refresh()
{
    if (m_operationActive) {
        return;
    }
    updateRuntimeAvailability();
    updateCachedMetadataTimestamp();
    clearError();
    if (!pacmanAvailable()) {
        setAvailable(false);
        setError(tr("Pacman is not installed, so system package metadata cannot be inspected."));
        Q_EMIT changed();
        return;
    }
    m_candidatePackageNames.clear();
    m_foreignPackageNames.clear();
    m_updates.clear();
    m_flatpakUpdates.clear();
    m_firmwareUpdates.clear();
    m_meoUpdateCount = 0;
    m_kdeUpdateCount = 0;
    m_systemUpdateCount = 0;
    m_customRepositoryUpdateCount = 0;
    m_orchestratedUpdateCount = 0;
    m_orchestratorCheckedAt.clear();
    m_orchestratorSources.clear();
    m_checkingAur = false;
    m_checkingOnline = false;
    m_installing = false;
    setAvailable(true);
    loadOfficialPackageNames();
    if (orchestratorAvailable()) {
        startStage(Stage::SharedState, m_orchestratorPath, {QStringLiteral("status")});
        return;
    }
    // Only pacman's resolved Include ordering can establish a channel.
    if (!m_pacmanConfPath.isEmpty()) {
        startStage(Stage::ConfiguredRepositories, m_pacmanConfPath,
                   {QStringLiteral("--repo-list")});
        return;
    }
    setConfiguredRepositoryNames({}, false);
    startStage(Stage::NativeUpdates, m_pacmanPath, {QStringLiteral("-Qu")});
}

void UpdatesBackend::checkAllUpdates()
{
    if (m_operationActive) {
        return;
    }
    updateRuntimeAvailability();
    loadOfficialPackageNames();
    updateCachedMetadataTimestamp();
    clearError();
    m_installStatus.clear();
    if (!canCheckOnline()) {
        setError(tr("No supported update tools are installed."));
        Q_EMIT changed();
        return;
    }
    m_updates.clear();
    m_flatpakUpdates.clear();
    m_firmwareUpdates.clear();
    m_candidatePackageNames.clear();
    m_foreignPackageNames.clear();
    m_meoUpdateCount = 0;
    m_kdeUpdateCount = 0;
    m_systemUpdateCount = 0;
    m_customRepositoryUpdateCount = 0;
    m_checkingAur = false;
    m_checkingOnline = true;
    m_installing = false;
    if (orchestratorAvailable()) {
        startStage(Stage::OrchestratorCheck, m_orchestratorPath, {QStringLiteral("check")}, 90000);
        return;
    }
    if (!m_pacmanConfPath.isEmpty()) {
        startStage(Stage::ConfiguredRepositories, m_pacmanConfPath, {QStringLiteral("--repo-list")});
        return;
    }
    if (pacmanAvailable()) {
        setConfiguredRepositoryNames({}, false);
        startStage(Stage::NativeUpdates, m_pacmanPath, {QStringLiteral("-Qu")});
        return;
    }
    advanceAfterNativeUpdates();
}

void UpdatesBackend::installAllUpdates()
{
    if (m_operationActive) {
        return;
    }
    updateRuntimeAvailability();
    clearError();
    if (!canInstallUpdates()) {
        setError(tr("Unified update installation requires meo-update (OmniStore), Flatpak, or fwupd."));
        Q_EMIT changed();
        return;
    }
    m_installing = true;
    m_checkingAur = false;
    m_checkingOnline = false;
    if (orchestratorAvailable()) {
        m_installStatus = tr("Installing system and application updates via meo-update…");
        startStage(Stage::InstallUnified, m_orchestratorPath, {QStringLiteral("apply")}, 900000);
        return;
    }
    if (flatpakAvailable() && !m_flatpakUpdates.isEmpty()) {
        m_installStatus = tr("Updating Flatpak applications…");
        startStage(Stage::InstallFlatpak, m_flatpakPath, {QStringLiteral("update"), QStringLiteral("-y"), QStringLiteral("--noninteractive")}, 600000);
        return;
    }
    if (fwupdAvailable() && !m_firmwareUpdates.isEmpty()) {
        m_installStatus = tr("Installing device firmware updates…");
        startStage(Stage::InstallFirmware, m_fwupdmgrPath, {QStringLiteral("update"), QStringLiteral("-y")}, 600000);
        return;
    }
    m_installing = false;
    m_installStatus = tr("No installable updates are pending.");
    Q_EMIT changed();
}

void UpdatesBackend::refreshAurUpdates()
{
    if (m_operationActive) {
        return;
    }
    updateRuntimeAvailability();
    clearError();
    if (!aurHelperAvailable()) {
        setError(tr("No supported AUR helper is installed."));
        Q_EMIT changed();
        return;
    }
    m_aurUpdates.clear();
    m_checkingAur = true;
    startStage(Stage::AurUpdates, m_aurHelperPath, {QStringLiteral("-Qua")});
}

void UpdatesBackend::updateRuntimeAvailability()
{
    const QString pacman = QStandardPaths::findExecutable(QStringLiteral("pacman"));
    const QString pacmanConf = QStandardPaths::findExecutable(QStringLiteral("pacman-conf"));
    const QString paru = QStandardPaths::findExecutable(QStringLiteral("paru"));
    const QString yay = QStandardPaths::findExecutable(QStringLiteral("yay"));
    const QString aurHelper = !paru.isEmpty() ? paru : yay;
    const QString orchestrator = QStandardPaths::findExecutable(QStringLiteral("meo-update"));
    const QString flatpak = QStandardPaths::findExecutable(QStringLiteral("flatpak"));
    const QString fwupdmgr = QStandardPaths::findExecutable(QStringLiteral("fwupdmgr"));
    if (m_pacmanPath == pacman && m_pacmanConfPath == pacmanConf && m_aurHelperPath == aurHelper
        && m_orchestratorPath == orchestrator && m_flatpakPath == flatpak && m_fwupdmgrPath == fwupdmgr) {
        return;
    }
    m_pacmanPath = pacman;
    m_pacmanConfPath = pacmanConf;
    m_aurHelperPath = aurHelper;
    m_orchestratorPath = orchestrator;
    m_flatpakPath = flatpak;
    m_fwupdmgrPath = fwupdmgr;
    Q_EMIT changed();
}

void UpdatesBackend::loadOfficialPackageNames()
{
    QFile catalog(QString::fromLatin1(kMeoReleaseCatalog));
    QByteArray contents;
    if (catalog.open(QIODevice::ReadOnly)) {
        if (catalog.size() <= 1024 * 1024) {
            contents = catalog.read(1024 * 1024);
        }
    }
    m_officialPackageNames = SystemUpdatesContract::officialPackageNames(contents);
}

void UpdatesBackend::setConfiguredRepositoryNames(const QStringList &names, const bool resolved)
{
    QVariantList nextRepositories;
    nextRepositories.reserve(names.size());
    for (const QString &name : names) {
        const QString kind = repositoryKind(name);
        nextRepositories.push_back(QVariantMap{
            {QStringLiteral("name"), name},
            {QStringLiteral("kind"), kind},
            {QStringLiteral("custom"), kind == QLatin1String("custom")},
            {QStringLiteral("description"), repositoryDescription(kind)},
        });
    }
    const QString nextChannel = resolved ? SystemUpdatesContract::channelForRepositories(names)
                                         : QStringLiteral("unavailable");
    if (m_configuredRepositories == nextRepositories && m_updateChannel == nextChannel) {
        return;
    }
    m_configuredRepositories = std::move(nextRepositories);
    m_updateChannel = std::move(nextChannel);
    Q_EMIT changed();
}

void UpdatesBackend::updateCachedMetadataTimestamp()
{
    QDir directory(QString::fromLatin1(kPacmanSyncDirectory));
    QDateTime newest;
    const auto entries = directory.entryInfoList({QStringLiteral("*.db")}, QDir::Files, QDir::Time);
    for (const QFileInfo &entry : entries) {
        const QDateTime timestamp = entry.lastModified();
        if (!newest.isValid() || timestamp > newest) {
            newest = timestamp;
        }
    }
    const QString nextTimestamp = newest.isValid() ? newest.toString(Qt::ISODate) : QString();
    if (m_cachedMetadataTimestamp == nextTimestamp) {
        return;
    }
    m_cachedMetadataTimestamp = nextTimestamp;
    Q_EMIT changed();
}

void UpdatesBackend::startStage(const Stage stage, const QString &program, const QStringList &arguments, const int timeoutMs)
{
    m_stage = stage;
    m_standardOutput.clear();
    m_operationActive = true;
    setBusy(true);
    m_process->setProcessEnvironment(cLocaleEnvironment());
    m_process->setProgram(program);
    m_process->setArguments(arguments);
    m_process->start();
    m_timeoutTimer->start(timeoutMs > 0 ? timeoutMs : kStageTimeoutMs);
    Q_EMIT changed();
}

void UpdatesBackend::advanceAfterNativeUpdates()
{
    if (flatpakAvailable()) {
        startStage(Stage::FlatpakUpdates, m_flatpakPath,
                   {QStringLiteral("remote-ls"), QStringLiteral("--updates"),
                    QStringLiteral("--columns=application,name,version,branch")},
                   30000);
        return;
    }
    advanceAfterFlatpakUpdates();
}

void UpdatesBackend::advanceAfterFlatpakUpdates()
{
    if (fwupdAvailable()) {
        startStage(Stage::FirmwareUpdates, m_fwupdmgrPath,
                   {QStringLiteral("get-updates"), QStringLiteral("--json")},
                   30000);
        return;
    }
    completeOperation();
}

void UpdatesBackend::applyFlatpakUpdates()
{
    QVariantList next;
    const auto lines = QString::fromUtf8(m_standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const auto parts = line.split(QLatin1Char('\t'));
        if (parts.isEmpty())
            continue;
        const QString appId = safeText(parts.value(0), 256);
        if (appId.isEmpty())
            continue;
        const QString name = safeText(parts.value(1), 256);
        const QString version = safeText(parts.value(2), 128);
        const QString branch = safeText(parts.value(3), 64);
        next.push_back(QVariantMap{
            {QStringLiteral("name"), name.isEmpty() ? appId : name},
            {QStringLiteral("appId"), appId},
            {QStringLiteral("installedVersion"), tr("Installed")},
            {QStringLiteral("availableVersion"), !version.isEmpty() ? version : (!branch.isEmpty() ? branch : tr("Update available"))},
            {QStringLiteral("repository"), QStringLiteral("Flatpak")},
            {QStringLiteral("family"), QStringLiteral("flatpak")},
            {QStringLiteral("source"), tr("Flatpak")},
        });
        if (next.size() >= kMaximumUpdates)
            break;
    }
    m_flatpakUpdates = std::move(next);
    Q_EMIT changed();
}

void UpdatesBackend::applyFirmwareUpdates()
{
    QVariantList next;
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(m_standardOutput, &err);
    if (err.error == QJsonParseError::NoError && doc.isObject()) {
        const QJsonArray devices = doc.object().value(QStringLiteral("Devices")).toArray();
        for (const QJsonValue &devVal : devices) {
            const QJsonObject dev = devVal.toObject();
            const QString devName = safeText(dev.value(QStringLiteral("Name")).toString(), 256);
            const QString installed = safeText(dev.value(QStringLiteral("Version")).toString(), 128);
            const QJsonArray releases = dev.value(QStringLiteral("Releases")).toArray();
            if (releases.isEmpty() || devName.isEmpty())
                continue;
            const QString available = safeText(releases.first().toObject().value(QStringLiteral("Version")).toString(), 128);
            next.push_back(QVariantMap{
                {QStringLiteral("name"), devName},
                {QStringLiteral("installedVersion"), installed.isEmpty() ? tr("Current") : installed},
                {QStringLiteral("availableVersion"), available.isEmpty() ? tr("Update available") : available},
                {QStringLiteral("repository"), QStringLiteral("LVFS / fwupd")},
                {QStringLiteral("family"), QStringLiteral("firmware")},
                {QStringLiteral("source"), tr("Firmware (fwupd)")},
            });
            if (next.size() >= kMaximumUpdates)
                break;
        }
    }
    m_firmwareUpdates = std::move(next);
    Q_EMIT changed();
}

void UpdatesBackend::finishStage(const int exitCode, const QProcess::ExitStatus exitStatus)
{
    if (!m_operationActive) {
        return;
    }
    captureStandardOutput();
    if (!m_operationActive) {
        return;
    }
    if (exitStatus != QProcess::NormalExit) {
        finishWithError(tr("The package metadata inspector ended unexpectedly."));
        return;
    }

    const QByteArray output = m_standardOutput;
    if (m_stage == Stage::OrchestratorCheck) {
        updateCachedMetadataTimestamp();
        startStage(Stage::SharedState, m_orchestratorPath, {QStringLiteral("status")});
        return;
    }
    if (m_stage == Stage::SharedState) {
        if (exitCode == 0) {
            const QVariantMap shared = SystemUpdatesContract::parseSharedUpdateState(output);
            if (!shared.isEmpty()) {
                m_orchestratedUpdateCount = shared.value(QStringLiteral("count")).toInt();
                m_orchestratorCheckedAt = shared.value(QStringLiteral("checkedAt")).toString();
                m_orchestratorSources = shared.value(QStringLiteral("sources")).toList();
                Q_EMIT changed();
            }
        }
        if (!m_pacmanConfPath.isEmpty()) {
            startStage(Stage::ConfiguredRepositories, m_pacmanConfPath,
                       {QStringLiteral("--repo-list")});
        } else {
            setConfiguredRepositoryNames({}, false);
            startStage(Stage::NativeUpdates, m_pacmanPath, {QStringLiteral("-Qu")});
        }
        return;
    }
    if (m_stage == Stage::ConfiguredRepositories) {
        if (exitCode != 0) {
            setConfiguredRepositoryNames({}, false);
        } else {
            QStringList names;
            for (const QString &rawName : QString::fromUtf8(output).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                const QString name = safeText(rawName, 128).toCaseFolded();
                if (!kPackageNameExpression.match(name).hasMatch()) {
                    finishWithError(tr("Pacman returned an invalid repository record."));
                    return;
                }
                if (!names.contains(name)) {
                    names.push_back(name);
                }
            }
            setConfiguredRepositoryNames(names);
        }
        startStage(Stage::NativeUpdates, m_pacmanPath, {QStringLiteral("-Qu")});
        return;
    }
    if (m_stage == Stage::NativeUpdates) {
        // pacman returns 1 with no stdout when its cached sync databases
        // contain no upgrade candidates.  Any non-empty failed result is an
        // error rather than a false “up to date” claim.
        if (exitCode != 0 && !(exitCode == 1 && output.trimmed().isEmpty())) {
            finishWithError(tr("Pacman could not read the local update metadata."));
            return;
        }
        const auto lines = QString::fromUtf8(output).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &line : lines) {
            const QVariantMap update = SystemUpdatesContract::parsePacmanUpdateLine(line);
            if (update.isEmpty()) {
                finishWithError(tr("Pacman returned an unsupported update record."));
                return;
            }
            if (m_candidatePackageNames.size() >= kMaximumUpdates) {
                finishWithError(tr("Too many update candidates were returned by pacman."));
                return;
            }
            m_candidatePackageNames.push_back(update.value(QStringLiteral("name")).toString());
            m_updates.push_back(update);
        }
        startStage(Stage::ForeignPackages, m_pacmanPath, {QStringLiteral("-Qqm")});
        return;
    }

    if (m_stage == Stage::ForeignPackages) {
        if (exitCode != 0 && !(exitCode == 1 && output.trimmed().isEmpty())) {
            finishWithError(tr("Pacman could not read the local foreign-package list."));
            return;
        }
        m_foreignPackageNames = parsedForeignPackages();
        if (m_candidatePackageNames.isEmpty()) {
            applyNativeUpdates();
            advanceAfterNativeUpdates();
            return;
        }
        startStage(Stage::SyncInformation, m_pacmanPath,
                   QStringList{QStringLiteral("-Si")} + m_candidatePackageNames);
        return;
    }

    if (m_stage == Stage::SyncInformation) {
        // A foreign package can make one multi-target -Si request return a
        // non-zero code. Keep its update record, label it from the local
        // foreign list, and never fabricate a repository name.
        applyNativeUpdates();
        advanceAfterNativeUpdates();
        return;
    }

    if (m_stage == Stage::FlatpakUpdates) {
        if (exitCode == 0) {
            applyFlatpakUpdates();
        }
        advanceAfterFlatpakUpdates();
        return;
    }

    if (m_stage == Stage::FirmwareUpdates) {
        if (exitCode == 0) {
            applyFirmwareUpdates();
        }
        completeOperation();
        return;
    }

    if (m_stage == Stage::InstallUnified || m_stage == Stage::InstallFlatpak || m_stage == Stage::InstallFirmware) {
        if (exitCode != 0) {
            m_installStatus.clear();
            finishWithError(tr("Installing updates did not complete. Check details in OmniStore or system logs."));
            return;
        }
        m_installStatus = tr("Updates installed successfully.");
        completeOperation();
        refresh();
        return;
    }

    if (m_stage == Stage::AurUpdates) {
        if (exitCode != 0 && !(exitCode == 1 && output.trimmed().isEmpty())) {
            finishWithError(tr("The AUR helper could not provide update candidates."));
            return;
        }
        applyAurUpdates();
        completeOperation();
    }
}

void UpdatesBackend::finishWithError(const QString &message)
{
    if (!m_operationActive) {
        return;
    }
    m_timeoutTimer->stop();
    m_operationActive = false;
    m_checkingAur = false;
    m_checkingOnline = false;
    m_installing = false;
    m_stage = Stage::Idle;
    setBusy(false);
    setError(message);
    Q_EMIT changed();
}

void UpdatesBackend::captureStandardOutput()
{
    if (!m_operationActive) {
        m_process->readAllStandardOutput();
        return;
    }
    m_standardOutput.append(m_process->readAllStandardOutput());
    if (m_standardOutput.size() > kMaximumOutputBytes) {
        m_process->kill();
        finishWithError(tr("The package metadata result is too large."));
    }
}

void UpdatesBackend::discardStandardError()
{
    // Package tools can include host paths or mirror diagnostics in stderr.
    // It is not part of Settings' presentation contract and must not block a
    // verbose child process, so consume it without exposing it to QML.
    m_process->readAllStandardError();
}

void UpdatesBackend::stageTimedOut()
{
    if (!m_operationActive) {
        return;
    }
    m_process->kill();
    finishWithError(m_checkingAur
                        ? tr("The AUR helper took too long to report update candidates.")
                        : tr("Reading locally cached package metadata took too long."));
}

void UpdatesBackend::applyNativeUpdates()
{
    QVariantList nextUpdates;
    nextUpdates.reserve(m_updates.size());
    int nextMeo = 0;
    int nextKde = 0;
    int nextSystem = 0;
    int nextCustom = 0;
    const QStringList repositories = [&]() {
        QStringList names;
        for (const QVariant &entry : m_configuredRepositories) {
            names.push_back(entry.toMap().value(QStringLiteral("name")).toString());
        }
        return names;
    }();

    for (const QVariant &entry : std::as_const(m_updates)) {
        QVariantMap update = entry.toMap();
        const QString name = update.value(QStringLiteral("name")).toString();
        const QVariantMap info = SystemUpdatesContract::syncInfoForPackage(m_standardOutput, name);
        const QString repository = info.value(QStringLiteral("repository")).toString();
        const QString family = SystemUpdatesContract::updateFamily(name, repository,
                                                                     m_foreignPackageNames, repositories,
                                                                     m_officialPackageNames);
        update.insert(QStringLiteral("repository"), repository);
        update.insert(QStringLiteral("family"), family);
        update.insert(QStringLiteral("source"), family == QLatin1String("aur")
                                                ? tr("AUR or local package")
                                                : (repository.isEmpty()
                                                   ? tr("Repository unavailable in local metadata")
                                                   : repository));
        if (family == QLatin1String("meo")) {
            ++nextMeo;
        } else if (family == QLatin1String("kde")) {
            ++nextKde;
        } else if (family == QLatin1String("custom")) {
            ++nextCustom;
        } else if (family == QLatin1String("system")) {
            ++nextSystem;
        }
        nextUpdates.push_back(std::move(update));
    }

    std::sort(nextUpdates.begin(), nextUpdates.end(), [](const QVariant &left, const QVariant &right) {
        const QVariantMap a = left.toMap();
        const QVariantMap b = right.toMap();
        const QStringList order{QStringLiteral("meo"), QStringLiteral("kde"),
                                QStringLiteral("custom"), QStringLiteral("system"),
                                QStringLiteral("aur")};
        const int aIndex = order.indexOf(a.value(QStringLiteral("family")).toString());
        const int bIndex = order.indexOf(b.value(QStringLiteral("family")).toString());
        if (aIndex != bIndex) {
            return aIndex < bIndex;
        }
        return a.value(QStringLiteral("name")).toString().localeAwareCompare(
                   b.value(QStringLiteral("name")).toString()) < 0;
    });
    m_updates = std::move(nextUpdates);
    m_meoUpdateCount = nextMeo;
    m_kdeUpdateCount = nextKde;
    m_systemUpdateCount = nextSystem;
    m_customRepositoryUpdateCount = nextCustom;
    m_hasNativeSnapshot = true;
    Q_EMIT changed();
}

void UpdatesBackend::applyAurUpdates()
{
    QVariantList nextUpdates;
    const auto lines = QString::fromUtf8(m_standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        QVariantMap update = SystemUpdatesContract::parsePacmanUpdateLine(line);
        if (update.isEmpty()) {
            // AUR helpers may add non-package informational lines. Treat
            // those as diagnostics, not a user-visible package update.
            continue;
        }
        update.insert(QStringLiteral("repository"), QStringLiteral("AUR"));
        update.insert(QStringLiteral("family"), QStringLiteral("aur"));
        update.insert(QStringLiteral("source"), tr("AUR helper"));
        nextUpdates.push_back(std::move(update));
        if (nextUpdates.size() >= kMaximumUpdates) {
            break;
        }
    }
    std::sort(nextUpdates.begin(), nextUpdates.end(), [](const QVariant &left, const QVariant &right) {
        return left.toMap().value(QStringLiteral("name")).toString().localeAwareCompare(
                   right.toMap().value(QStringLiteral("name")).toString()) < 0;
    });
    m_aurUpdates = std::move(nextUpdates);
    m_hasAurSnapshot = true;
    Q_EMIT changed();
}

void UpdatesBackend::completeOperation()
{
    m_timeoutTimer->stop();
    m_operationActive = false;
    m_checkingAur = false;
    m_checkingOnline = false;
    m_installing = false;
    m_stage = Stage::Idle;
    setBusy(false);
    clearError();
    Q_EMIT changed();
}

QStringList UpdatesBackend::parsedForeignPackages() const
{
    QStringList packages;
    const auto lines = QString::fromUtf8(m_standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &rawName : lines) {
        const QString name = safeText(rawName, 128).toCaseFolded();
        if (kPackageNameExpression.match(name).hasMatch() && !packages.contains(name)) {
            packages.push_back(name);
        }
    }
    return packages;
}

UpdatesBackend::~UpdatesBackend()
{
    MeoProcessCleanup::stopForDestruction(m_process);
}
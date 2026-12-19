#pragma once

#include "../core/backendbase.h"

#include <QByteArray>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariantList>

class QTimer;

/**
 * Small, testable parsers for the read-only pacman inspection contract.
 *
 * They intentionally consume only output produced with LC_ALL=C.  The
 * application never uses these helpers to form a package-manager mutation.
 */
class SystemUpdatesContract final
{
public:
    static QVariantMap parsePacmanUpdateLine(const QString &line);
    static QVariantMap syncInfoForPackage(const QByteArray &output, const QString &packageName);
    static QStringList officialPackageNames(const QByteArray &catalog);
    static QString channelForRepositories(const QStringList &repositories);
    static QString updateFamily(const QString &packageName, const QString &repository,
                                const QStringList &foreignPackages,
                                const QStringList &configuredRepositories,
                                const QStringList &officialPackages);
    static bool isCustomRepository(const QString &repository);
    static QVariantMap parseSharedUpdateState(const QByteArray &payload);
};

/**
 * Shows package-update facts from *already downloaded* pacman metadata.
 *
 * `refresh()` runs only `pacman -Qu`, `pacman -Qqm`, and `pacman -Si` with a
 * C locale.  It deliberately never refreshes package databases, invokes
 * `pacman -S*`, uses sudo, or changes packages.  The optional AUR check is a
 * separate explicit network-aware request through the user's configured
 * paru/yay helper and has no install/update action.
 */
class UpdatesBackend final : public BackendBase
{
    Q_OBJECT
    Q_PROPERTY(QVariantList updates READ updates NOTIFY changed)
    Q_PROPERTY(QVariantList configuredRepositories READ configuredRepositories NOTIFY changed)
    Q_PROPERTY(QString updateChannel READ updateChannel NOTIFY changed)
    Q_PROPERTY(QVariantList aurUpdates READ aurUpdates NOTIFY changed)
    Q_PROPERTY(QVariantList flatpakUpdates READ flatpakUpdates NOTIFY changed)
    Q_PROPERTY(QVariantList firmwareUpdates READ firmwareUpdates NOTIFY changed)
    Q_PROPERTY(QVariantList integratedSources READ integratedSources NOTIFY changed)
    Q_PROPERTY(QString cachedMetadataTimestamp READ cachedMetadataTimestamp NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString aurSummary READ aurSummary NOTIFY changed)
    Q_PROPERTY(QString installStatus READ installStatus NOTIFY changed)
    Q_PROPERTY(int updateCount READ updateCount NOTIFY changed)
    Q_PROPERTY(int flatpakUpdateCount READ flatpakUpdateCount NOTIFY changed)
    Q_PROPERTY(int firmwareUpdateCount READ firmwareUpdateCount NOTIFY changed)
    Q_PROPERTY(int totalUpdateCount READ totalUpdateCount NOTIFY changed)
    Q_PROPERTY(int meoUpdateCount READ meoUpdateCount NOTIFY changed)
    Q_PROPERTY(int kdeUpdateCount READ kdeUpdateCount NOTIFY changed)
    Q_PROPERTY(int systemUpdateCount READ systemUpdateCount NOTIFY changed)
    Q_PROPERTY(int customRepositoryUpdateCount READ customRepositoryUpdateCount NOTIFY changed)
    Q_PROPERTY(int aurUpdateCount READ aurUpdateCount NOTIFY changed)
    Q_PROPERTY(bool pacmanAvailable READ pacmanAvailable NOTIFY changed)
    Q_PROPERTY(bool flatpakAvailable READ flatpakAvailable NOTIFY changed)
    Q_PROPERTY(bool fwupdAvailable READ fwupdAvailable NOTIFY changed)
    Q_PROPERTY(bool aurHelperAvailable READ aurHelperAvailable NOTIFY changed)
    Q_PROPERTY(bool checkingAur READ checkingAur NOTIFY changed)
    Q_PROPERTY(bool checkingOnline READ checkingOnline NOTIFY changed)
    Q_PROPERTY(bool installing READ installing NOTIFY changed)
    Q_PROPERTY(bool canCheckOnline READ canCheckOnline NOTIFY changed)
    Q_PROPERTY(bool canInstallUpdates READ canInstallUpdates NOTIFY changed)
    Q_PROPERTY(bool orchestratorAvailable READ orchestratorAvailable NOTIFY changed)
    Q_PROPERTY(int orchestratedUpdateCount READ orchestratedUpdateCount NOTIFY changed)
    Q_PROPERTY(QString orchestratorCheckedAt READ orchestratorCheckedAt NOTIFY changed)
    Q_PROPERTY(QVariantList orchestratorSources READ orchestratorSources NOTIFY changed)

public:
    explicit UpdatesBackend(QObject *parent = nullptr);
    ~UpdatesBackend() override;

    QVariantList updates() const;
    QVariantList configuredRepositories() const;
    QString updateChannel() const;
    QVariantList aurUpdates() const;
    QVariantList flatpakUpdates() const;
    QVariantList firmwareUpdates() const;
    QVariantList integratedSources() const;
    QString cachedMetadataTimestamp() const;
    QString summary() const;
    QString aurSummary() const;
    QString installStatus() const;
    int updateCount() const;
    int flatpakUpdateCount() const;
    int firmwareUpdateCount() const;
    int totalUpdateCount() const;
    int meoUpdateCount() const;
    int kdeUpdateCount() const;
    int systemUpdateCount() const;
    int customRepositoryUpdateCount() const;
    int aurUpdateCount() const;
    bool pacmanAvailable() const;
    bool flatpakAvailable() const;
    bool fwupdAvailable() const;
    bool aurHelperAvailable() const;
    bool checkingAur() const;
    bool checkingOnline() const;
    bool installing() const;
    bool canCheckOnline() const;
    bool canInstallUpdates() const;
    bool orchestratorAvailable() const;
    int orchestratedUpdateCount() const;
    QString orchestratorCheckedAt() const;
    QVariantList orchestratorSources() const;

    /// Reads local package/Flatpak/firmware update state.
    Q_INVOKABLE void refresh();
    /// Runs an explicit online check across unified updater, Flatpak and fwupd.
    Q_INVOKABLE void checkAllUpdates();
    /// Applies available updates through meo-update / Flatpak / fwupd.
    Q_INVOKABLE void installAllUpdates();
    /// Explicitly asks the configured AUR helper to query upgrade candidates.
    Q_INVOKABLE void refreshAurUpdates();

Q_SIGNALS:
    void changed();

private:
    enum class Stage {
        Idle,
        OrchestratorCheck,
        SharedState,
        ConfiguredRepositories,
        NativeUpdates,
        ForeignPackages,
        SyncInformation,
        FlatpakUpdates,
        FirmwareUpdates,
        AurUpdates,
        InstallUnified,
        InstallFlatpak,
        InstallFirmware,
    };

    void updateRuntimeAvailability();
    void loadOfficialPackageNames();
    void setConfiguredRepositoryNames(const QStringList &names, bool resolved = true);
    void updateCachedMetadataTimestamp();
    void startStage(Stage stage, const QString &program, const QStringList &arguments, int timeoutMs = 15000);
    void advanceAfterNativeUpdates();
    void advanceAfterFlatpakUpdates();
    void applyFlatpakUpdates();
    void applyFirmwareUpdates();
    void finishStage(int exitCode, QProcess::ExitStatus exitStatus);
    void finishWithError(const QString &message);
    void captureStandardOutput();
    void discardStandardError();
    void stageTimedOut();
    void applyNativeUpdates();
    void applyAurUpdates();
    void completeOperation();
    QStringList parsedForeignPackages() const;

    QProcess *m_process = nullptr;
    QTimer *m_timeoutTimer = nullptr;
    QByteArray m_standardOutput;
    QString m_pacmanPath;
    QString m_pacmanConfPath;
    QString m_aurHelperPath;
    QString m_orchestratorPath;
    QString m_flatpakPath;
    QString m_fwupdmgrPath;
    Stage m_stage = Stage::Idle;
    bool m_operationActive = false;
    bool m_checkingAur = false;
    bool m_checkingOnline = false;
    bool m_installing = false;
    bool m_hasNativeSnapshot = false;
    bool m_hasAurSnapshot = false;
    QVariantList m_updates;
    QVariantList m_configuredRepositories;
    QString m_updateChannel = QStringLiteral("unconfigured");
    QVariantList m_aurUpdates;
    QVariantList m_flatpakUpdates;
    QVariantList m_firmwareUpdates;
    QString m_installStatus;
    QStringList m_candidatePackageNames;
    QStringList m_foreignPackageNames;
    QStringList m_officialPackageNames;
    QString m_cachedMetadataTimestamp;
    int m_meoUpdateCount = 0;
    int m_kdeUpdateCount = 0;
    int m_systemUpdateCount = 0;
    int m_customRepositoryUpdateCount = 0;
    int m_orchestratedUpdateCount = 0;
    QString m_orchestratorCheckedAt;
    QVariantList m_orchestratorSources;
};

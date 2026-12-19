#pragma once

#include "../core/backendbase.h"

#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

// Dynamic `meo-config/v1` declarative configuration, universal app config
// discovery, and systemd service engine.
//
// 1. Loads curated JSON schemas from /usr/share/meo-settings/configs/ and
//    ~/.local/share/meo-settings/configs/ so adding or updating package schemas
//    updates Meo Settings without recompiling it.
// 2. Auto-discovers user/app configuration files in ~/.config/ (and on-demand
//    for any appId/appName/hintPaths passed from Applications or OmniStore),
//    synthesizing graphical forms for supported structured formats (INI/JSON/ENV)
//    and explicitly marking unsupported formats (TOML/YAML/scripts) as unsupported.
class ConfigBackend final : public BackendBase
{
    Q_OBJECT
    Q_PROPERTY(QVariantList configurations READ configurations NOTIFY changed)
    Q_PROPERTY(QVariantList systemdUnits READ systemdUnits NOTIFY changed)
    Q_PROPERTY(QString systemdScope READ systemdScope NOTIFY changed)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    explicit ConfigBackend(QObject *parent = nullptr);

    QVariantList configurations() const;
    QVariantList systemdUnits() const { return m_systemdUnits; }
    QString systemdScope() const { return m_systemdScope; }
    QString statusMessage() const { return m_statusMessage; }
    int revision() const { return m_revision; }

    Q_INVOKABLE void reloadSchemas();
    Q_INVOKABLE bool hasAppConfig(const QString &appId, const QString &appName = QString()) const;
    Q_INVOKABLE QVariantMap openAppConfig(const QString &appId,
                                          const QString &appName = QString(),
                                          const QStringList &hintPaths = {});
    Q_INVOKABLE QVariantMap read(const QString &id) const;
    Q_INVOKABLE QVariantList schemaSections(const QString &id) const;
    Q_INVOKABLE QVariantMap readFields(const QString &id) const;
    Q_INVOKABLE QString composeFromFields(const QString &id, const QVariantMap &fields) const;
    Q_INVOKABLE QVariantMap validate(const QString &id, const QString &content) const;
    Q_INVOKABLE QVariantMap preview(const QString &id, const QString &content) const;
    Q_INVOKABLE void apply(const QString &id, const QString &content);
    Q_INVOKABLE bool applyDirect(const QString &id, const QString &content);
    Q_INVOKABLE bool hasBackup(const QString &id) const;
    Q_INVOKABLE bool restoreBackup(const QString &id);
    Q_INVOKABLE void rollback(const QString &id);
    Q_INVOKABLE void resetToDefault(const QString &id);
    Q_INVOKABLE QVariantMap getOrigin(const QString &id) const;
    Q_INVOKABLE QVariantMap getDocumentation(const QString &id) const;

    // Unified systemd unit & journalctl management
    Q_INVOKABLE void refreshSystemdUnits(const QString &scope = QStringLiteral("system"));
    Q_INVOKABLE QString readUnitLogs(const QString &unit, const QString &scope = QStringLiteral("system")) const;
    Q_INVOKABLE bool controlUnit(const QString &unit, const QString &action, const QString &scope = QStringLiteral("system"));

Q_SIGNALS:
    void changed();
    void transactionRequested(QString configurationId, QString operation, QVariantMap payload);

private:
    QVariantMap configuration(const QString &id) const;
    QVariantMap buildDiscoveredConfig(const QString &filePath,
                                      const QString &appKey,
                                      const QString &displayAppName) const;
    void scanUserConfigs();
    QVariantList synthesizeSections(const QVariantMap &cfg) const;
    QString backupPathFor(const QString &id) const;
    bool writeFilePrivileged(const QString &path, const QString &content, const QString &postApplyHook);
    static QString unitSafetyTier(const QString &unitName);

    QVariantList m_configurations;
    QVariantList m_systemdUnits;
    QString m_systemdScope = QStringLiteral("system");
    QString m_statusMessage;
    int m_revision = 0;
};

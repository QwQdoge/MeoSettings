#pragma once
#include "../core/backendbase.h"
#include <QProcess>
#include <QTimer>
class AppearanceBackend final : public BackendBase {
    Q_OBJECT
    Q_PROPERTY(bool recoveryAvailable READ recoveryAvailable NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool autoMode READ autoMode NOTIFY changed)
    Q_PROPERTY(QString autoSchedule READ autoSchedule NOTIFY changed)
    Q_PROPERTY(QString darkStartTime READ darkStartTime NOTIFY changed)
    Q_PROPERTY(QString lightStartTime READ lightStartTime NOTIFY changed)
public:
    explicit AppearanceBackend(QObject *parent = nullptr);
    ~AppearanceBackend() override;
    bool recoveryAvailable() const;
    QString status() const { return m_status; }
    bool autoMode() const { return m_autoMode; }
    QString autoSchedule() const { return m_autoSchedule; }
    QString darkStartTime() const { return m_darkStartTime; }
    QString lightStartTime() const { return m_lightStartTime; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void applyPreset();
    Q_INVOKABLE void applyMode(const QString &mode);
    Q_INVOKABLE void setAutoTheme(bool enabled, const QString &schedule,
                                    const QString &darkStart, const QString &lightStart);
    Q_INVOKABLE void restore();
Q_SIGNALS:
    void changed();
private:
    bool hasComponent(const QString &path) const;
    void run(const QString &tool, const QStringList &arguments);
    QProcess m_process;
    QTimer m_timeout;
    QString m_status;
    bool m_liveModeSwitch = false;
    bool m_autoMode = false;
    QString m_autoSchedule = QStringLiteral("sunset");
    QString m_darkStartTime = QStringLiteral("19:00");
    QString m_lightStartTime = QStringLiteral("07:00");
};

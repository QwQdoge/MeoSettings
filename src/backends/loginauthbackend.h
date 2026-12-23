#pragma once

#include <QObject>

class LoginAuthBackend final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString provider READ provider NOTIFY changed)
    Q_PROPERTY(QString providerLabel READ providerLabel NOTIFY changed)
    Q_PROPERTY(bool passwordFallbackAvailable READ passwordFallbackAvailable CONSTANT)
    Q_PROPERTY(bool loginFingerprintSupported READ loginFingerprintSupported NOTIFY changed)

    Q_PROPERTY(bool faillockAvailable READ faillockAvailable NOTIFY changed)
    Q_PROPERTY(int faillockDeny READ faillockDeny NOTIFY changed)
    Q_PROPERTY(int faillockUnlockTime READ faillockUnlockTime NOTIFY changed)
    Q_PROPERTY(int faillockFailInterval READ faillockFailInterval NOTIFY changed)
    Q_PROPERTY(int faillockCurrentFailures READ faillockCurrentFailures NOTIFY changed)
    Q_PROPERTY(bool faillockBusy READ faillockBusy NOTIFY changed)
    Q_PROPERTY(QString faillockError READ faillockError NOTIFY changed)

public:
    explicit LoginAuthBackend(QObject *parent = nullptr);

    QString provider() const;
    QString providerLabel() const;
    bool passwordFallbackAvailable() const;
    bool loginFingerprintSupported() const;

    bool faillockAvailable() const;
    int faillockDeny() const;
    int faillockUnlockTime() const;
    int faillockFailInterval() const;
    int faillockCurrentFailures() const;
    bool faillockBusy() const;
    QString faillockError() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void applyFaillockPolicy(int deny, int unlockTimeSeconds, int failIntervalSeconds);
    Q_INVOKABLE void resetCurrentUserFaillock();

Q_SIGNALS:
    void changed();

private:
    void readFaillockState();

    QString m_provider;
    bool m_faillockAvailable = false;
    int m_faillockDeny = 3;
    int m_faillockUnlockTime = 600;
    int m_faillockFailInterval = 900;
    int m_faillockCurrentFailures = 0;
    bool m_faillockBusy = false;
    QString m_faillockError;
};

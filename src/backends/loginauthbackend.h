#pragma once

#include <QObject>
#include <QUrl>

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

    Q_PROPERTY(QString loginWallpaper READ loginWallpaper NOTIFY changed)
    Q_PROPERTY(QString desktopWallpaper READ desktopWallpaper NOTIFY changed)
    Q_PROPERTY(bool loginAppearanceBusy READ loginAppearanceBusy NOTIFY changed)
    Q_PROPERTY(QString loginAppearanceError READ loginAppearanceError NOTIFY changed)
    Q_PROPERTY(QString loginAppearanceStatus READ loginAppearanceStatus NOTIFY changed)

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

    QString loginWallpaper() const;
    QString desktopWallpaper() const;
    bool loginAppearanceBusy() const;
    QString loginAppearanceError() const;
    QString loginAppearanceStatus() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void applyFaillockPolicy(int deny, int unlockTimeSeconds, int failIntervalSeconds);
    Q_INVOKABLE void resetCurrentUserFaillock();
    Q_INVOKABLE void syncDesktopToLogin();
    Q_INVOKABLE void setCustomLoginWallpaper(const QUrl &imageUrl);
    Q_INVOKABLE void resetLoginWallpaper();

Q_SIGNALS:
    void changed();

private:
    void readFaillockState();
    void readLoginWallpaperState();
    void runLoginWallpaperSync(const QString &wallpaperPath, bool resetToDefault);

    QString m_provider;
    bool m_faillockAvailable = false;
    int m_faillockDeny = 3;
    int m_faillockUnlockTime = 600;
    int m_faillockFailInterval = 900;
    int m_faillockCurrentFailures = 0;
    bool m_faillockBusy = false;
    QString m_faillockError;

    QString m_loginWallpaper;
    QString m_desktopWallpaper;
    bool m_loginAppearanceBusy = false;
    QString m_loginAppearanceError;
    QString m_loginAppearanceStatus;
};

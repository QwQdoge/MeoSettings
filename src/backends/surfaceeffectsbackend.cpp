#include "surfaceeffectsbackend.h"

#include <KConfigGroup>
#include <KSharedConfig>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QProcess>
#include <QStandardPaths>

namespace
{
constexpr auto configFile = "meo-shellrc";
constexpr auto groupName = "Appearance";
constexpr auto contextMenuGroupName = "ContextMenu";
constexpr auto transparencyKey = "SurfaceTransparency";
constexpr auto blurKey = "SurfaceBlur";
constexpr auto cursorModeKey = "CursorMode";
constexpr auto compactBarKey = "CompactActionBar";
constexpr auto isolatePropertiesKey = "IsolateProperties";
constexpr auto quickActionsKey = "QuickActions";
// KWin's default blur strength (5) is faint. A Pixel-like frosted look needs a
// stronger, soft blur with no grain. Only applied when the user has not chosen
// a strength themselves.
constexpr int frostedBlurStrength = 10;

void applyFrostedKWinBlur()
{
    auto group = KSharedConfig::openConfig(QStringLiteral("kwinrc"))->group(QStringLiteral("Effect-blur"));
    if (group.hasKey("BlurStrength")) {
        return;
    }
    group.writeEntry("BlurStrength", frostedBlurStrength, KConfig::Notify);
    if (!group.hasKey("NoiseStrength")) {
        group.writeEntry("NoiseStrength", 0, KConfig::Notify);
    }
    if (group.sync()) {
        auto reload = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/Effects"),
                                                     QStringLiteral("org.kde.kwin.Effects"),
                                                     QStringLiteral("reconfigureEffect"));
        reload.setArguments({QStringLiteral("blur")});
        QDBusConnection::sessionBus().send(reload);
    }
}
}

SurfaceEffectsBackend::SurfaceEffectsBackend(QObject *parent)
    : BackendBase(parent)
    , m_watcher(KConfigWatcher::create(KSharedConfig::openConfig(QString::fromLatin1(configFile))))
{
    connect(m_watcher.data(), &KConfigWatcher::configChanged, this, [this](const KConfigGroup &group) {
        if (group.name() == QLatin1String(groupName)
            || group.name() == QLatin1String(contextMenuGroupName)) {
            refresh();
        }
    });
    setAvailable(true);
    refresh();
}

void SurfaceEffectsBackend::refresh()
{
    const auto config = KSharedConfig::openConfig(QString::fromLatin1(configFile));
    config->reparseConfiguration();
    const KConfigGroup group(config, QString::fromLatin1(groupName));
    const bool transparency = group.readEntry(transparencyKey, false);
    const bool blur = group.readEntry(blurKey, false);
    QString cursorMode = group.readEntry(cursorModeKey, QStringLiteral("follow-theme")).trimmed().toLower();
    if (cursorMode != QLatin1String("follow-theme") && cursorMode != QLatin1String("dynamic")
        && cursorMode != QLatin1String("custom")) {
        cursorMode = QStringLiteral("follow-theme");
    }
    const KConfigGroup cmGroup(config, QString::fromLatin1(contextMenuGroupName));
    const bool compactBar = cmGroup.readEntry(compactBarKey, true);
    const bool isolateProps = cmGroup.readEntry(isolatePropertiesKey, true);
    const QStringList defaultActions = {
        QStringLiteral("cut"), QStringLiteral("copy"), QStringLiteral("paste"),
        QStringLiteral("rename"), QStringLiteral("trash")
    };
    const QStringList quickActions = cmGroup.readEntry(quickActionsKey, defaultActions);
    if (transparency != m_transparency || blur != m_blur || cursorMode != m_cursorMode
        || compactBar != m_compactContextMenu || isolateProps != m_isolateProperties
        || quickActions != m_contextMenuQuickActions) {
        m_transparency = transparency;
        m_blur = blur;
        m_cursorMode = cursorMode;
        m_compactContextMenu = compactBar;
        m_isolateProperties = isolateProps;
        m_contextMenuQuickActions = quickActions;
        Q_EMIT changed();
    }
}

void SurfaceEffectsBackend::setBlur(bool enabled)
{
    // Blur needs a translucent surface to show through.
    if (write(enabled ? true : m_transparency, enabled) && enabled) {
        applyFrostedKWinBlur();
    }
}

void SurfaceEffectsBackend::setTransparency(bool enabled)
{
    // Without transparency blur has nothing to act on; keep the file honest.
    write(enabled, enabled ? m_blur : false);
}

void SurfaceEffectsBackend::setCursorMode(const QString &mode)
{
    const QString clean = mode.trimmed().toLower();
    if (clean != QLatin1String("follow-theme") && clean != QLatin1String("dynamic")
        && clean != QLatin1String("custom")) {
        return;
    }
    clearError();
    auto group = KSharedConfig::openConfig(QString::fromLatin1(configFile))->group(QString::fromLatin1(groupName));
    group.writeEntry(cursorModeKey, clean, KConfig::Notify);
    if (!group.sync()) {
        setError(tr("The cursor style preference could not be saved."));
        refresh();
        return;
    }
    refresh();
    if (clean != QLatin1String("custom")) {
        const QString helper = QStandardPaths::findExecutable(QStringLiteral("meo-cursor-accent"));
        if (!helper.isEmpty()) {
            QProcess::startDetached(helper, {QStringLiteral("--mode"), clean});
        }
    }
}

bool SurfaceEffectsBackend::write(bool transparency, bool blur)
{
    clearError();
    auto group = KSharedConfig::openConfig(QString::fromLatin1(configFile))->group(QString::fromLatin1(groupName));
    group.writeEntry(transparencyKey, transparency, KConfig::Notify);
    group.writeEntry(blurKey, blur, KConfig::Notify);
    if (!group.sync()) {
        setError(tr("The surface effect preference could not be saved."));
        refresh();
        return false;
    }
    refresh();
    return true;
}

void SurfaceEffectsBackend::setCompactContextMenu(bool enabled)
{
    writeContextMenu(enabled, m_isolateProperties, m_contextMenuQuickActions);
}

void SurfaceEffectsBackend::setIsolateProperties(bool enabled)
{
    writeContextMenu(m_compactContextMenu, enabled, m_contextMenuQuickActions);
}

void SurfaceEffectsBackend::toggleContextMenuQuickAction(const QString &actionId, bool enabled)
{
    static const QStringList canonicalOrder = {
        QStringLiteral("cut"), QStringLiteral("copy"), QStringLiteral("paste"),
        QStringLiteral("rename"), QStringLiteral("trash"),
        QStringLiteral("refresh"), QStringLiteral("select_all")
    };
    const QString clean = actionId.trimmed().toLower();
    if (!canonicalOrder.contains(clean))
        return;
    QStringList next = m_contextMenuQuickActions;
    if (enabled && !next.contains(clean))
        next.append(clean);
    else if (!enabled)
        next.removeAll(clean);
    QStringList ordered;
    for (const QString &id : canonicalOrder) {
        if (next.contains(id))
            ordered.append(id);
    }
    writeContextMenu(m_compactContextMenu, m_isolateProperties, ordered);
}

bool SurfaceEffectsBackend::writeContextMenu(bool compactBar, bool isolateProps, const QStringList &quickActions)
{
    clearError();
    auto group = KSharedConfig::openConfig(QString::fromLatin1(configFile))->group(QString::fromLatin1(contextMenuGroupName));
    group.writeEntry(compactBarKey, compactBar, KConfig::Notify);
    group.writeEntry(isolatePropertiesKey, isolateProps, KConfig::Notify);
    group.writeEntry(quickActionsKey, quickActions, KConfig::Notify);
    if (!group.sync()) {
        setError(tr("The context menu preference could not be saved."));
        refresh();
        return false;
    }
    refresh();
    return true;
}

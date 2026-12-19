#pragma once

#include "../core/backendbase.h"

#include <KConfigWatcher>

/**
 * Reads and writes the optional surface effects of the Meo shell: the
 * `[Appearance]` keys `SurfaceTransparency` and `SurfaceBlur` in `meo-shellrc`
 * (consumed by Meo.System.ShellAppearance in meo-kde). Both default to off.
 * Blur is only effective together with transparency, so enabling blur also
 * enables transparency; disabling blur leaves transparency as it is.
 */
class SurfaceEffectsBackend final : public BackendBase
{
    Q_OBJECT
    Q_PROPERTY(bool transparency READ transparency NOTIFY changed)
    Q_PROPERTY(bool blur READ blur NOTIFY changed)
    Q_PROPERTY(QString cursorMode READ cursorMode NOTIFY changed)
    Q_PROPERTY(bool compactContextMenu READ compactContextMenu NOTIFY changed)
    Q_PROPERTY(bool isolateProperties READ isolateProperties NOTIFY changed)
    Q_PROPERTY(QStringList contextMenuQuickActions READ contextMenuQuickActions NOTIFY changed)

public:
    explicit SurfaceEffectsBackend(QObject *parent = nullptr);

    bool transparency() const { return m_transparency; }
    bool blur() const { return m_blur; }
    QString cursorMode() const { return m_cursorMode; }
    bool compactContextMenu() const { return m_compactContextMenu; }
    bool isolateProperties() const { return m_isolateProperties; }
    QStringList contextMenuQuickActions() const { return m_contextMenuQuickActions; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setBlur(bool enabled);
    Q_INVOKABLE void setTransparency(bool enabled);
    Q_INVOKABLE void setCursorMode(const QString &mode);
    Q_INVOKABLE void setCompactContextMenu(bool enabled);
    Q_INVOKABLE void setIsolateProperties(bool enabled);
    Q_INVOKABLE void toggleContextMenuQuickAction(const QString &actionId, bool enabled);

Q_SIGNALS:
    void changed();

private:
    bool write(bool transparency, bool blur);
    bool writeContextMenu(bool compactBar, bool isolateProps, const QStringList &quickActions);

    bool m_transparency = false;
    bool m_blur = false;
    QString m_cursorMode = QStringLiteral("follow-theme");
    bool m_compactContextMenu = true;
    bool m_isolateProperties = true;
    QStringList m_contextMenuQuickActions = {
        QStringLiteral("cut"), QStringLiteral("copy"), QStringLiteral("paste"),
        QStringLiteral("rename"), QStringLiteral("trash")
    };
    KConfigWatcher::Ptr m_watcher;
};

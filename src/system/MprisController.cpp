#include "MprisController.hpp"

#include "player/MpvPlayerItem.hpp"
#include "player/PlaybackController.hpp"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>

namespace {
constexpr const char *kMprisPath = "/org/mpris/MediaPlayer2";
constexpr const char *kMprisPlayerIface = "org.mpris.MediaPlayer2.Player";
} // namespace

MprisController::MprisController(PlaybackController *playback, QObject *parent)
    : QObject(parent)
    , m_playback(playback)
{
    new MprisRootAdaptor(this);
    new MprisPlayerAdaptor(this);

    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        bus.registerObject(QLatin1String(kMprisPath), this);
        const QString baseName = QStringLiteral("org.mpris.MediaPlayer2.jellyfin_tv");
        if (!bus.registerService(baseName)) {
            bus.registerService(QStringLiteral("%1.instance%2").arg(baseName).arg(QCoreApplication::applicationPid()));
        }
    }

    auto syncState = [this]() {
        QVariantMap changed;
        const QString status = playbackStatus();
        if (status != m_lastStatus) {
            m_lastStatus = status;
            changed.insert(QStringLiteral("PlaybackStatus"), status);
        }
        const QString title = m_playback ? m_playback->title() : QString();
        if (title != m_lastTitle) {
            m_lastTitle = title;
            changed.insert(QStringLiteral("Metadata"), metadata());
        }
        const bool next = canGoNext();
        if (next != m_lastCanGoNext) {
            m_lastCanGoNext = next;
            changed.insert(QStringLiteral("CanGoNext"), next);
        }
        if (!changed.isEmpty()) {
            notifyPropertiesChanged(changed);
        }
    };

    if (m_playback) {
        connect(m_playback, &PlaybackController::stateChanged, this, syncState);
        connect(m_playback, &PlaybackController::pausedChanged, this, syncState);
        connect(m_playback, &PlaybackController::nextEpisodeChanged, this, syncState);
        connect(m_playback, &PlaybackController::playerAttached, this, syncState);
    }

    m_lastStatus = playbackStatus();
    m_lastTitle = m_playback ? m_playback->title() : QString();
    m_lastCanGoNext = canGoNext();
}

QString MprisController::playbackStatus() const
{
    if (!m_playback || !m_playback->active()) {
        return QStringLiteral("Stopped");
    }
    if (m_playback->player() && m_playback->player()->paused()) {
        return QStringLiteral("Paused");
    }
    return QStringLiteral("Playing");
}

QVariantMap MprisController::metadata() const
{
    QVariantMap map;
    map.insert(QStringLiteral("mpris:trackid"),
               QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/jellyfin/track/active"))));
    if (m_playback && !m_playback->title().isEmpty()) {
        map.insert(QStringLiteral("xesam:title"), m_playback->title());
        if (!m_playback->subtitle().isEmpty()) {
            map.insert(QStringLiteral("xesam:album"), m_playback->subtitle());
        }
    }
    return map;
}

bool MprisController::canGoNext() const
{
    return m_playback && m_playback->hasNextEpisode();
}

void MprisController::notifyPropertiesChanged(const QVariantMap &changedProps)
{
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    QDBusMessage msg = QDBusMessage::createSignal(
        QLatin1String(kMprisPath),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"));
    msg << QLatin1String(kMprisPlayerIface) << changedProps << QStringList{};
    bus.send(msg);
}

MprisRootAdaptor::MprisRootAdaptor(MprisController *parent)
    : QDBusAbstractAdaptor(parent)
{
}

MprisPlayerAdaptor::MprisPlayerAdaptor(MprisController *parent)
    : QDBusAbstractAdaptor(parent)
    , m_ctrl(parent)
{
}

QString MprisPlayerAdaptor::playbackStatus() const
{
    return m_ctrl->playbackStatus();
}

QVariantMap MprisPlayerAdaptor::metadata() const
{
    return m_ctrl->metadata();
}

bool MprisPlayerAdaptor::canGoNext() const
{
    return m_ctrl->canGoNext();
}

void MprisPlayerAdaptor::Pause()
{
    auto *pb = m_ctrl->playback();
    if (pb && pb->active() && pb->player()) {
        pb->player()->setPaused(true);
    }
}

void MprisPlayerAdaptor::Play()
{
    auto *pb = m_ctrl->playback();
    if (pb && pb->active() && pb->player()) {
        pb->player()->setPaused(false);
    }
}

void MprisPlayerAdaptor::PlayPause()
{
    auto *pb = m_ctrl->playback();
    if (pb && pb->active() && pb->player()) {
        pb->player()->togglePause();
    }
}

void MprisPlayerAdaptor::Stop()
{
    auto *pb = m_ctrl->playback();
    if (pb && pb->active()) {
        pb->stop();
    }
}

void MprisPlayerAdaptor::Next()
{
    auto *pb = m_ctrl->playback();
    if (pb && pb->hasNextEpisode()) {
        pb->playNextEpisode();
    }
}

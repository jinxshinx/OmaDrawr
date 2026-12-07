#include "iconchooser.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QUrl>

namespace {

QString requestToken() {
  static quint64 serial = 0;
  return QStringLiteral("omadrawr_%1_%2")
      .arg(QCoreApplication::applicationPid())
      .arg(++serial);
}

QString requestPath(const QString &token) {
  QString sender = QDBusConnection::sessionBus().baseService();
  if (sender.startsWith(':'))
    sender.remove(0, 1);
  sender.replace('.', '_').replace('-', '_');
  return QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2")
      .arg(sender, token);
}

} // namespace

IconChooser::IconChooser(QObject *parent) : QObject(parent) {
  m_timeout.setSingleShot(true);
  m_timeout.setInterval(120000);
  connect(&m_timeout, &QTimer::timeout, this,
          [this] { fail(tr("The icon picker did not respond")); });
}

void IconChooser::choose(const QString &title) {
  if (m_busy) {
    failed(tr("The icon picker is already open"));
    return;
  }

  QDBusConnection bus = QDBusConnection::sessionBus();
  if (!bus.isConnected()) {
    failed(tr("The desktop file chooser is unavailable"));
    return;
  }

  const QString token = requestToken();
  m_requestPath = requestPath(token);
  if (!bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"),
                   m_requestPath,
                   QStringLiteral("org.freedesktop.portal.Request"),
                   QStringLiteral("Response"), this,
                   SLOT(handleResponse(uint, QVariantMap)))) {
    failed(tr("Could not listen for the icon picker response"));
    return;
  }

  QVariantMap options{
      {"handle_token", token},
      {"multiple", false},
      {"modal", true},
      {"accept_label", tr("Choose")},
  };
  QDBusMessage message = QDBusMessage::createMethodCall(
      QStringLiteral("org.freedesktop.portal.Desktop"),
      QStringLiteral("/org/freedesktop/portal/desktop"),
      QStringLiteral("org.freedesktop.portal.FileChooser"),
      QStringLiteral("OpenFile"));
  message << QString() << title << options;

  m_busy = true;
  m_timeout.start();
  auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(message), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this,
          [this, watcher](QDBusPendingCallWatcher *) {
            const QDBusMessage reply = watcher->reply();
            watcher->deleteLater();
            if (reply.type() == QDBusMessage::ErrorMessage) {
              fail(reply.errorMessage());
              return;
            }
            if (!m_busy)
              return;
            const QVariant first = reply.arguments().value(0);
            const QDBusObjectPath returnedPath = first.value<QDBusObjectPath>();
            if (!returnedPath.path().isEmpty() &&
                returnedPath.path() != m_requestPath) {
              QDBusConnection bus = QDBusConnection::sessionBus();
              bus.disconnect(QStringLiteral("org.freedesktop.portal.Desktop"),
                             m_requestPath,
                             QStringLiteral("org.freedesktop.portal.Request"),
                             QStringLiteral("Response"), this,
                             SLOT(handleResponse(uint, QVariantMap)));
              m_requestPath = returnedPath.path();
              bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"),
                          m_requestPath,
                          QStringLiteral("org.freedesktop.portal.Request"),
                          QStringLiteral("Response"), this,
                          SLOT(handleResponse(uint, QVariantMap)));
            }
          });
}

void IconChooser::handleResponse(uint response, const QVariantMap &results) {
  if (response != 0) {
    finish();
    canceled();
    return;
  }
  const QStringList uris = results.value("uris").toStringList();
  if (uris.isEmpty()) {
    finish();
    canceled();
    return;
  }
  const QUrl url(uris.first());
  if (!url.isLocalFile()) {
    fail(tr("The selected icon is not a local file"));
    return;
  }
  finish();
  fileChosen(url.toLocalFile());
}

void IconChooser::finish() {
  m_timeout.stop();
  if (!m_requestPath.isEmpty()) {
    QDBusConnection::sessionBus().disconnect(
        QStringLiteral("org.freedesktop.portal.Desktop"), m_requestPath,
        QStringLiteral("org.freedesktop.portal.Request"),
        QStringLiteral("Response"), this,
        SLOT(handleResponse(uint, QVariantMap)));
  }
  m_requestPath.clear();
  m_busy = false;
}

void IconChooser::fail(const QString &message) {
  finish();
  failed(message);
}

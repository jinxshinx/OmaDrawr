#pragma once

#include <QObject>
#include <QTimer>

class QDBusPendingCallWatcher;

class IconChooser : public QObject {
  Q_OBJECT

public:
  explicit IconChooser(QObject *parent = nullptr);

  Q_INVOKABLE void choose(const QString &title);

signals:
  void fileChosen(const QString &path);
  void canceled();
  void failed(const QString &message);

private slots:
  void handleResponse(uint response, const QVariantMap &results);

private:
  void finish();
  void fail(const QString &message);

  bool m_busy = false;
  QString m_requestPath;
  QTimer m_timeout;
};

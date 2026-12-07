#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QTemporaryDir>
#include <QTimer>

#include <memory>

class Theme;

class BrandIcon : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString source READ source NOTIFY sourceChanged)
  Q_PROPERTY(QString iconPath READ iconPath NOTIFY iconPathChanged)

public:
  explicit BrandIcon(Theme *theme, const QString &themeDirectory = {},
                     const QString &cacheRoot = {},
                     const QString &renderer = {},
                     const QString &publishedIconPath = {},
                     QObject *parent = nullptr);

  QString source() const { return m_source; }
  QString iconPath() const { return m_iconPath; }

  Q_INVOKABLE void refresh();

signals:
  void sourceChanged();
  void iconPathChanged();
  void rendered(bool success);

private:
  bool publishRenderedIcon(const QString &renderedPath,
                           const QString &cacheFile);
  void finishRender();

  QString m_themeDirectory;
  QString m_cacheRoot;
  QString m_renderer;
  QString m_publishedIconPath;
  QString m_source = QStringLiteral("qrc:/omadrawr.svg");
  QString m_iconPath;
  QProcess m_process;
  QTimer m_timeout;
  std::unique_ptr<QTemporaryDir> m_work;
  bool m_renderAgain = false;
  quint64 m_revision = 0;
};

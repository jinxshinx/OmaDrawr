#include "brandicon.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrl>

#include "theme.h"

BrandIcon::BrandIcon(Theme *theme, const QString &themeDirectory,
                     const QString &cacheRoot, const QString &renderer,
                     const QString &publishedIconPath, QObject *parent)
    : QObject(parent),
      m_themeDirectory(themeDirectory.isEmpty()
                           ? (qEnvironmentVariableIsEmpty("XDG_STATE_HOME")
                                  ? QDir::homePath() + "/.local/state"
                                  : qEnvironmentVariable("XDG_STATE_HOME")) +
                                 "/omarchy/current/theme"
                           : themeDirectory),
      m_cacheRoot(cacheRoot.isEmpty() ? QStandardPaths::writableLocation(
                                            QStandardPaths::CacheLocation) +
                                            "/brand-icon"
                                      : cacheRoot),
      m_renderer(renderer.isEmpty() ? QStandardPaths::findExecutable(
                                          "omarchy-theme-set-templates")
                                    : renderer),
      m_publishedIconPath(publishedIconPath) {
  m_timeout.setSingleShot(true);
  m_timeout.setInterval(5000);
  connect(&m_timeout, &QTimer::timeout, this, [this] {
    if (m_process.state() != QProcess::NotRunning)
      m_process.kill();
  });
  connect(&m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
          this, [this](int, QProcess::ExitStatus) { finishRender(); });
  connect(&m_process, &QProcess::errorOccurred, this,
          [this](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart)
              return;
            m_timeout.stop();
            m_work.reset();
            emit rendered(false);
            if (m_renderAgain) {
              m_renderAgain = false;
              refresh();
            }
          });
  if (theme)
    connect(theme, &Theme::changed, this, &BrandIcon::refresh);
  refresh();
}

void BrandIcon::refresh() {
  if (m_renderer.isEmpty() || !QFileInfo(m_renderer).isExecutable()) {
    emit rendered(false);
    return;
  }
  if (!QFileInfo(m_themeDirectory + "/colors.toml").isFile()) {
    emit rendered(false);
    return;
  }
  if (m_process.state() != QProcess::NotRunning) {
    m_renderAgain = true;
    return;
  }

  m_work = std::make_unique<QTemporaryDir>(QDir::tempPath() +
                                           "/omadrawr-brand-XXXXXX");
  if (!m_work->isValid()) {
    emit rendered(false);
    return;
  }
  const QString setDirectory = m_work->path() + "/set";
  const QString outDirectory = m_work->path() + "/out";
  if (!QDir().mkpath(setDirectory) || !QDir().mkpath(outDirectory)) {
    emit rendered(false);
    return;
  }

  QFile templateFile(QStringLiteral(":/omadrawr.svg.tpl"));
  QSaveFile stagedTemplate(setDirectory + "/OmaDrawr.svg.tpl");
  if (!templateFile.open(QIODevice::ReadOnly) ||
      !stagedTemplate.open(QIODevice::WriteOnly) ||
      stagedTemplate.write(templateFile.readAll()) < 0 ||
      !stagedTemplate.commit()) {
    emit rendered(false);
    return;
  }

  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  if (qEnvironmentVariableIsEmpty("OMARCHY_PATH"))
    environment.insert("OMARCHY_PATH", "/usr/share/omarchy");
  m_process.setProcessEnvironment(environment);
  m_process.start(m_renderer,
                  {"--icons", m_themeDirectory, outDirectory, setDirectory});
  m_timeout.start();
}

void BrandIcon::finishRender() {
  m_timeout.stop();
  const QString renderedPath =
      m_work ? m_work->path() + "/out/OmaDrawr.svg" : QString();
  const QFileInfo renderedInfo(renderedPath);
  bool success = false;

  if (m_process.exitStatus() == QProcess::NormalExit &&
      m_process.exitCode() == 0 && renderedInfo.isFile() &&
      renderedInfo.size() > 0) {
    QFile source(renderedPath);
    if (source.open(QIODevice::ReadOnly) && QDir().mkpath(m_cacheRoot)) {
      const QString cacheFile = m_cacheRoot + "/OmaDrawr.svg";
      QSaveFile target(cacheFile);
      target.setDirectWriteFallback(false);
      const QByteArray bytes = source.readAll();
      if (target.open(QIODevice::WriteOnly) &&
          target.write(bytes) == bytes.size() && target.commit()) {
        m_iconPath = cacheFile;
        m_source = QUrl::fromLocalFile(cacheFile).toString() +
                   "?rev=" + QString::number(++m_revision);
        publishRenderedIcon(renderedPath, cacheFile);
        success = true;
        emit iconPathChanged();
        emit sourceChanged();
      }
    }
  }

  m_work.reset();
  emit rendered(success);
  if (m_renderAgain) {
    m_renderAgain = false;
    refresh();
  }
}

bool BrandIcon::publishRenderedIcon(const QString &renderedPath,
                                    const QString &cacheFile) {
  if (m_publishedIconPath.isEmpty() || m_publishedIconPath == cacheFile)
    return false;

  QFile source(renderedPath);
  if (!source.open(QIODevice::ReadOnly))
    return false;

  const QFileInfo targetInfo(m_publishedIconPath);
  if (targetInfo.exists() && (!targetInfo.isFile() || targetInfo.isSymLink()))
    return false;
  if (!QDir().mkpath(targetInfo.absolutePath()))
    return false;

  QSaveFile target(m_publishedIconPath);
  target.setDirectWriteFallback(false);
  const QByteArray bytes = source.readAll();
  if (!target.open(QIODevice::WriteOnly) ||
      target.write(bytes) != bytes.size() || !target.commit())
    return false;

  return true;
}

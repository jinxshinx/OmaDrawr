#include "iconresolver.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QUrl>

namespace {

QString themeDirectory(const QStringList &roots, const QString &theme) {
  if (theme.isEmpty())
    return {};
  for (const QString &root : roots) {
    const QString candidate = root + "/" + theme;
    if (QFileInfo(candidate + "/index.theme").isFile())
      return candidate;
  }
  return {};
}

QStringList inheritedThemes(const QString &directory) {
  QSettings settings(directory + "/index.theme", QSettings::IniFormat);
  QStringList inherited = settings.value("Icon Theme/Inherits").toStringList();
  if (inherited.size() == 1 && inherited.first().contains(','))
    inherited = inherited.first().split(',', Qt::SkipEmptyParts);
  for (QString &theme : inherited)
    theme = theme.trimmed();
  inherited.removeAll({});
  return inherited;
}

int candidateScore(const QString &path) {
  const QString lower = path.toLower();
  int score = lower.endsWith(".svg") ? 100 : lower.endsWith(".png") ? 60 : 20;
  if (lower.contains("/apps/"))
    score += 25;
  else if (lower.contains("/devices/"))
    score += 20;
  else if (lower.contains("/categories/"))
    score += 10;
  else if (lower.contains("/mimetypes/"))
    score -= 5;

  static const QRegularExpression sizePattern(R"(/(\d+)x\1/)");
  const auto match = sizePattern.match(lower);
  if (match.hasMatch()) {
    const int size = match.captured(1).toInt();
    score -= qAbs(size - 64) / 16;
  }
  return score;
}

} // namespace

IconResolver::IconResolver(const QString &home, const QString &dataHome,
                           const QStringList &dataDirs,
                           const QStringList &explicitRoots,
                           const QString &nativeIconDirectory)
    : m_home(home), m_dataHome(dataHome), m_dataDirs(dataDirs),
      m_nativeIconDirectory(nativeIconDirectory) {
  if (!explicitRoots.isEmpty()) {
    m_roots = explicitRoots;
  } else {
    m_roots << m_home + "/.icons" << m_dataHome + "/icons";
    for (const QString &dataDir : m_dataDirs)
      if (!dataDir.isEmpty())
        m_roots << dataDir + "/icons";
    m_roots.removeDuplicates();
  }
}

void IconResolver::setThemeName(const QString &themeName) {
  const QString next = themeName.trimmed();
  if (next == m_themeName)
    return;
  m_themeName = next;
  rebuildIndex();
}

QStringList IconResolver::themeChain() const {
  QStringList chain;
  QStringList queue{m_themeName};
  while (!queue.isEmpty() && chain.size() < 12) {
    const QString theme = queue.takeFirst();
    if (theme.isEmpty() || chain.contains(theme))
      continue;
    chain << theme;
    const QString directory = themeDirectory(m_roots, theme);
    if (!directory.isEmpty())
      queue << inheritedThemes(directory);
  }
  if (!chain.contains("hicolor"))
    chain << "hicolor";
  return chain;
}

void IconResolver::rebuildIndex() {
  m_index.clear();
  m_indexThemeOrder.clear();
  m_indexRootOrder.clear();
  const QStringList chain = themeChain();
  int themeOrder = 0;
  for (const QString &theme : chain) {
    int rootOrder = 0;
    for (const QString &root : m_roots) {
      const QString directory = root + "/" + theme;
      if (!QFileInfo(directory).isDir()) {
        ++rootOrder;
        continue;
      }
      QDirIterator it(directory, {"*.svg", "*.png", "*.xpm"}, QDir::Files,
                      QDirIterator::Subdirectories);
      while (it.hasNext()) {
        const QString path = it.next();
        const QString name = QFileInfo(path).completeBaseName();
        const QString current = m_index.value(name);
        if (current.isEmpty()) {
          m_index.insert(name, path);
          m_indexThemeOrder.insert(name, themeOrder);
          m_indexRootOrder.insert(name, rootOrder);
          continue;
        }
        const int currentThemeOrder = m_indexThemeOrder.value(name, 1000);
        const int currentRootOrder = m_indexRootOrder.value(name, 1000);
        if (themeOrder < currentThemeOrder ||
            (themeOrder == currentThemeOrder && rootOrder < currentRootOrder) ||
            (themeOrder == currentThemeOrder && rootOrder == currentRootOrder &&
             betterCandidate(path, current))) {
          m_index.insert(name, path);
          m_indexThemeOrder.insert(name, themeOrder);
          m_indexRootOrder.insert(name, rootOrder);
        }
      }
      ++rootOrder;
    }
    ++themeOrder;
  }

  for (const QString &dataDir : m_dataDirs) {
    const QString pixmaps = dataDir + "/pixmaps";
    if (!QFileInfo(pixmaps).isDir())
      continue;
    QDirIterator it(pixmaps, {"*.svg", "*.png", "*.xpm"}, QDir::Files);
    while (it.hasNext()) {
      const QString path = it.next();
      const QString name = QFileInfo(path).completeBaseName();
      if (!m_index.contains(name)) {
        m_index.insert(name, path);
        m_indexThemeOrder.insert(name, 999);
        m_indexRootOrder.insert(name, 999);
      }
    }
  }
}

QString IconResolver::normalizedName(const QString &icon) {
  QString name = icon.trimmed();
  const QString suffix = QFileInfo(name).suffix().toLower();
  if (suffix == "svg" || suffix == "png" || suffix == "xpm")
    name.chop(suffix.size() + 1);
  return name;
}

bool IconResolver::betterCandidate(const QString &candidate,
                                   const QString &current) {
  return candidateScore(candidate) > candidateScore(current);
}

QString IconResolver::resolve(const QString &icon) const {
  const QString value = icon.trimmed();
  if (value.isEmpty())
    return fallback();

  QUrl url(value);
  if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile())
    return QUrl::fromLocalFile(QFileInfo(url.toLocalFile()).absoluteFilePath())
        .toString();
  if (QFileInfo(value).isAbsolute() && QFileInfo(value).isFile())
    return QUrl::fromLocalFile(value).toString();

  const QString name = normalizedName(value);
  if (!m_nativeIconDirectory.isEmpty()) {
    for (const QString &suffix :
         {QStringLiteral(".svg"), QStringLiteral(".png"),
          QStringLiteral(".xpm")}) {
      const QString native = m_nativeIconDirectory + "/" + name + suffix;
      if (QFileInfo(native).isFile())
        return QUrl::fromLocalFile(native).toString();
    }
  }
  const QString found = m_index.value(name);
  if (!found.isEmpty() && QFileInfo(found).isFile())
    return QUrl::fromLocalFile(found).toString();

  return fallback();
}

QString IconResolver::fallback() const {
  const QString generic = m_index.value("application-x-executable");
  if (!generic.isEmpty() && QFileInfo(generic).isFile())
    return QUrl::fromLocalFile(generic).toString();
  return QStringLiteral("qrc:/application-x-executable.svg");
}

#include "backend.h"

#include "desktopentry.h"
#include "theme.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSvgRenderer>
#include <QTemporaryDir>
#include <QUrl>

#include <algorithm>
#include <memory>

namespace {

constexpr auto managerMarker = "X-OmaDrawr-Managed=true";
constexpr auto legacyManagerMarker =
    "X-Omarchy-App-Drawer-Manager-Managed=true";

struct Candidate {
  QString path;
  QString relativePath;
  int rootIndex = 0;
  bool user = false;
};

QString safeIdName(const QString &id) {
  return QString::fromLatin1(QUrl::toPercentEncoding(id));
}

bool pathInside(const QString &path, const QString &directory) {
  const QString root = QDir(directory).absolutePath() + "/";
  return QDir::cleanPath(path).startsWith(root);
}

QString defaultStateHome(const QString &home) {
  const QString state = qEnvironmentVariable("XDG_STATE_HOME");
  return state.isEmpty() ? home + "/.local/state" : state;
}

QString defaultDataHome(const QString &home) {
  const QString data = qEnvironmentVariable("XDG_DATA_HOME");
  return data.isEmpty() ? home + "/.local/share" : data;
}

QStringList defaultDataDirs() {
  QString value = qEnvironmentVariable("XDG_DATA_DIRS");
  if (value.isEmpty())
    value = "/usr/local/share:/usr/share";
  QStringList dirs = value.split(':', Qt::SkipEmptyParts);
  dirs.removeDuplicates();
  return dirs;
}

bool copyBytesAtomically(const QString &sourcePath, const QString &targetPath) {
  QFile source(sourcePath);
  if (!source.open(QIODevice::ReadOnly) ||
      !QDir().mkpath(QFileInfo(targetPath).absolutePath()))
    return false;
  QSaveFile target(targetPath);
  target.setDirectWriteFallback(false);
  const QByteArray bytes = source.readAll();
  return target.open(QIODevice::WriteOnly) &&
         target.write(bytes) == bytes.size() && target.commit();
}

bool iconReferencesPath(const QString &icon, const QString &path) {
  if (icon == path)
    return true;
  const QUrl url(icon);
  return url.isLocalFile() &&
         QDir::cleanPath(url.toLocalFile()) == QDir::cleanPath(path);
}

} // namespace

Backend::Backend(QObject *parent) : Backend(Paths{}, parent) {}

Backend::~Backend() {
  if (m_themeProcess.state() != QProcess::NotRunning) {
    m_themeProcess.terminate();
    if (!m_themeProcess.waitForFinished(1000))
      m_themeProcess.kill();
  }
  if (m_pendingTemplateProcess &&
      m_pendingTemplateProcess->state() != QProcess::NotRunning) {
    m_pendingTemplateProcess->kill();
    m_pendingTemplateProcess->waitForFinished(1000);
  }
}

Backend::Backend(const Paths &paths, QObject *parent)
    : QAbstractListModel(parent), m_paths(paths),
      m_iconResolver(m_paths.home, m_paths.dataHome, m_paths.dataDirs,
                     m_paths.iconRoots, m_paths.nativeIconDirectory) {
  normalizePaths();
  m_localeName =
      m_paths.localeName.isEmpty() ? QLocale().name() : m_paths.localeName;
  m_iconResolver =
      IconResolver(m_paths.home, m_paths.dataHome, m_paths.dataDirs,
                   m_paths.iconRoots, m_paths.nativeIconDirectory);

  m_autoTheme = m_paths.iconTheme.isEmpty();
  if (m_autoTheme) {
    const QString engineTheme = QIcon::themeName();
    if (!engineTheme.isEmpty())
      applyIconTheme(engineTheme);
    startIconThemeQuery();
  } else {
    applyIconTheme(m_paths.iconTheme);
  }

  connect(
      &m_themeProcess,
      qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
      [this](int, QProcess::ExitStatus) {
        QString theme =
            QString::fromUtf8(m_themeProcess.readAllStandardOutput()).trimmed();
        if (theme.startsWith('\'') && theme.endsWith('\''))
          theme = theme.mid(1, theme.size() - 2);
        if (!theme.isEmpty())
          applyIconTheme(theme);
      });
  connect(&m_watcher, &QFileSystemWatcher::fileChanged, this,
          [this](const QString &path) {
            if (path.endsWith("icons.revision"))
              refreshIcons();
            if (path == m_launcherHidesPath)
              reloadEntries();
            rearmExternalWatches();
            if (path.endsWith("/dconf/user"))
              startIconThemeQuery();
          });
  connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this,
          [this] { rearmExternalWatches(); });

  reloadEntries();
  rearmExternalWatches();
}

void Backend::followTheme(Theme *theme) {
  if (m_theme)
    disconnect(m_theme, nullptr, this, nullptr);
  m_theme = theme;
  if (!m_theme)
    return;
  connect(m_theme, &Theme::changed, this, [this] {
    regenerateCustomTemplateIcons();
    if (m_pendingIconTemplatePath.isEmpty())
      return;
    if (m_pendingTemplateProcess) {
      m_pendingTemplateProcess->disconnect(this);
      if (m_pendingTemplateProcess->state() != QProcess::NotRunning)
        m_pendingTemplateProcess->kill();
      m_pendingTemplateProcess.clear();
    }
    m_pendingIconRendering = true;
    const int generation = ++m_pendingIconGeneration;
    const QString renderedPath =
        m_pendingIconTemplatePath.left(m_pendingIconTemplatePath.size() - 4);
    emit pendingIconChanged();
    renderIconTemplate(m_pendingIconEntryId, m_pendingIconTemplatePath,
                       renderedPath, true, generation);
  });
  regenerateCustomTemplateIcons();
}

void Backend::normalizePaths() {
  if (m_paths.home.isEmpty())
    m_paths.home = QDir::homePath();
  if (m_paths.dataHome.isEmpty())
    m_paths.dataHome = defaultDataHome(m_paths.home);
  if (m_paths.dataDirs.isEmpty())
    m_paths.dataDirs = defaultDataDirs();
  if (m_paths.stateHome.isEmpty())
    m_paths.stateHome = defaultStateHome(m_paths.home);

  m_paths.home = QDir(m_paths.home).absolutePath();
  m_paths.dataHome = QDir(m_paths.dataHome).absolutePath();
  for (QString &dir : m_paths.dataDirs)
    dir = QDir(dir).absolutePath();
  m_paths.stateHome = QDir(m_paths.stateHome).absolutePath();
  if (m_paths.nativeIconDirectory.isEmpty())
    m_paths.nativeIconDirectory = m_paths.stateHome + "/omarchy/current/icons";
  if (m_paths.themeDirectory.isEmpty())
    m_paths.themeDirectory = m_paths.stateHome + "/omarchy/current/theme";
  if (m_paths.templateRenderer.isEmpty())
    m_paths.templateRenderer =
        QStandardPaths::findExecutable("omarchy-theme-set-templates");
  if (m_paths.customIconRoot.isEmpty())
    m_paths.customIconRoot = m_paths.dataHome + "/omadrawr/icons";
  m_paths.customIconRoot = QDir(m_paths.customIconRoot).absolutePath();
  if (m_paths.launcherHidesPath.isEmpty()) {
    const QString omarchyPath = qEnvironmentVariableIsEmpty("OMARCHY_PATH")
                                    ? QStringLiteral("/usr/share/omarchy")
                                    : qEnvironmentVariable("OMARCHY_PATH");
    m_paths.launcherHidesPath = omarchyPath + "/default/omarchy/launcher.hides";
  }
  m_launcherHidesPath = QFileInfo(m_paths.launcherHidesPath).absoluteFilePath();
  if (m_paths.desktopNames.isEmpty()) {
    const QString desktop =
        QStringList{qEnvironmentVariable("XDG_CURRENT_DESKTOP"),
                    qEnvironmentVariable("XDG_SESSION_DESKTOP"),
                    qEnvironmentVariable("DESKTOP_SESSION")}
            .join(':');
    m_desktopNames = desktop.split(':', Qt::SkipEmptyParts);
  } else {
    m_desktopNames = m_paths.desktopNames;
  }
  m_desktopNames.removeDuplicates();
  m_userApplications = m_paths.dataHome + "/applications";
  m_stateRoot = m_paths.stateHome + "/omadrawr";
  m_legacyStateRoot = m_paths.stateHome + "/omarchy-app-drawer-manager";
  m_customIconRoot = m_paths.customIconRoot;
  m_legacyCustomIconRoot =
      m_paths.dataHome + "/omarchy-app-drawer-manager/icons";
}

int Backend::rowCount(const QModelIndex &parent) const {
  return parent.isValid() ? 0 : m_visibleRows.size();
}

QVariant Backend::data(const QModelIndex &index, int role) const {
  if (!index.isValid() || index.row() < 0 ||
      index.row() >= m_visibleRows.size())
    return {};
  const Entry &entry = m_entries.at(m_visibleRows.at(index.row()));
  switch (role) {
  case Qt::DisplayRole:
  case DisplayNameRole:
    return entry.displayName;
  case EntryIdRole:
    return entry.id;
  case DefaultNameRole:
    return entry.defaultName;
  case OriginalNameRole:
    return entry.originalName;
  case FileNameRole:
    return entry.fileName;
  case IconNameRole:
    return entry.iconName;
  case HiddenRole:
    return entry.hidden;
  case CanEditRole:
    return entry.canEdit;
  case OwnershipRole:
    return entry.ownership;
  case NameChangedRole:
    return entry.nameChanged;
  case VisibilityChangedRole:
    return entry.visibilityChanged;
  case LocalizedRole:
    return entry.localized;
  case StatusRole:
    return entry.status;
  case DrawerStateRole:
    return entry.drawerState;
  case VisibilityDetailRole:
    return entry.visibilityDetail;
  case VisibilityToggleAvailableRole:
    return entry.visibilityToggleAvailable;
  case CanRestoreOriginalRole:
    return entry.canRestoreOriginal;
  case HasCustomIconRole:
    return entry.hasCustomIcon;
  case CanRestoreIconRole:
    return entry.canRestoreIcon;
  default:
    return {};
  }
}

QHash<int, QByteArray> Backend::roleNames() const {
  return {
      {EntryIdRole, "entryId"},
      {DisplayNameRole, "displayName"},
      {DefaultNameRole, "defaultName"},
      {OriginalNameRole, "originalName"},
      {FileNameRole, "fileName"},
      {IconNameRole, "iconName"},
      {HiddenRole, "hidden"},
      {CanEditRole, "canEdit"},
      {OwnershipRole, "ownership"},
      {NameChangedRole, "nameChanged"},
      {VisibilityChangedRole, "visibilityChanged"},
      {LocalizedRole, "localized"},
      {StatusRole, "status"},
      {DrawerStateRole, "drawerState"},
      {VisibilityDetailRole, "visibilityDetail"},
      {VisibilityToggleAvailableRole, "visibilityToggleAvailable"},
      {CanRestoreOriginalRole, "canRestoreOriginal"},
      {HasCustomIconRole, "hasCustomIcon"},
      {CanRestoreIconRole, "canRestoreIcon"},
  };
}

int Backend::selectedIndex() const {
  for (int row = 0; row < m_visibleRows.size(); ++row)
    if (m_entries.at(m_visibleRows.at(row)).id == m_selectedId)
      return row;
  return m_visibleRows.isEmpty() ? -1 : 0;
}

void Backend::setSelectedIndex(int index) {
  if (m_visibleRows.isEmpty()) {
    m_selectedId.clear();
  } else {
    index = std::clamp(index, 0, static_cast<int>(m_visibleRows.size()) - 1);
    m_selectedId = m_entries.at(m_visibleRows.at(index)).id;
  }
  emit selectedIndexChanged();
  emit selectedEntryChanged();
}

void Backend::selectEntry(const QString &id) {
  if (rowForId(id) < 0)
    return;
  m_selectedId = id;
  emit selectedIndexChanged();
  emit selectedEntryChanged();
}

QVariantMap Backend::selectedEntry() const {
  const int visibleRow = selectedIndex();
  if (visibleRow < 0 || visibleRow >= m_visibleRows.size())
    return {};
  const Entry &entry = m_entries.at(m_visibleRows.at(visibleRow));
  return {
      {"entryId", entry.id},
      {"displayName", entry.displayName},
      {"defaultName", entry.defaultName},
      {"originalName", entry.originalName},
      {"originalIcon", entry.originalIcon},
      {"customIconPath", entry.customIconPath},
      {"fileName", entry.fileName},
      {"iconName", entry.iconName},
      {"iconSource", iconSource(entry.iconName)},
      {"hidden", entry.hidden},
      {"drawerState", entry.drawerState},
      {"visibilityDetail", entry.visibilityDetail},
      {"visibilityToggleAvailable", entry.visibilityToggleAvailable},
      {"userLevel", entry.userLevel},
      {"hasSystemOriginal", entry.hasSystemOriginal},
      {"canRestoreOriginal", entry.canRestoreOriginal},
      {"hasCustomIcon", entry.hasCustomIcon},
      {"canRestoreIcon", entry.canRestoreIcon},
      {"canEdit", entry.canEdit},
      {"ownership", entry.ownership},
      {"nameChanged", entry.nameChanged},
      {"visibilityChanged", entry.visibilityChanged},
      {"localized", entry.localized},
      {"status", entry.status},
      {"path", entry.userPath},
  };
}

QString Backend::pendingIconSource() const {
  return m_pendingIconPath.isEmpty()
             ? QString()
             : QUrl::fromLocalFile(m_pendingIconPath).toString();
}

QVariantList Backend::originalRestorePreview() const {
  QVariantList preview;
  for (const Entry &entry : m_entries) {
    if (!entry.userLevel || !entry.hasSystemOriginal)
      continue;
    QString reason;
    if (QFileInfo(entry.originalPath).isSymLink() ||
        !QFileInfo(entry.originalPath).isFile())
      reason = tr("The original system entry is unavailable or unsafe");
    else if (!QFileInfo(entry.userPath).isFile() ||
             QFileInfo(entry.userPath).isSymLink())
      reason = tr("The user-level override is not a safe regular file");
    else
      reason = tr("The override will be backed up and removed; the original "
                  "entry will become active");
    preview << QVariantMap{{"entryId", entry.id},
                           {"displayName", entry.displayName},
                           {"originalName", entry.originalName},
                           {"canRestore", entry.canRestoreOriginal},
                           {"reason", reason},
                           {"userPath", entry.userPath},
                           {"originalPath", entry.originalPath}};
  }
  return preview;
}

int Backend::originalRestoreCandidateCount() const {
  int count = 0;
  for (const Entry &entry : m_entries)
    count += entry.userLevel && entry.hasSystemOriginal;
  return count;
}

int Backend::originalRestoreAvailableCount() const {
  int count = 0;
  for (const Entry &entry : m_entries)
    count += entry.canRestoreOriginal;
  return count;
}

void Backend::setSearchText(const QString &text) {
  const QString clean = text.trimmed();
  if (clean == m_searchText)
    return;
  m_searchText = clean;
  rebuildVisibleRows();
  emit searchTextChanged();
}

void Backend::refresh() {
  const QString oldSelection = m_selectedId;
  reloadEntries();
  if (rowForId(oldSelection) >= 0)
    m_selectedId = oldSelection;
  rebuildVisibleRows();
}

void Backend::clearMessages() {
  m_lastError.clear();
  m_lastStatus.clear();
  emit messagesChanged();
}

void Backend::setError(const QString &message) {
  m_lastStatus.clear();
  m_lastError = message;
  emit messagesChanged();
}

void Backend::setStatus(const QString &message) {
  m_lastError.clear();
  m_lastStatus = message;
  emit messagesChanged();
}

bool Backend::desktopBool(const QString &value) {
  return value.compare("true", Qt::CaseInsensitive) == 0;
}

QSet<QString> Backend::readLauncherHides() const {
  QSet<QString> hidden;
  QFile file(m_launcherHidesPath);
  if (!file.open(QIODevice::ReadOnly) || file.size() > 256 * 1024)
    return hidden;
  const QStringList lines =
      QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts);
  for (QString id : lines) {
    id = id.trimmed();
    if (id.endsWith(".desktop"))
      id.chop(8);
    if (!id.isEmpty())
      hidden.insert(id);
  }
  return hidden;
}

bool Backend::desktopListMatches(const QString &value) const {
  for (QString entry : value.split(';', Qt::SkipEmptyParts)) {
    entry = entry.trimmed();
    if (!entry.isEmpty() && m_desktopNames.contains(entry))
      return true;
  }
  return false;
}

void Backend::evaluateVisibility(Entry &entry, const DesktopFile &file,
                                 bool validSource) const {
  QStringList reasons;
  bool blockingFilter = false;
  const bool directHidden =
      validSource && (desktopBool(file.value("NoDisplay")) ||
                      desktopBool(file.value("Hidden")));

  if (!validSource) {
    blockingFilter = true;
    reasons << (file.error.isEmpty() ? tr("Desktop entry is malformed")
                                     : file.error);
  } else {
    if (file.value("Name").trimmed().isEmpty()) {
      blockingFilter = true;
      reasons << tr("Desktop entry has no displayed name");
    }
    if (file.value("Exec").trimmed().isEmpty()) {
      blockingFilter = true;
      reasons << tr("Desktop entry has no Exec command");
    } else {
      const QString tryExec = file.value("TryExec").trimmed();
      if (!tryExec.isEmpty()) {
        const bool found =
            QFileInfo(tryExec).isAbsolute()
                ? QFileInfo(tryExec).isExecutable()
                : !QStandardPaths::findExecutable(tryExec).isEmpty();
        if (!found) {
          blockingFilter = true;
          reasons << tr("TryExec is unavailable: %1").arg(tryExec);
        }
      }
    }
    if (m_launcherHides.contains(entry.id)) {
      blockingFilter = true;
      reasons << tr("Excluded by Omarchy launcher.hides");
    }
    const QString onlyShowIn = file.value("OnlyShowIn");
    if (!onlyShowIn.isEmpty() && !desktopListMatches(onlyShowIn)) {
      blockingFilter = true;
      reasons
          << tr("OnlyShowIn does not match this desktop: %1").arg(onlyShowIn);
    }
    const QString notShowIn = file.value("NotShowIn");
    if (!notShowIn.isEmpty() && desktopListMatches(notShowIn)) {
      blockingFilter = true;
      reasons << tr("NotShowIn excludes this desktop: %1").arg(notShowIn);
    }
  }

  QStringList hiddenReasons;
  if (validSource && desktopBool(file.value("NoDisplay")))
    hiddenReasons << QStringLiteral("NoDisplay=true");
  if (validSource && desktopBool(file.value("Hidden")))
    hiddenReasons << QStringLiteral("Hidden=true");

  entry.hidden = directHidden;
  if (blockingFilter) {
    entry.drawerState = "excluded";
    reasons += hiddenReasons;
    entry.visibilityDetail = reasons.join(QStringLiteral("; "));
  } else if (directHidden) {
    entry.drawerState = "hidden";
    entry.visibilityDetail = hiddenReasons.join(QStringLiteral("; "));
  } else {
    entry.drawerState = "visible";
    entry.visibilityDetail = tr("Eligible for the Omarchy application drawer");
  }
  entry.visibilityToggleAvailable = !blockingFilter;
}

void Backend::reloadEntries() {
  m_launcherHides = readLauncherHides();
  QList<Candidate> candidates;
  QStringList roots{m_userApplications};
  for (const QString &dir : m_paths.dataDirs)
    roots << dir + "/applications";

  for (int rootIndex = 0; rootIndex < roots.size(); ++rootIndex) {
    const QString root = roots.at(rootIndex);
    if (!QFileInfo(root).isDir())
      continue;
    QDirIterator it(root, {"*.desktop"}, QDir::Files,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
      const QString path = it.next();
      const QString relative = QDir(root).relativeFilePath(path);
      if (relative.isEmpty() || relative.startsWith(".."))
        continue;
      candidates << Candidate{path, relative, rootIndex, rootIndex == 0};
    }
  }
  std::sort(candidates.begin(), candidates.end(),
            [](const Candidate &left, const Candidate &right) {
              if (left.rootIndex != right.rootIndex)
                return left.rootIndex < right.rootIndex;
              return left.relativePath < right.relativePath;
            });

  QHash<QString, QList<Candidate>> byId;
  QStringList ids;
  for (const Candidate &candidate : candidates) {
    QString id = candidate.relativePath;
    if (!id.endsWith(".desktop"))
      continue;
    id.chop(8);
    id.replace('/', '-');
    if (!byId.contains(id))
      ids << id;
    byId[id] << candidate;
  }

  QList<Entry> entries;
  for (const QString &id : ids) {
    const QList<Candidate> sameId = byId.value(id);
    if (sameId.isEmpty())
      continue;
    const Candidate winner = sameId.first();
    auto originalIt = std::find_if(
        sameId.cbegin(), sameId.cend(),
        [](const Candidate &candidate) { return !candidate.user; });
    const Candidate original =
        originalIt == sameId.cend() ? winner : *originalIt;
    const DesktopFile currentFile = readDesktopFile(winner.path);
    const DesktopFile originalFile = readDesktopFile(original.path);

    if (currentFile.valid && !currentFile.isApplication())
      continue;

    Entry entry;
    entry.id = id;
    entry.relativePath = winner.relativePath;
    entry.fileName = QFileInfo(winner.relativePath).fileName();
    entry.sourcePath = original.path;
    entry.originalPath = original.path;
    entry.hasSystemOriginal = !original.user;
    entry.userLevel = winner.user;
    entry.userPath = winner.user
                         ? winner.path
                         : m_userApplications + "/" + original.relativePath;
    entry.iconName = currentFile.value("Icon");
    entry.ownership = "system";
    entry.canEdit = true;

    State state = readState(id);
    populateLegacyIconState(state);
    const bool userFile = winner.user;
    const bool symlink = QFileInfo(winner.path).isSymLink();
    const bool oursMarker =
        hasDesktopEntryMarker(currentFile.text, managerMarker) ||
        hasDesktopEntryMarker(currentFile.text, legacyManagerMarker);

    if (userFile) {
      if (symlink) {
        entry.ownership = "override";
        entry.status =
            tr("Symbolic-link user override; original-entry restoration is "
               "unavailable here");
      } else if (oursMarker && state.valid) {
        entry.ownership = "managed";
        entry.status = tr("Managed by OmaDrawr");
      } else if (original.user) {
        entry.ownership = "user";
        entry.status = tr("This is a user-level application entry");
      } else {
        entry.ownership = "override";
        entry.status = tr("User-level override; the original entry is "
                          "available");
      }
      entry.canEdit = entry.ownership == "managed" || entry.ownership == "user";
    }
    entry.canRestoreOriginal = entry.userLevel && entry.hasSystemOriginal &&
                               QFileInfo(winner.path).isFile() && !symlink &&
                               QFileInfo(original.path).isFile() &&
                               !QFileInfo(original.path).isSymLink() &&
                               pathInside(winner.path, m_userApplications);

    if (!currentFile.valid) {
      entry.ownership = "invalid";
      entry.canEdit = false;
      entry.status = currentFile.error;
      entry.displayName = id;
      entry.defaultName = id;
      entry.originalName = originalFile.valid ? originalFile.value("Name") : id;
      evaluateVisibility(entry, currentFile, false);
    } else {
      entry.displayName = currentFile.effectiveName(m_localeName);
      entry.defaultName = currentFile.value("Name");
      if (entry.displayName.isEmpty())
        entry.displayName = id;
      if (entry.defaultName.isEmpty()) {
        entry.defaultName = entry.displayName;
        entry.ownership = "invalid";
        entry.canEdit = false;
        entry.status = tr("Desktop entry has no Name field");
      }
      entry.localized = entry.displayName != entry.defaultName;
      entry.hidden = desktopBool(currentFile.value("NoDisplay")) ||
                     desktopBool(currentFile.value("Hidden"));
      entry.originalName = state.valid          ? state.originalName
                           : originalFile.valid ? originalFile.value("Name")
                                                : entry.defaultName;
      if (entry.originalName.isEmpty())
        entry.originalName = entry.defaultName;
      const bool originalNoDisplay =
          state.valid ? state.originalNoDisplay
                      : originalFile.valid &&
                            desktopBool(originalFile.value("NoDisplay"));
      const bool originalHidden =
          state.valid
              ? state.originalHidden
              : originalFile.valid && desktopBool(originalFile.value("Hidden"));
      entry.nameChanged = entry.defaultName != entry.originalName;
      entry.visibilityChanged =
          desktopBool(currentFile.value("NoDisplay")) != originalNoDisplay ||
          desktopBool(currentFile.value("Hidden")) != originalHidden;
      evaluateVisibility(entry, currentFile, true);
    }
    entry.originalIcon =
        state.valid ? state.originalIcon : originalFile.value("Icon");
    entry.customIconPath = state.valid ? state.customIconPath : QString();
    entry.customIconTemplatePath =
        state.valid ? state.customIconTemplatePath : QString();
    entry.hasCustomIcon =
        !entry.customIconPath.isEmpty() &&
        iconReferencesPath(currentFile.value("Icon"), entry.customIconPath);
    entry.customIconIsTemplate =
        entry.hasCustomIcon && !entry.customIconTemplatePath.isEmpty();
    entry.canRestoreIcon = entry.hasCustomIcon && entry.canEdit;
    entry.visibilityToggleAvailable =
        entry.visibilityToggleAvailable && entry.canEdit;
    entries << entry;
  }

  std::sort(entries.begin(), entries.end(),
            [](const Entry &left, const Entry &right) {
              const auto rank = [](const Entry &entry) {
                if (entry.ownership == "invalid")
                  return 3;
                if (entry.drawerState == "visible")
                  return 0;
                if (entry.drawerState == "hidden")
                  return 1;
                return 2;
              };
              if (rank(left) != rank(right))
                return rank(left) < rank(right);
              const int nameOrder = QString::compare(
                  left.displayName, right.displayName, Qt::CaseInsensitive);
              return nameOrder == 0 ? left.id < right.id : nameOrder < 0;
            });

  beginResetModel();
  m_entries = std::move(entries);
  m_visibleRows.clear();
  endResetModel();
  emit entriesChanged();
  rebuildVisibleRows();
  emit originalRestorePreviewChanged();
}

void Backend::rebuildVisibleRows() {
  const QString needle = m_searchText.toCaseFolded();
  const QString previous = m_selectedId;
  beginResetModel();
  m_visibleRows.clear();
  for (int index = 0; index < m_entries.size(); ++index) {
    const Entry &entry = m_entries.at(index);
    const QString haystack =
        QStringList{entry.displayName, entry.originalName, entry.defaultName,
                    entry.id, entry.fileName}
            .join(' ')
            .toCaseFolded();
    if (needle.isEmpty() || haystack.contains(needle))
      m_visibleRows << index;
  }
  endResetModel();

  if (rowForId(previous) < 0)
    m_selectedId = m_visibleRows.isEmpty()
                       ? QString()
                       : m_entries.at(m_visibleRows.first()).id;
  emit entriesChanged();
  emit selectedIndexChanged();
  emit selectedEntryChanged();
}

int Backend::rowForId(const QString &id) const {
  for (int row = 0; row < m_visibleRows.size(); ++row)
    if (m_entries.at(m_visibleRows.at(row)).id == id)
      return row;
  return -1;
}

const Backend::Entry *Backend::entryForId(const QString &id) const {
  for (const Entry &entry : m_entries)
    if (entry.id == id)
      return &entry;
  return nullptr;
}

QString Backend::statePath(const QString &id) const {
  return m_stateRoot + "/entries/" + safeIdName(id) + ".json";
}

QString Backend::legacyStatePath(const QString &id) const {
  return m_legacyStateRoot + "/entries/" + safeIdName(id) + ".json";
}

Backend::State Backend::readState(const QString &id) const {
  State state;
  QFile file(statePath(id));
  if (!file.exists())
    file.setFileName(legacyStatePath(id));
  if (!file.open(QIODevice::ReadOnly) || file.size() > 256 * 1024)
    return state;
  const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
  const int schema = object.value("schema").toInt();
  if ((schema != 1 && schema != 2 && schema != 3 && schema != 4) ||
      object.value("id").toString() != id)
    return state;
  state.valid = true;
  state.schema = schema;
  state.id = id;
  state.sourcePath = object.value("sourcePath").toString();
  state.originalName = object.value("originalName").toString();
  state.originalNoDisplay = object.value("originalNoDisplay").toBool();
  state.originalHidden = object.value("originalHidden").toBool();
  state.originalIcon = object.value("originalIcon").toString();
  state.originalIconPresent = object.value("originalIconPresent").toBool();
  state.customIconPath = object.value("customIconPath").toString();
  state.customIconTemplatePath =
      object.value("customIconTemplatePath").toString();
  state.customIconDesktopFile =
      object.value("customIconDesktopFile").toString();
  state.userOnly = object.value("userOnly").toBool();
  state.originalSnapshotPath = object.value("originalSnapshotPath").toString();
  return state;
}

void Backend::populateLegacyIconState(State &state) const {
  if (!state.valid || state.schema >= 2)
    return;
  QString originalPath = state.sourcePath;
  if (state.userOnly && !state.originalSnapshotPath.isEmpty() &&
      QFileInfo(state.originalSnapshotPath).isFile())
    originalPath = state.originalSnapshotPath;
  const DesktopFile original = readDesktopFile(originalPath);
  state.originalIconPresent = original.values.contains("Icon");
  state.originalIcon = original.value("Icon");
  state.customIconPath.clear();
  state.customIconTemplatePath.clear();
  state.customIconDesktopFile.clear();
  state.schema = 4;
}

bool Backend::backup(const QString &path, const QString &id,
                     const QString &reason, QString *error,
                     QString *backupPath) {
  const QFileInfo source(path);
  if (!source.isFile() || source.isSymLink()) {
    *error = tr("Cannot back up %1 because it is not a regular file").arg(path);
    return false;
  }
  const QString directory = m_stateRoot + "/backups/" + safeIdName(id);
  if (!QDir().mkpath(directory)) {
    *error = tr("Cannot create backup directory %1").arg(directory);
    return false;
  }
  const QString stamp =
      QDateTime::currentDateTimeUtc().toString("yyyyMMddTHHmmsszzz");
  QString target = directory + "/" + stamp + "-" + reason + ".desktop";
  int suffix = 1;
  while (QFileInfo::exists(target))
    target = directory + "/" + stamp + "-" + reason + "-" +
             QString::number(suffix++) + ".desktop";
  if (!QFile::copy(path, target)) {
    *error = tr("Could not create backup %1").arg(target);
    return false;
  }
  QFile::setPermissions(target, source.permissions());
  if (backupPath)
    *backupPath = target;
  return true;
}

bool Backend::writeDesktopFile(const QString &path, const QString &text,
                               QString *error) {
  if (QFileInfo(path).isSymLink()) {
    *error = tr("Refusing to write through a symbolic link: %1").arg(path);
    return false;
  }
  const QFileInfo info(path);
  if (!QDir().mkpath(info.absolutePath())) {
    *error = tr("Cannot create directory %1").arg(info.absolutePath());
    return false;
  }
  QSaveFile file(path);
  file.setDirectWriteFallback(false);
  if (!file.open(QIODevice::WriteOnly)) {
    *error = tr("Cannot open %1 for writing: %2").arg(path, file.errorString());
    return false;
  }
  const QByteArray bytes = text.toUtf8();
  if (file.write(bytes) != bytes.size() || !file.commit()) {
    *error =
        tr("Could not finish writing %1: %2").arg(path, file.errorString());
    return false;
  }
  return true;
}

bool Backend::writeState(const State &state, QString *error) {
  const QString path = statePath(state.id);
  if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
    *error = tr("Cannot create recovery-data directory");
    return false;
  }
  const QJsonObject object{
      {"schema", 4},
      {"id", state.id},
      {"sourcePath", state.sourcePath},
      {"originalName", state.originalName},
      {"originalNoDisplay", state.originalNoDisplay},
      {"originalHidden", state.originalHidden},
      {"originalIcon", state.originalIcon},
      {"originalIconPresent", state.originalIconPresent},
      {"customIconPath", state.customIconPath},
      {"customIconTemplatePath", state.customIconTemplatePath},
      {"customIconDesktopFile", state.customIconDesktopFile},
      {"userOnly", state.userOnly},
      {"originalSnapshotPath", state.originalSnapshotPath},
  };
  QSaveFile file(path);
  file.setDirectWriteFallback(false);
  if (!file.open(QIODevice::WriteOnly)) {
    *error = tr("Cannot save recovery data: %1").arg(file.errorString());
    return false;
  }
  const QByteArray bytes =
      QJsonDocument(object).toJson(QJsonDocument::Indented);
  if (file.write(bytes) != bytes.size() || !file.commit()) {
    *error = tr("Cannot finish recovery data: %1").arg(file.errorString());
    return false;
  }
  return true;
}

bool Backend::mutateEntry(const QString &id, const QString &operation,
                          const QString &value, QString *error,
                          const QString &customIconPath,
                          bool updateCustomIconPath,
                          const QString &customIconTemplatePath,
                          const QString &customIconDesktopFile) {
  const Entry *entry = entryForId(id);
  if (!entry) {
    *error = tr("Application entry no longer exists");
    return false;
  }
  if (!entry->canEdit) {
    *error = entry->status.isEmpty() ? tr("This application entry is read-only")
                                     : entry->status;
    return false;
  }

  const bool firstManagedWrite =
      entry->ownership == "system" || entry->ownership == "user";
  const QString sourcePath =
      firstManagedWrite ? entry->originalPath : entry->userPath;
  DesktopFile document = readDesktopFile(sourcePath);
  if (!document.valid || !document.isApplication()) {
    *error = tr("The source desktop entry cannot be read safely");
    return false;
  }

  State state;
  if (firstManagedWrite) {
    state.valid = true;
    state.schema = 4;
    state.id = id;
    state.sourcePath = entry->originalPath;
    state.originalName = document.value("Name");
    state.originalNoDisplay = desktopBool(document.value("NoDisplay"));
    state.originalHidden = desktopBool(document.value("Hidden"));
    state.originalIconPresent = document.values.contains("Icon");
    state.originalIcon = document.value("Icon");
    state.userOnly = entry->ownership == "user";
  } else {
    state = readState(id);
    if (!state.valid) {
      *error = tr("Recovery data for this entry is missing");
      return false;
    }
    populateLegacyIconState(state);
  }
  if (updateCustomIconPath) {
    state.customIconPath = customIconPath;
    state.customIconTemplatePath = customIconTemplatePath;
    state.customIconDesktopFile = customIconDesktopFile;
  }

  QString firstBackupPath;
  if (!backup(sourcePath, id,
              firstManagedWrite ? "packaged-before-first-edit" : "before-edit",
              error, &firstBackupPath))
    return false;
  if (firstManagedWrite && state.userOnly)
    state.originalSnapshotPath = firstBackupPath;

  QString nextText = document.text;
  if (operation == "name")
    nextText = setDesktopEntryValue(nextText, "Name", value);
  else if (operation == "visible") {
    nextText = setDesktopEntryValue(nextText, "NoDisplay", value);
    if (value == "false" && document.values.contains("Hidden"))
      nextText = setDesktopEntryValue(nextText, "Hidden", "false");
  } else if (operation == "icon") {
    nextText = setDesktopEntryValue(nextText, "Icon", value);
  } else if (operation == "restore-icon") {
    nextText = state.originalIconPresent
                   ? setDesktopEntryValue(nextText, "Icon", state.originalIcon)
                   : removeDesktopEntryValue(nextText, "Icon");
  } else {
    *error = tr("Unknown entry operation");
    return false;
  }
  nextText =
      removeDesktopEntryValue(nextText, "X-Omarchy-App-Drawer-Manager-Managed");
  nextText = setDesktopEntryValue(nextText, "X-OmaDrawr-Managed", "true");

  const QString writeTarget =
      firstManagedWrite && !state.userOnly
          ? m_userApplications + "/" + entry->relativePath
          : entry->userPath;
  if (updateCustomIconPath)
    state.customIconDesktopFile = writeTarget;
  const bool created = !QFileInfo::exists(writeTarget);
  if (!writeDesktopFile(writeTarget, nextText, error))
    return false;
  if (!writeState(state, error)) {
    if (created)
      QFile::remove(writeTarget);
    else
      writeDesktopFile(writeTarget, document.text, error);
    return false;
  }

  const QString oldSelection = m_selectedId;
  reloadEntries();
  if (rowForId(oldSelection) >= 0)
    m_selectedId = oldSelection;
  rebuildVisibleRows();
  if (operation == "name")
    setStatus(tr("Application name updated"));
  else if (operation == "visible")
    setStatus(tr("Application visibility updated"));
  else if (operation == "icon")
    setStatus(tr("Application icon updated"));
  else
    setStatus(tr("Original application icon restored"));
  return true;
}

bool Backend::renameEntry(const QString &id, const QString &name) {
  QString clean = name;
  clean.replace('\r', ' ').replace('\n', ' ').replace('\t', ' ');
  clean = clean.simplified();
  if (clean.isEmpty()) {
    setError(tr("A displayed name cannot be empty"));
    return false;
  }
  if (clean.size() > 160) {
    setError(tr("A displayed name cannot be longer than 160 characters"));
    return false;
  }
  QString error;
  if (!mutateEntry(id, "name", clean, &error)) {
    setError(error);
    return false;
  }
  return true;
}

bool Backend::setEntryVisible(const QString &id, bool visible) {
  QString error;
  if (!mutateEntry(id, "visible", visible ? "false" : "true", &error)) {
    setError(error);
    return false;
  }
  return true;
}

bool Backend::prepareCustomIcon(const QString &id, const QString &sourcePath) {
  const Entry *entry = entryForId(id);
  if (!entry || !entry->canEdit) {
    setError(tr("This application entry is read-only"));
    return false;
  }
  discardPendingCustomIcon();

  const QFileInfo source(sourcePath);
  if (!source.isAbsolute() || !source.isFile() || source.isSymLink()) {
    setError(tr("Choose a regular PNG, SVG, or Omarchy template file"));
    return false;
  }
  if (source.size() <= 0 || source.size() > 16 * 1024 * 1024) {
    setError(tr("The icon file must be between 1 byte and 16 MB"));
    return false;
  }
  const QString suffix = source.suffix().toLower();
  const bool templateSource =
      source.fileName().endsWith(".svg.tpl", Qt::CaseInsensitive);
  if (!templateSource && suffix != "png" && suffix != "svg") {
    setError(tr("Only PNG, SVG, and Omarchy SVG templates are supported"));
    return false;
  }
  if (!templateSource && suffix == "svg") {
    QSvgRenderer renderer(source.absoluteFilePath());
    if (!renderer.isValid()) {
      setError(tr("The selected SVG file is not valid"));
      return false;
    }
  } else if (!templateSource) {
    QImageReader reader(source.absoluteFilePath());
    if (!reader.canRead()) {
      setError(tr("The selected PNG file is not valid"));
      return false;
    }
  }

  QFile file(source.absoluteFilePath());
  if (!file.open(QIODevice::ReadOnly)) {
    setError(tr("The selected icon file cannot be read"));
    return false;
  }
  const QByteArray bytes = file.readAll();
  const QString digest = QString::fromLatin1(
      QCryptographicHash::hash(bytes, QCryptographicHash::Sha256)
          .toHex()
          .left(16));
  if (!QDir().mkpath(m_customIconRoot)) {
    setError(tr("Could not create the custom icon directory"));
    return false;
  }
  const QString assetStem =
      m_customIconRoot + "/" + safeIdName(id) + "-" + digest;
  const QString destination =
      assetStem + (templateSource ? ".svg.tpl" : "." + suffix);
  if (source.absoluteFilePath() != destination &&
      !QFileInfo::exists(destination) &&
      !copyBytesAtomically(source.absoluteFilePath(), destination)) {
    setError(tr("Could not copy the selected icon"));
    return false;
  }

  if (templateSource) {
    m_pendingIconTemplatePath = destination;
    m_pendingIconEntryId = id;
    m_pendingIconRendering = true;
    const int generation = ++m_pendingIconGeneration;
    emit pendingIconChanged();
    setStatus(tr("Rendering the Omarchy icon template…"));
    renderIconTemplate(id, destination, assetStem + ".svg", true, generation);
    return true;
  }

  m_pendingIconPath = destination;
  m_pendingIconEntryId = id;
  emit pendingIconChanged();
  setStatus(tr("Icon selected; preview it before applying"));
  return true;
}

bool Backend::applyPendingCustomIcon() {
  if (!hasPendingIcon()) {
    setError(tr("Choose an icon before applying it"));
    return false;
  }
  if (m_pendingIconRendering) {
    setError(tr("Wait for the icon template to finish rendering"));
    return false;
  }
  const QString id = m_pendingIconEntryId;
  const QString destination = m_pendingIconPath;
  const QString templateSource = m_pendingIconTemplatePath;
  const QString desktopValue =
      templateSource.isEmpty() ? destination
                               : QUrl::fromLocalFile(destination).toString();
  const Entry *entry = entryForId(id);
  const QString previous = entry ? entry->customIconPath : QString();
  const QString previousTemplate =
      entry ? entry->customIconTemplatePath : QString();
  QString error;
  if (!mutateEntry(id, "icon", desktopValue, &error, destination, true,
                   templateSource)) {
    setError(error);
    return false;
  }
  m_pendingIconPath.clear();
  m_pendingIconTemplatePath.clear();
  m_pendingIconEntryId.clear();
  m_pendingIconRendering = false;
  emit pendingIconChanged();
  if (previous != destination)
    cleanupCustomAsset(previous);
  if (previousTemplate != templateSource)
    cleanupCustomAsset(previousTemplate);
  setStatus(tr("Application icon updated"));
  return true;
}

void Backend::discardPendingCustomIcon() {
  const QString pending = m_pendingIconPath;
  const QString pendingTemplate = m_pendingIconTemplatePath;
  ++m_pendingIconGeneration;
  if (m_pendingTemplateProcess) {
    m_pendingTemplateProcess->disconnect(this);
    if (m_pendingTemplateProcess->state() != QProcess::NotRunning)
      m_pendingTemplateProcess->kill();
    m_pendingTemplateProcess.clear();
  }
  m_pendingIconPath.clear();
  m_pendingIconTemplatePath.clear();
  m_pendingIconEntryId.clear();
  m_pendingIconRendering = false;
  if (!pending.isEmpty())
    cleanupCustomAsset(pending);
  if (!pendingTemplate.isEmpty())
    cleanupCustomAsset(pendingTemplate);
  emit pendingIconChanged();
}

bool Backend::restoreOriginalIcon(const QString &id) {
  const Entry *entry = entryForId(id);
  if (!entry || !entry->canRestoreIcon) {
    setError(tr("No custom icon is available to restore"));
    return false;
  }
  const QString oldCustomIcon = entry->customIconPath;
  const QString oldTemplate = entry->customIconTemplatePath;
  QString error;
  if (!mutateEntry(id, "restore-icon", {}, &error, {}, true)) {
    setError(error);
    return false;
  }
  cleanupCustomAsset(oldCustomIcon);
  cleanupCustomAsset(oldTemplate);
  setStatus(tr("Original application icon restored"));
  return true;
}

void Backend::reportIconSelectionError(const QString &message) {
  setError(message);
}

bool Backend::customAssetIsReferenced(const QString &path) const {
  if (path.isEmpty())
    return false;
  for (const QString &stateRoot : {m_stateRoot, m_legacyStateRoot}) {
    const QDir entries(stateRoot + "/entries");
    for (const QFileInfo &info :
         entries.entryInfoList({"*.json"}, QDir::Files, QDir::Name)) {
      QFile file(info.filePath());
      if (!file.open(QIODevice::ReadOnly) || file.size() > 256 * 1024)
        continue;
      const QJsonObject state =
          QJsonDocument::fromJson(file.readAll()).object();
      if (state.value("customIconPath").toString() == path ||
          state.value("customIconTemplatePath").toString() == path)
        return true;
    }
  }
  return false;
}

bool Backend::cleanupCustomAsset(const QString &path) {
  if (path.isEmpty() ||
      (!pathInside(path, m_customIconRoot) &&
       !pathInside(path, m_legacyCustomIconRoot)) ||
      customAssetIsReferenced(path))
    return false;
  return QFile::remove(path);
}

QString Backend::templateRendererPath() const {
  return m_paths.templateRenderer.isEmpty()
             ? QStandardPaths::findExecutable("omarchy-theme-set-templates")
             : m_paths.templateRenderer;
}

QString Backend::templateThemeDirectory() const {
  return m_theme ? m_theme->themeDirectory() : m_paths.themeDirectory;
}

void Backend::renderIconTemplate(const QString &id, const QString &templatePath,
                                 const QString &renderedPath, bool pending,
                                 int generation) {
  const QString renderer = templateRendererPath();
  const QString themeDirectory = templateThemeDirectory();
  if (renderer.isEmpty() || !QFileInfo(renderer).isExecutable()) {
    finishTemplateRender(id, templatePath, renderedPath, pending, generation,
                         false,
                         tr("Omarchy's icon-template renderer is unavailable"));
    return;
  }
  if (!QFileInfo(themeDirectory + "/colors.toml").isFile()) {
    finishTemplateRender(id, templatePath, renderedPath, pending, generation,
                         false,
                         tr("The active Omarchy theme palette is unavailable"));
    return;
  }
  if (!QFileInfo(templatePath).isFile() ||
      QFileInfo(templatePath).isSymLink()) {
    finishTemplateRender(id, templatePath, renderedPath, pending, generation,
                         false,
                         tr("The selected template source is unavailable"));
    return;
  }

  auto work = std::make_shared<QTemporaryDir>(QDir::tempPath() +
                                              "/omadrawr-template-XXXXXX");
  const QString setDirectory = work->path() + "/set";
  const QString outputDirectory = work->path() + "/out";
  const QString stagedTemplate = setDirectory + "/custom.svg.tpl";
  if (!work->isValid() || !QDir().mkpath(setDirectory) ||
      !QDir().mkpath(outputDirectory) ||
      !copyBytesAtomically(templatePath, stagedTemplate)) {
    finishTemplateRender(id, templatePath, renderedPath, pending, generation,
                         false, tr("The icon template could not be prepared"));
    return;
  }

  auto *process = new QProcess(this);
  auto handled = std::make_shared<bool>(false);
  if (pending)
    m_pendingTemplateProcess = process;

  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  if (qEnvironmentVariableIsEmpty("OMARCHY_PATH"))
    environment.insert("OMARCHY_PATH", "/usr/share/omarchy");

  connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
          this,
          [this, process, work, handled, id, templatePath, renderedPath,
           pending, generation](int code, QProcess::ExitStatus status) {
            if (*handled)
              return;
            *handled = true;
            QString detail =
                QString::fromUtf8(process->readAllStandardError()).trimmed();
            const QString rendered = work->path() + "/out/custom.svg";
            bool success = status == QProcess::NormalExit && code == 0 &&
                           QFileInfo(rendered).isFile() &&
                           QFileInfo(rendered).size() > 0;
            if (success) {
              QSvgRenderer renderer(rendered);
              success = renderer.isValid();
              if (!success)
                detail = tr("The renderer did not produce a valid SVG");
              else if (!copyBytesAtomically(rendered, renderedPath)) {
                success = false;
                detail = tr("Could not store the rendered icon");
              }
            }
            process->deleteLater();
            finishTemplateRender(
                id, templatePath, renderedPath, pending, generation, success,
                detail.isEmpty() ? tr("The icon template renderer failed")
                                 : detail);
          });
  connect(process, &QProcess::errorOccurred, this,
          [this, process, work, handled, id, templatePath, renderedPath,
           pending, generation](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart || *handled)
              return;
            *handled = true;
            const QString detail = process->errorString();
            process->deleteLater();
            finishTemplateRender(id, templatePath, renderedPath, pending,
                                 generation, false, detail);
          });
  QTimer::singleShot(5000, process, [process] {
    if (process->state() != QProcess::NotRunning)
      process->kill();
  });
  process->setProcessEnvironment(environment);
  process->start(renderer,
                 {"--icons", themeDirectory, outputDirectory, setDirectory});
}

void Backend::finishTemplateRender(const QString &id,
                                   const QString &templatePath,
                                   const QString &renderedPath, bool pending,
                                   int generation, bool success,
                                   const QString &detail) {
  if (pending) {
    if (generation != m_pendingIconGeneration || id != m_pendingIconEntryId) {
      cleanupCustomAsset(templatePath);
      cleanupCustomAsset(renderedPath);
      return;
    }
    m_pendingTemplateProcess.clear();
    m_pendingIconRendering = false;
    if (success) {
      m_pendingIconPath = renderedPath;
      setStatus(tr("Icon selected; preview it before applying"));
    } else {
      cleanupCustomAsset(templatePath);
      cleanupCustomAsset(renderedPath);
      m_pendingIconTemplatePath.clear();
      m_pendingIconEntryId.clear();
      setError(
          tr("Could not render the Omarchy icon template: %1").arg(detail));
    }
    emit pendingIconChanged();
    return;
  }

  m_regeneratingTemplateIds.remove(id);
  if (success) {
    refreshIcons();
  } else {
    const Entry *entry = entryForId(id);
    const QString name = entry ? entry->displayName : id;
    setError(tr("Could not update the custom template icon for %1: %2")
                 .arg(name, detail));
  }
  if (m_regenerateTemplatesAgain && m_regeneratingTemplateIds.isEmpty()) {
    m_regenerateTemplatesAgain = false;
    QTimer::singleShot(0, this, &Backend::regenerateCustomTemplateIcons);
  }
}

void Backend::regenerateCustomTemplateIcons() {
  const QDir entriesDirectory(m_stateRoot + "/entries");
  if (!entriesDirectory.exists())
    return;

  for (const QFileInfo &info :
       entriesDirectory.entryInfoList({"*.json"}, QDir::Files, QDir::Name)) {
    QFile file(info.filePath());
    if (!file.open(QIODevice::ReadOnly) || file.size() > 256 * 1024)
      continue;
    const QString id =
        QJsonDocument::fromJson(file.readAll()).object().value("id").toString();
    const State state = readState(id);
    const Entry *entry = entryForId(id);
    if (id.isEmpty() || !state.valid ||
        state.customIconTemplatePath.isEmpty() ||
        state.customIconPath.isEmpty() || !entry || !entry->hasCustomIcon ||
        !pathInside(state.customIconTemplatePath, m_customIconRoot) ||
        !pathInside(state.customIconPath, m_customIconRoot))
      continue;
    if (m_regeneratingTemplateIds.contains(id)) {
      m_regenerateTemplatesAgain = true;
      continue;
    }
    m_regeneratingTemplateIds.insert(id);
    renderIconTemplate(id, state.customIconTemplatePath, state.customIconPath,
                       false);
  }
}

bool Backend::restoreOriginalName(const QString &id) {
  const Entry *entry = entryForId(id);
  if (!entry) {
    setError(tr("Application entry no longer exists"));
    return false;
  }
  QString error;
  if (!mutateEntry(id, "name", entry->originalName, &error)) {
    setError(error);
    return false;
  }
  setStatus(tr("Original application name restored"));
  return true;
}

bool Backend::restoreOriginalEntry(const QString &id) {
  const Entry *entry = entryForId(id);
  if (!entry) {
    setError(tr("Application entry no longer exists"));
    return false;
  }
  if (!entry->hasSystemOriginal) {
    setError(tr("No original system entry was found for this user-only "
                "application"));
    return false;
  }
  if (!entry->canRestoreOriginal) {
    setError(tr("The user-level override cannot be restored safely"));
    return false;
  }
  const QString overridePath = entry->userPath;
  if (QFileInfo(overridePath).isSymLink() ||
      !pathInside(overridePath, m_userApplications)) {
    setError(tr("Refusing to remove an unsafe override path"));
    return false;
  }
  QString error;
  QString backupPath;
  if (!backup(overridePath, id, "before-restore-original", &error,
              &backupPath)) {
    setError(error);
    return false;
  }
  if (!QFile::remove(overridePath)) {
    setError(tr("Could not remove the user-level override"));
    return false;
  }
  if (entry->ownership == "managed")
    QFile::remove(statePath(id));
  const QString oldSelection = m_selectedId;
  reloadEntries();
  m_selectedId = oldSelection;
  rebuildVisibleRows();
  m_lastRestoreBackupPath = QFileInfo(backupPath).absolutePath();
  emit originalRestorePreviewChanged();
  setStatus(tr("Original desktop entry restored"));
  return true;
}

bool Backend::restoreOriginalEntries() {
  reloadEntries();
  QList<Entry> candidates;
  for (const Entry &entry : m_entries)
    if (entry.userLevel && entry.hasSystemOriginal)
      candidates << entry;
  if (candidates.isEmpty()) {
    setError(tr("No user-level overrides with original system entries were "
                "found"));
    return false;
  }

  const QString stamp =
      QDateTime::currentDateTimeUtc().toString("yyyyMMddTHHmmsszzz");
  QString backupDirectory = m_stateRoot + "/backups/restore-original/" + stamp;
  int suffix = 1;
  while (QFileInfo::exists(backupDirectory))
    backupDirectory += "-" + QString::number(suffix++);
  const QString filesDirectory = backupDirectory + "/files";
  if (!QDir().mkpath(filesDirectory)) {
    setError(tr("Could not create the restoration backup directory"));
    return false;
  }

  QJsonArray records;
  QList<QPair<QString, QString>> restoreFiles;
  for (const Entry &entry : candidates) {
    const QFileInfo userFile(entry.userPath);
    QString backupFile;

    if (entry.canRestoreOriginal) {
      backupFile = filesDirectory + "/" + safeIdName(entry.id) + ".desktop";
      if (!QFile::copy(entry.userPath, backupFile)) {
        setError(tr("Could not back up user-level override %1").arg(entry.id));
        return false;
      }
      QFile::setPermissions(backupFile, userFile.permissions());
      restoreFiles << qMakePair(entry.userPath, backupFile);
    }

    records << QJsonObject{
        {"id", entry.id},
        {"userPath", entry.userPath},
        {"originalPath", entry.originalPath},
        {"backupFile", backupFile},
        {"hasSystemOriginal", entry.hasSystemOriginal},
        {"canRestore", entry.canRestoreOriginal},
        {"action",
         entry.canRestoreOriginal ? "remove-user-override" : "keep-unsafe"},
        {"reason", entry.canRestoreOriginal
                       ? "Remove the user override so the original entry wins"
                       : "The override could not be verified as safe"}};
  }

  if (restoreFiles.isEmpty()) {
    setError(tr("No user-level overrides could be restored safely"));
    return false;
  }

  const QString manifestPath = backupDirectory + "/manifest.json";
  const auto writeManifest = [&](const QString &status,
                                 const QString &errorText) {
    const QJsonObject manifest{{"schema", 1},
                               {"created", stamp},
                               {"status", status},
                               {"error", errorText},
                               {"entries", records}};
    QSaveFile file(manifestPath);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
      return false;
    const QByteArray bytes =
        QJsonDocument(manifest).toJson(QJsonDocument::Indented);
    return file.write(bytes) == bytes.size() && file.commit();
  };
  if (!writeManifest("backed-up", {})) {
    setError(tr("Could not write the restoration manifest"));
    return false;
  }

  QStringList removed;
  for (const auto &[path, backupPath] : restoreFiles) {
    if (!QFile::remove(path)) {
      for (const QString &removedPath : removed) {
        for (const auto &[candidatePath, candidateBackup] : restoreFiles) {
          if (candidatePath != removedPath)
            continue;
          const DesktopFile backup = readDesktopFile(candidateBackup);
          QString rollbackError;
          if (backup.valid)
            writeDesktopFile(removedPath, backup.text, &rollbackError);
          break;
        }
      }
      writeManifest("rollback", path);
      setError(tr("Could not remove %1; previous entries were restored where "
                  "possible")
                   .arg(path));
      reloadEntries();
      return false;
    }
    removed << path;
  }

  writeManifest("complete", {});
  const int restored = restoreFiles.size();
  reloadEntries();
  m_lastRestoreBackupPath = backupDirectory;
  emit originalRestorePreviewChanged();
  if (restored == 1)
    setStatus(tr("Restored 1 original desktop entry. Backup: %1")
                  .arg(backupDirectory));
  else
    setStatus(tr("Restored %1 original desktop entries. Backup: %2")
                  .arg(restored)
                  .arg(backupDirectory));
  return true;
}

QString Backend::iconSource(const QString &icon) const {
  return m_iconResolver.resolve(icon);
}

void Backend::applyIconTheme(const QString &theme) {
  if (theme.isEmpty() || theme == m_iconThemeName)
    return;
  m_iconThemeName = theme;
  QIcon::setThemeName(theme);
  m_iconResolver.setThemeName(theme);
  refreshIcons();
  emit iconThemeNameChanged();
}

void Backend::startIconThemeQuery() {
  if (!m_autoTheme || m_themeProcess.state() != QProcess::NotRunning)
    return;
  const QString gsettings = QStandardPaths::findExecutable("gsettings");
  if (gsettings.isEmpty())
    return;
  m_themeProcess.start(gsettings,
                       {"get", "org.gnome.desktop.interface", "icon-theme"});
}

void Backend::refreshIcons() {
  ++m_iconRevision;
  emit iconRevisionChanged();
  emit selectedEntryChanged();
  if (!m_visibleRows.isEmpty())
    emit dataChanged(index(0, 0), index(m_visibleRows.size() - 1, 0),
                     {IconNameRole});
}

void Backend::rearmExternalWatches() {
  if (!m_paths.watchExternal)
    return;
  const QString dconf = m_paths.home + "/.config/dconf/user";
  const QString revision =
      m_paths.stateHome + "/omarchy/current/icons.revision";
  for (const QString &path : {dconf, revision, m_launcherHidesPath}) {
    if (QFileInfo(path).isFile() && !m_watcher.files().contains(path))
      m_watcher.addPath(path);
    const QString parent = QFileInfo(path).absolutePath();
    if (QFileInfo(parent).isDir() && !m_watcher.directories().contains(parent))
      m_watcher.addPath(parent);
  }
}

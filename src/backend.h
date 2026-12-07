#pragma once

#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QStringList>
#include <QTimer>

#include "iconresolver.h"

struct DesktopFile;
class Theme;

class Backend : public QAbstractListModel {
  Q_OBJECT
  Q_PROPERTY(int count READ count NOTIFY entriesChanged)
  Q_PROPERTY(int selectedIndex READ selectedIndex WRITE setSelectedIndex NOTIFY
                 selectedIndexChanged)
  Q_PROPERTY(
      QVariantMap selectedEntry READ selectedEntry NOTIFY selectedEntryChanged)
  Q_PROPERTY(QString searchText READ searchText WRITE setSearchText NOTIFY
                 searchTextChanged)
  Q_PROPERTY(QString lastError READ lastError NOTIFY messagesChanged)
  Q_PROPERTY(QString lastStatus READ lastStatus NOTIFY messagesChanged)
  Q_PROPERTY(
      QString iconThemeName READ iconThemeName NOTIFY iconThemeNameChanged)
  Q_PROPERTY(int iconRevision READ iconRevision NOTIFY iconRevisionChanged)
  Q_PROPERTY(QVariantList originalRestorePreview READ originalRestorePreview
                 NOTIFY originalRestorePreviewChanged)
  Q_PROPERTY(
      int originalRestoreCandidateCount READ originalRestoreCandidateCount
          NOTIFY originalRestorePreviewChanged)
  Q_PROPERTY(
      int originalRestoreAvailableCount READ originalRestoreAvailableCount
          NOTIFY originalRestorePreviewChanged)
  Q_PROPERTY(
      int originalRestoreUnavailableCount READ originalRestoreUnavailableCount
          NOTIFY originalRestorePreviewChanged)
  Q_PROPERTY(QString lastRestoreBackupPath READ lastRestoreBackupPath NOTIFY
                 originalRestorePreviewChanged)
  Q_PROPERTY(QString pendingIconSource READ pendingIconSource NOTIFY
                 pendingIconChanged)
  Q_PROPERTY(
      QString pendingIconPath READ pendingIconPath NOTIFY pendingIconChanged)
  Q_PROPERTY(QString pendingIconEntryId READ pendingIconEntryId NOTIFY
                 pendingIconChanged)
  Q_PROPERTY(bool hasPendingIcon READ hasPendingIcon NOTIFY pendingIconChanged)
  Q_PROPERTY(bool pendingIconRendering READ pendingIconRendering NOTIFY
                 pendingIconChanged)

public:
  struct Paths {
    QString home;
    QString dataHome;
    QStringList dataDirs;
    QString stateHome;
    QString iconTheme;
    QStringList iconRoots;
    QString nativeIconDirectory;
    QString customIconRoot;
    QString launcherHidesPath;
    QStringList desktopNames;
    QString localeName;
    QString templateRenderer;
    QString themeDirectory;
    bool watchExternal = true;
  };

  enum Roles {
    EntryIdRole = Qt::UserRole + 1,
    DisplayNameRole,
    DefaultNameRole,
    OriginalNameRole,
    FileNameRole,
    IconNameRole,
    HiddenRole,
    CanEditRole,
    OwnershipRole,
    NameChangedRole,
    VisibilityChangedRole,
    LocalizedRole,
    StatusRole,
    DrawerStateRole,
    VisibilityDetailRole,
    VisibilityToggleAvailableRole,
    CanRestoreOriginalRole,
    HasCustomIconRole,
    CanRestoreIconRole
  };
  Q_ENUM(Roles)

  explicit Backend(QObject *parent = nullptr);
  explicit Backend(const Paths &paths, QObject *parent = nullptr);
  ~Backend() override;

  int rowCount(const QModelIndex &parent = {}) const override;
  QVariant data(const QModelIndex &index,
                int role = Qt::DisplayRole) const override;
  QHash<int, QByteArray> roleNames() const override;

  int count() const { return rowCount(); }
  int selectedIndex() const;
  void setSelectedIndex(int index);
  QVariantMap selectedEntry() const;
  QString searchText() const { return m_searchText; }
  void setSearchText(const QString &text);
  QString lastError() const { return m_lastError; }
  QString lastStatus() const { return m_lastStatus; }
  QString iconThemeName() const { return m_iconThemeName; }
  int iconRevision() const { return m_iconRevision; }
  QVariantList originalRestorePreview() const;
  int originalRestoreCandidateCount() const;
  int originalRestoreAvailableCount() const;
  int originalRestoreUnavailableCount() const {
    return originalRestoreCandidateCount() - originalRestoreAvailableCount();
  }
  QString lastRestoreBackupPath() const { return m_lastRestoreBackupPath; }
  QString pendingIconSource() const;
  QString pendingIconPath() const { return m_pendingIconPath; }
  QString pendingIconEntryId() const { return m_pendingIconEntryId; }
  bool hasPendingIcon() const { return !m_pendingIconPath.isEmpty(); }
  bool pendingIconRendering() const { return m_pendingIconRendering; }

  Q_INVOKABLE void refresh();
  void followTheme(Theme *theme);
  Q_INVOKABLE void selectEntry(const QString &id);
  Q_INVOKABLE bool renameEntry(const QString &id, const QString &name);
  Q_INVOKABLE bool setEntryVisible(const QString &id, bool visible);
  Q_INVOKABLE bool restoreOriginalName(const QString &id);
  Q_INVOKABLE bool restoreOriginalEntry(const QString &id);
  Q_INVOKABLE bool restoreOriginalEntries();
  Q_INVOKABLE bool prepareCustomIcon(const QString &id,
                                     const QString &sourcePath);
  Q_INVOKABLE bool applyPendingCustomIcon();
  Q_INVOKABLE void discardPendingCustomIcon();
  Q_INVOKABLE bool restoreOriginalIcon(const QString &id);
  Q_INVOKABLE void reportIconSelectionError(const QString &message);
  Q_INVOKABLE QString iconSource(const QString &icon) const;
  Q_INVOKABLE void clearMessages();

signals:
  void entriesChanged();
  void selectedIndexChanged();
  void selectedEntryChanged();
  void searchTextChanged();
  void messagesChanged();
  void iconThemeNameChanged();
  void iconRevisionChanged();
  void originalRestorePreviewChanged();
  void pendingIconChanged();

private:
  struct Entry {
    QString id;
    QString relativePath;
    QString fileName;
    QString sourcePath;
    QString originalPath;
    QString userPath;
    QString displayName;
    QString defaultName;
    QString originalName;
    QString originalIcon;
    QString customIconPath;
    QString customIconTemplatePath;
    QString iconName;
    QString ownership;
    QString status;
    QString drawerState;
    QString visibilityDetail;
    bool hidden = false;
    bool userLevel = false;
    bool hasSystemOriginal = false;
    bool canRestoreOriginal = false;
    bool hasCustomIcon = false;
    bool customIconIsTemplate = false;
    bool canRestoreIcon = false;
    bool visibilityToggleAvailable = false;
    bool canEdit = false;
    bool nameChanged = false;
    bool visibilityChanged = false;
    bool localized = false;
  };

  struct State {
    bool valid = false;
    int schema = 1;
    QString id;
    QString sourcePath;
    QString originalName;
    QString originalIcon;
    bool originalIconPresent = false;
    QString customIconPath;
    QString customIconTemplatePath;
    QString customIconDesktopFile;
    bool originalNoDisplay = false;
    bool originalHidden = false;
    bool userOnly = false;
    QString originalSnapshotPath;
  };

  void normalizePaths();
  void reloadEntries();
  void rebuildVisibleRows();
  int rowForId(const QString &id) const;
  const Entry *entryForId(const QString &id) const;
  QString statePath(const QString &id) const;
  QString legacyStatePath(const QString &id) const;
  State readState(const QString &id) const;
  bool writeState(const State &state, QString *error);
  bool backup(const QString &path, const QString &id, const QString &reason,
              QString *error, QString *backupPath = nullptr);
  bool writeDesktopFile(const QString &path, const QString &text,
                        QString *error);
  bool mutateEntry(const QString &id, const QString &operation,
                   const QString &value, QString *error,
                   const QString &customIconPath = {},
                   bool updateCustomIconPath = false,
                   const QString &customIconTemplatePath = {},
                   const QString &customIconDesktopFile = {});
  void setError(const QString &message);
  void setStatus(const QString &message);
  void startIconThemeQuery();
  void applyIconTheme(const QString &theme);
  void refreshIcons();
  void rearmExternalWatches();
  QSet<QString> readLauncherHides() const;
  bool desktopListMatches(const QString &value) const;
  void evaluateVisibility(Entry &entry, const DesktopFile &file,
                          bool validSource) const;
  static bool desktopBool(const QString &value);
  void populateLegacyIconState(State &state) const;
  bool customAssetIsReferenced(const QString &path) const;
  bool cleanupCustomAsset(const QString &path);
  QString templateRendererPath() const;
  QString templateThemeDirectory() const;
  void renderIconTemplate(const QString &id, const QString &templatePath,
                          const QString &renderedPath, bool pending,
                          int generation = 0);
  void regenerateCustomTemplateIcons();
  void finishTemplateRender(const QString &id, const QString &templatePath,
                            const QString &renderedPath, bool pending,
                            int generation, bool success,
                            const QString &detail);

  Paths m_paths;
  QString m_userApplications;
  QString m_stateRoot;
  QString m_legacyStateRoot;
  QString m_customIconRoot;
  QString m_legacyCustomIconRoot;
  QString m_launcherHidesPath;
  QStringList m_desktopNames;
  QSet<QString> m_launcherHides;
  QString m_localeName;
  IconResolver m_iconResolver;
  QList<Entry> m_entries;
  QList<int> m_visibleRows;
  QString m_searchText;
  QString m_selectedId;
  QString m_lastError;
  QString m_lastStatus;
  QString m_iconThemeName;
  QString m_lastRestoreBackupPath;
  QString m_pendingIconPath;
  QString m_pendingIconTemplatePath;
  QString m_pendingIconEntryId;
  bool m_pendingIconRendering = false;
  int m_pendingIconGeneration = 0;
  QPointer<QProcess> m_pendingTemplateProcess;
  QSet<QString> m_regeneratingTemplateIds;
  bool m_regenerateTemplatesAgain = false;
  QPointer<Theme> m_theme;
  int m_iconRevision = 0;
  QProcess m_themeProcess;
  QFileSystemWatcher m_watcher;
  bool m_autoTheme = true;
};

#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

class IconResolver {
public:
  IconResolver(const QString &home, const QString &dataHome,
               const QStringList &dataDirs,
               const QStringList &explicitRoots = {},
               const QString &nativeIconDirectory = {});

  void setThemeName(const QString &themeName);
  QString themeName() const { return m_themeName; }
  QString resolve(const QString &icon) const;
  QString fallback() const;

private:
  void rebuildIndex();
  QStringList themeChain() const;
  static QString normalizedName(const QString &icon);
  static bool betterCandidate(const QString &candidate, const QString &current);

  QString m_home;
  QString m_dataHome;
  QStringList m_dataDirs;
  QStringList m_roots;
  QString m_nativeIconDirectory;
  QString m_themeName;
  QHash<QString, QString> m_index;
  QHash<QString, int> m_indexThemeOrder;
  QHash<QString, int> m_indexRootOrder;
};

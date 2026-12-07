#pragma once

#include <QHash>
#include <QString>

struct DesktopFile {
  bool valid = false;
  QString error;
  QString text;
  QHash<QString, QString> values;

  QString value(const QString &key) const { return values.value(key); }
  QString effectiveName(const QString &localeName) const;
  bool isApplication() const;
};

DesktopFile readDesktopFile(const QString &path,
                            qint64 maximumBytes = 512 * 1024);
QString desktopStringEscape(const QString &value);
QString setDesktopEntryValue(const QString &text, const QString &key,
                             const QString &value);
QString removeDesktopEntryValue(const QString &text, const QString &key);
bool hasDesktopEntryMarker(const QString &text, const QString &marker);

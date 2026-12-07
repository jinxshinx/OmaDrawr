#include "desktopentry.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>

namespace {

QString unescapeDesktopString(const QString &value) {
  QString out;
  out.reserve(value.size());
  for (qsizetype i = 0; i < value.size(); ++i) {
    QChar c = value.at(i);
    if (c != '\\' || i + 1 >= value.size()) {
      out += c;
      continue;
    }
    const QChar escaped = value.at(++i);
    switch (escaped.unicode()) {
    case 's':
      out += ' ';
      break;
    case 'n':
      out += '\n';
      break;
    case 't':
      out += '\t';
      break;
    case 'r':
      out += '\r';
      break;
    case '\\':
      out += '\\';
      break;
    default:
      out += escaped;
      break;
    }
  }
  return out;
}

QStringList localeVariants(const QString &localeName) {
  QString normalized = localeName;
  normalized.replace('-', '_');
  if (normalized.isEmpty() || normalized == "C" || normalized == "POSIX")
    return {};

  QStringList variants;
  const QString baseAndRegion = normalized.section('@', 0, 0);
  const QString modifier = normalized.section('@', 1, 1);
  const QString language = baseAndRegion.section('_', 0, 0);
  const QString region = baseAndRegion.section('_', 1, 1);

  if (!modifier.isEmpty() && !region.isEmpty())
    variants << language + "_" + region + "@" + modifier;
  if (!region.isEmpty())
    variants << language + "_" + region;
  if (!modifier.isEmpty())
    variants << language + "@" + modifier;
  if (!language.isEmpty())
    variants << language;
  variants.removeDuplicates();
  return variants;
}

} // namespace

DesktopFile readDesktopFile(const QString &path, qint64 maximumBytes) {
  DesktopFile result;
  QFileInfo info(path);
  if (!info.exists() || !info.isFile()) {
    result.error =
        QStringLiteral("Desktop entry is missing or is not a regular file");
    return result;
  }
  if (info.size() > maximumBytes) {
    result.error =
        QStringLiteral("Desktop entry is larger than the safety limit");
    return result;
  }

  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    result.error = QStringLiteral("Desktop entry cannot be read");
    return result;
  }
  result.text = QString::fromUtf8(file.readAll());
  if (result.text.contains(QChar::Null)) {
    result.error = QStringLiteral("Desktop entry is not valid UTF-8 text");
    return result;
  }

  bool inDesktopEntry = false;
  bool foundDesktopEntry = false;
  const QStringList lines = result.text.split('\n');
  for (QString line : lines) {
    if (line.endsWith('\r'))
      line.chop(1);
    if (line.startsWith('[')) {
      inDesktopEntry = line == "[Desktop Entry]";
      foundDesktopEntry = foundDesktopEntry || inDesktopEntry;
      continue;
    }
    if (!inDesktopEntry || line.trimmed().isEmpty() || line.startsWith('#'))
      continue;
    const qsizetype equals = line.indexOf('=');
    if (equals <= 0)
      continue;
    const QString key = line.left(equals).trimmed();
    if (key.isEmpty())
      continue;
    result.values.insert(key, unescapeDesktopString(line.mid(equals + 1)));
  }

  if (!foundDesktopEntry) {
    result.error = QStringLiteral("Desktop entry has no [Desktop Entry] group");
    return result;
  }
  result.valid = true;
  return result;
}

QString DesktopFile::effectiveName(const QString &localeName) const {
  for (const QString &variant : localeVariants(localeName)) {
    const QString name = values.value("Name[" + variant + "]");
    if (!name.isEmpty())
      return name;
  }
  return values.value("Name");
}

bool DesktopFile::isApplication() const {
  return valid && values.value("Type") == "Application";
}

QString desktopStringEscape(const QString &value) {
  QString out = value;
  out.replace('\\', "\\\\");
  out.replace('\n', "\\n");
  out.replace('\r', "\\r");
  out.replace('\t', "\\t");
  return out;
}

QString setDesktopEntryValue(const QString &text, const QString &key,
                             const QString &value) {
  const QString lineEnding = text.contains("\r\n") ? "\r\n" : "\n";
  QString normalized = text;
  normalized.replace("\r\n", "\n");
  QStringList lines = normalized.split('\n');

  bool inDesktopEntry = false;
  bool foundDesktopEntry = false;
  bool replaced = false;
  qsizetype insertAt = -1;

  for (qsizetype i = 0; i < lines.size(); ++i) {
    const QString &line = lines.at(i);
    if (line.startsWith('[')) {
      if (inDesktopEntry && insertAt < 0)
        insertAt = i;
      inDesktopEntry = line == "[Desktop Entry]";
      foundDesktopEntry = foundDesktopEntry || inDesktopEntry;
      continue;
    }
    if (!inDesktopEntry || line.startsWith('#'))
      continue;
    const qsizetype equals = line.indexOf('=');
    if (equals <= 0)
      continue;
    if (line.left(equals).trimmed() == key) {
      if (!replaced) {
        lines[i] = key + "=" + desktopStringEscape(value);
        replaced = true;
      } else {
        lines.removeAt(i);
        --i;
      }
    }
  }

  if (!foundDesktopEntry)
    return text;

  if (!replaced) {
    if (insertAt < 0) {
      for (qsizetype i = 0; i < lines.size(); ++i) {
        if (lines.at(i).startsWith('[') && i > 0) {
          insertAt = i;
          break;
        }
      }
      if (insertAt < 0)
        insertAt = lines.size();
    }
    lines.insert(insertAt, key + "=" + desktopStringEscape(value));
  }

  QString out = lines.join('\n');
  if (!out.endsWith('\n'))
    out += '\n';
  if (lineEnding == "\r\n")
    out.replace('\n', "\r\n");
  return out;
}

QString removeDesktopEntryValue(const QString &text, const QString &key) {
  const QString lineEnding = text.contains("\r\n") ? "\r\n" : "\n";
  QString normalized = text;
  normalized.replace("\r\n", "\n");
  QStringList lines = normalized.split('\n');
  bool inDesktopEntry = false;
  for (qsizetype i = 0; i < lines.size(); ++i) {
    const QString &line = lines.at(i);
    if (line.startsWith('[')) {
      inDesktopEntry = line == "[Desktop Entry]";
      continue;
    }
    if (!inDesktopEntry || line.startsWith('#'))
      continue;
    const qsizetype equals = line.indexOf('=');
    if (equals > 0 && line.left(equals).trimmed() == key) {
      lines.removeAt(i);
      --i;
    }
  }
  QString out = lines.join('\n');
  if (lineEnding == "\r\n")
    out.replace('\n', "\r\n");
  return out;
}

bool hasDesktopEntryMarker(const QString &text, const QString &marker) {
  bool inDesktopEntry = false;
  const QStringList lines = text.split('\n');
  for (QString line : lines) {
    if (line.endsWith('\r'))
      line.chop(1);
    if (line.startsWith('[')) {
      inDesktopEntry = line == "[Desktop Entry]";
      continue;
    }
    if (inDesktopEntry && line.trimmed() == marker)
      return true;
  }
  return false;
}

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrl>
#include <QUuid>
#include <QtTest>

#include "backend.h"
#include "brandicon.h"
#include "desktopentry.h"
#include "iconchooser.h"
#include "theme.h"
#include "translator.h"

#ifndef TEST_SOURCE_DIR
#define TEST_SOURCE_DIR "tests"
#endif

namespace {

bool write(const QString &path, const QByteArray &contents) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile file(path);
  return file.open(QIODevice::WriteOnly) &&
         file.write(contents) == contents.size();
}

QByteArray read(const QString &path) {
  QFile file(path);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QByteArray hash(const QString &path) {
  return QCryptographicHash::hash(read(path), QCryptographicHash::Sha256);
}

bool copyTree(const QString &source, const QString &destination) {
  QDirIterator it(source, QDir::Files, QDirIterator::Subdirectories);
  while (it.hasNext()) {
    const QString path = it.next();
    const QString relative = QDir(source).relativeFilePath(path);
    const QString target = destination + "/" + relative;
    if (!QDir().mkpath(QFileInfo(target).absolutePath()) ||
        !QFile::copy(path, target))
      return false;
  }
  return true;
}

int lines(const QString &path) { return read(path).count('\n'); }

QString fakeHyprctl(const QString &directory) {
  const QString command = directory + "/hyprctl";
  write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() +
                     "/calls'\ncat '" + directory.toUtf8() +
                     "/response.json'\n");
  QFile::setPermissions(command,
                        QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
  return command;
}

// What a Repeater, ListView or Loader makes isn't a QObject child of the
// window, so findChild never finds it; walk the visual items instead.
QQuickItem *item(QQuickItem *from, const QString &name) {
  for (auto *child : from->childItems()) {
    if (child->objectName() == name)
      return child;
    if (auto *found = item(child, name))
      return found;
  }
  return nullptr;
}

QString dataString(const Backend &backend, int row, int role) {
  return backend.data(backend.index(row, 0), role).toString();
}

bool select(Backend &backend, const QString &id) {
  for (int row = 0; row < backend.count(); ++row) {
    if (dataString(backend, row, Backend::EntryIdRole) == id) {
      backend.setSelectedIndex(row);
      return true;
    }
  }
  return false;
}

QVariantMap selected(const Backend &backend) { return backend.selectedEntry(); }

int backupCount(const Backend::Paths &paths, const QString &id) {
  const QString directory = paths.stateHome + "/omadrawr/backups/" + id;
  return QDir(directory).entryList({"*.desktop"}, QDir::Files).size();
}

QJsonObject readCatalog(const QString &path) {
  return QJsonDocument::fromJson(read(path)).object();
}

QStringList placeholders(const QString &text) {
  static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
  QStringList found;
  for (auto it = placeholder.globalMatch(text); it.hasNext();)
    found << it.next().captured();
  found.sort();
  return found;
}

QMap<QString, bool> translatables(const QString &folder,
                                  QStringList *problems) {
  QMap<QString, bool> found;
  for (const QFileInfo &info : QDir(folder).entryInfoList(
           {"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
    QFile file(info.filePath());
    if (!file.open(QIODevice::ReadOnly))
      continue;
    const QString code = QString::fromUtf8(file.readAll());
    qsizetype i = 0;
    auto literal = [&](QString *text) {
      const QChar quote = code[i++];
      for (; i < code.size() && code[i] != quote; ++i) {
        if (code[i] == '\\' && i + 1 < code.size()) {
          const QChar escaped = code[++i];
          const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
          bool hex = false;
          const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
          if (digits && hex) {
            *text += QChar(unit);
            i += digits;
          } else {
            *text += escaped == 'n'   ? QChar('\n')
                     : escaped == 't' ? QChar('\t')
                                      : escaped;
          }
        } else {
          *text += code[i];
        }
      }
      ++i;
    };
    auto skipSpace = [&] {
      while (i < code.size() && code[i].isSpace())
        ++i;
    };
    while (i < code.size()) {
      const QChar c = code[i];
      if (code.mid(i, 2) == "//") {
        i = code.indexOf('\n', i);
        if (i < 0)
          break;
      } else if (code.mid(i, 2) == "/*") {
        i = code.indexOf("*/", i + 2);
        if (i < 0)
          break;
        i += 2;
      } else if (c == '"' || c == '\'') {
        QString skipped;
        literal(&skipped);
      } else if (c.isLetter() || c == '_') {
        const qsizetype start = i;
        while (i < code.size() &&
               (code[i].isLetterOrNumber() || code[i] == '_'))
          ++i;
        const QString word = code.mid(start, i - start);
        skipSpace();
        if ((word != "qsTr" && word != "tr") || i >= code.size() ||
            code[i] != '(')
          continue;
        ++i;
        skipSpace();
        if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
          *problems << info.fileName() +
                           ": not a literal: " + code.mid(start, 40);
          continue;
        }
        QString text;
        do {
          literal(&text);
          skipSpace();
        } while (i < code.size() && code[i] == '"');
        int depth = 0, commas = 0;
        while (i < code.size()) {
          const QChar d = code[i];
          if (d == '"' || d == '\'') {
            QString skipped;
            literal(&skipped);
            continue;
          }
          if (d == '(' || d == '[' || d == '{')
            ++depth;
          else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
            break;
          else if (d == ',' && depth == 0)
            ++commas;
          ++i;
        }
        found[text] = found.value(text) || commas >= 2;
      } else {
        ++i;
      }
    }
  }
  return found;
}

struct Environment {
  QTemporaryDir root;
  QString home;
  QString dataHome;
  QString stateHome;
  QString systemData;
  QString userApps;
  QString systemApps;
  QString iconRoot;
  QString nativeIcons;
  QString launcherHides;
  QString omarchyCurrent;
  QString themeDirectory;
  Backend::Paths paths;

  Environment() {
    home = root.path() + "/home";
    dataHome = home + "/.local/share";
    stateHome = home + "/.local/state";
    systemData = root.path() + "/system";
    userApps = dataHome + "/applications";
    systemApps = systemData + "/applications";
    iconRoot = root.path() + "/icons";
    nativeIcons = root.path() + "/native-icons";
    launcherHides = root.path() + "/launcher.hides";
    omarchyCurrent = stateHome + "/omarchy/current";
    themeDirectory = omarchyCurrent + "/theme";

    QDir().mkpath(userApps);
    QDir().mkpath(systemApps);
    QDir().mkpath(stateHome);
    copyTree(QStringLiteral(TEST_SOURCE_DIR) + "/fixtures/system/apps",
             systemApps);
    copyTree(QStringLiteral(TEST_SOURCE_DIR) + "/fixtures/user", userApps);
    copyTree(QStringLiteral(TEST_SOURCE_DIR) + "/fixtures/icons", iconRoot);
    copyTree(QStringLiteral(TEST_SOURCE_DIR) + "/fixtures/native-icons",
             nativeIcons);
    write(launcherHides, "cmake-gui\n");
    write(themeDirectory + "/colors.toml",
          "mode = \"dark\"\n"
          "background = \"#101010\"\n"
          "foreground = \"#f0f0f0\"\n"
          "accent = \"#57e389\"\n");

    paths.home = home;
    paths.dataHome = dataHome;
    paths.dataDirs = {systemData};
    paths.stateHome = stateHome;
    paths.iconTheme = "TestTheme";
    paths.iconRoots = {iconRoot};
    paths.nativeIconDirectory = nativeIcons;
    paths.launcherHidesPath = launcherHides;
    paths.desktopNames = {"Hyprland"};
    paths.localeName = "en_US";
    paths.templateRenderer =
        QStandardPaths::findExecutable("omarchy-theme-set-templates");
    paths.themeDirectory = themeDirectory;
    paths.watchExternal = false;
  }
};

} // namespace

class OmaDrawrTests : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() { QQuickStyle::setStyle("Material"); }

  void applicationIdentityAndFallbackIconArePackaged() {
    const DesktopFile desktop = readDesktopFile(
        QStringLiteral(TEST_SOURCE_DIR) + "/../share/omadrawr.desktop");
    QVERIFY2(desktop.valid, qPrintable(desktop.error));
    QCOMPARE(desktop.value("Name"), QString("OmaDrawr"));
    QCOMPARE(desktop.value("Exec"), QString("omadrawr"));
    QCOMPARE(desktop.value("Icon"), QString("omadrawr"));
    QCOMPARE(desktop.value("StartupWMClass"), QString("omadrawr"));

    const QByteArray sourceArtwork =
        read(QStringLiteral(TEST_SOURCE_DIR) + "/../icon/OmaDrawr.svg");
    QFile bundled(QStringLiteral(":/omadrawr.svg"));
    QVERIFY(bundled.open(QIODevice::ReadOnly));
    QCOMPARE(bundled.readAll(), sourceArtwork);
  }

  void omarchyTemplateRendersWithThemePalette() {
    QTemporaryDir work;
    QVERIFY(QDir().mkpath(work.path() + "/theme"));
    QVERIFY(QDir().mkpath(work.path() + "/set"));
    QVERIFY(QDir().mkpath(work.path() + "/out"));
    QVERIFY(write(work.path() + "/theme/colors.toml",
                  "mode = \"dark\"\n"
                  "background = \"#101010\"\n"
                  "foreground = \"#f0f0f0\"\n"
                  "accent = \"#57e389\"\n"));

    QFile templateResource(QStringLiteral(":/omadrawr.svg.tpl"));
    QVERIFY(templateResource.open(QIODevice::ReadOnly));
    const QByteArray templateBytes = templateResource.readAll();
    QCOMPARE(
        templateBytes,
        read(QStringLiteral(TEST_SOURCE_DIR) + "/../icon/OmaDrawr.svg.tpl"));
    QVERIFY(write(work.path() + "/set/OmaDrawr.svg.tpl", templateBytes));

    QProcess renderer;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("OMARCHY_PATH",
                       qEnvironmentVariableIsEmpty("OMARCHY_PATH")
                           ? QStringLiteral("/usr/share/omarchy")
                           : qEnvironmentVariable("OMARCHY_PATH"));
    renderer.setProcessEnvironment(environment);
    renderer.start(
        QStandardPaths::findExecutable("omarchy-theme-set-templates"),
        {"--icons", work.path() + "/theme", work.path() + "/out",
         work.path() + "/set"});
    QVERIFY(renderer.waitForFinished(5000));
    QCOMPARE(renderer.exitCode(), 0);

    const QByteArray rendered = read(work.path() + "/out/OmaDrawr.svg");
    QVERIFY(!rendered.isEmpty());
    QVERIFY(!rendered.contains("{{"));
    QVERIFY(rendered.contains("#57e389"));
    QTemporaryDir xml;
    QVERIFY(write(xml.path() + "/rendered.svg", rendered));
    QProcess xmllint;
    xmllint.start("xmllint", {"--noout", xml.path() + "/rendered.svg"});
    QVERIFY(xmllint.waitForFinished(5000));
    QCOMPARE(xmllint.exitCode(), 0);
  }

  void brandIconUsesRenderedTemplateAndThemeFallback() {
    QTemporaryDir config;
    QVERIFY(QDir().mkpath(config.path() + "/theme"));
    Theme theme(config.path());
    BrandIcon brandIcon(
        &theme, config.path() + "/theme", config.path() + "/cache",
        QStandardPaths::findExecutable("omarchy-theme-set-templates"),
        config.path() + "/published.svg");
    QCOMPARE(brandIcon.source(), QString("qrc:/omadrawr.svg"));
    QVERIFY(brandIcon.iconPath().isEmpty());

    QSignalSpy rendered(&brandIcon, &BrandIcon::rendered);
    QVERIFY(write(config.path() + "/theme/colors.toml",
                  "mode = \"dark\"\n"
                  "background = \"#101010\"\n"
                  "foreground = \"#f0f0f0\"\n"
                  "accent = \"#57e389\"\n"));
    brandIcon.refresh();
    QTRY_VERIFY(rendered.count() > 0);
    QVERIFY(rendered.last().at(0).toBool());
    QVERIFY(brandIcon.source().startsWith("file://"));
    const QString renderedFile = QUrl(brandIcon.source()).toLocalFile();
    QCOMPARE(brandIcon.iconPath(), renderedFile);
    const QByteArray renderedSvg = read(renderedFile);
    QVERIFY(!renderedSvg.contains("{{"));
    QVERIFY(renderedSvg.contains("#57e389"));
    QCOMPARE(read(config.path() + "/published.svg"), renderedSvg);
    QVERIFY(QFileInfo(renderedFile).isFile());

    const int firstRenderCount = rendered.count();
    QVERIFY(write(config.path() + "/theme/colors.toml",
                  "mode = \"dark\"\n"
                  "background = \"#101010\"\n"
                  "foreground = \"#f0f0f0\"\n"
                  "accent = \"#ff3300\"\n"));
    brandIcon.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(rendered.count() > firstRenderCount, 5000);
    QVERIFY(rendered.last().at(0).toBool());
    QCOMPARE(brandIcon.iconPath(), renderedFile);
    const QByteArray updatedSvg = read(renderedFile);
    QVERIFY(updatedSvg.contains("#ff3300"));
    QCOMPARE(read(config.path() + "/published.svg"), updatedSvg);
  }

  void desktopEntryParserReadsLocaleAndEscapes() {
    QTemporaryDir dir;
    const QString path = dir.path() + "/entry.desktop";
    QVERIFY(write(path, "[Desktop Entry]\n"
                        "Type=Application\n"
                        "Name=Default\\sName\n"
                        "Name[fr]=Nom localis\u00e9\n"
                        "Exec=thing %U\n"
                        "Categories=Utility;System;\n"));
    const DesktopFile parsed = readDesktopFile(path);
    QVERIFY2(parsed.valid, qPrintable(parsed.error));
    QVERIFY(parsed.isApplication());
    QCOMPARE(parsed.value("Name"), QString("Default Name"));
    QCOMPARE(parsed.effectiveName("fr_FR"), QString("Nom localis\u00e9"));
    QCOMPARE(parsed.effectiveName("en_US"), QString("Default Name"));
  }

  void discoveryDeduplicatesAndSearches() {
    Environment env;
    env.paths.localeName = "fr_FR";
    Backend backend(env.paths);

    QCOMPARE(backend.count(), 7);
    int alphaCount = 0;
    int externalCount = 0;
    for (int row = 0; row < backend.count(); ++row) {
      const QString id = dataString(backend, row, Backend::EntryIdRole);
      alphaCount += id == "alpha";
      externalCount += id == "external";
    }
    QCOMPARE(alphaCount, 1);
    QCOMPARE(externalCount, 1);

    backend.setSearchText("Alpha fran\u00e7ais");
    QCOMPARE(backend.count(), 1);
    QCOMPARE(dataString(backend, 0, Backend::EntryIdRole), QString("alpha"));

    backend.setSearchText("Nested Action");
    QCOMPARE(backend.count(), 1);
    QCOMPARE(dataString(backend, 0, Backend::EntryIdRole),
             QString("nested-action"));

    backend.setSearchText("malformed.desktop");
    QCOMPARE(backend.count(), 1);

    backend.setSearchText("Packaged External");
    QCOMPARE(backend.count(), 1);
    QCOMPARE(dataString(backend, 0, Backend::OwnershipRole),
             QString("override"));

    backend.setSearchText("");
    QCOMPARE(backend.count(), 7);

    QVERIFY(select(backend, "external"));
    QCOMPARE(selected(backend).value("displayName").toString(),
             QString("My External Override"));
    QCOMPARE(selected(backend).value("drawerState").toString(),
             QString("visible"));
  }

  void drawerVisibilityMirrorsOmarchyFilters() {
    Environment env;
    QVERIFY(QDir(env.systemApps).removeRecursively());
    QVERIFY(QDir(env.userApps).removeRecursively());
    QVERIFY(QDir().mkpath(env.systemApps));
    QVERIFY(QDir().mkpath(env.userApps));
    QVERIFY(
        copyTree(QStringLiteral(TEST_SOURCE_DIR) + "/fixtures/visibility/apps",
                 env.systemApps));
    QVERIFY(QFile::remove(env.launcherHides));
    QVERIFY(QFile::copy(QStringLiteral(TEST_SOURCE_DIR) +
                            "/fixtures/visibility/launcher.hides",
                        env.launcherHides));
    QVERIFY(write(env.userApps + "/cmake-gui.desktop",
                  "[Desktop Entry]\n"
                  "Type=Application\n"
                  "Name=CMake Manual Override\n"
                  "Exec=cmake-gui %f\n"
                  "Icon=CMakeSetup\n"
                  "Categories=Development;Building;\n"));

    Backend backend(env.paths);

    QVERIFY(select(backend, "cmake-gui"));
    QCOMPARE(selected(backend).value("ownership").toString(),
             QString("override"));
    QCOMPARE(selected(backend).value("canRestoreOriginal").toBool(), true);
    QCOMPARE(selected(backend).value("drawerState").toString(),
             QString("excluded"));
    QVERIFY(selected(backend)
                .value("visibilityDetail")
                .toString()
                .contains("launcher.hides"));
    QCOMPARE(selected(backend).value("visibilityToggleAvailable").toBool(),
             false);
    QVERIFY(backend.restoreOriginalEntry("cmake-gui"));
    QVERIFY(!QFileInfo::exists(env.userApps + "/cmake-gui.desktop"));
    QVERIFY(select(backend, "cmake-gui"));
    QCOMPARE(selected(backend).value("ownership").toString(),
             QString("system"));
    QCOMPARE(selected(backend).value("drawerState").toString(),
             QString("excluded"));

    QVERIFY(select(backend, "no-display"));
    QCOMPARE(selected(backend).value("drawerState").toString(),
             QString("hidden"));
    QCOMPARE(selected(backend).value("hidden").toBool(), true);
    QCOMPARE(selected(backend).value("visibilityToggleAvailable").toBool(),
             true);

    QVERIFY(select(backend, "hidden-file"));
    QCOMPARE(selected(backend).value("drawerState").toString(),
             QString("hidden"));
    QCOMPARE(selected(backend).value("hidden").toBool(), true);
    const QByteArray hiddenSourceHash =
        hash(env.systemApps + "/hidden-file.desktop");
    QVERIFY(backend.setEntryVisible("hidden-file", true));
    QVERIFY(select(backend, "hidden-file"));
    QCOMPARE(selected(backend).value("drawerState").toString(),
             QString("visible"));
    QCOMPARE(
        readDesktopFile(env.userApps + "/hidden-file.desktop").value("Hidden"),
        QString("false"));
    QCOMPARE(hiddenSourceHash, hash(env.systemApps + "/hidden-file.desktop"));
    QVERIFY(backend.restoreOriginalEntry("hidden-file"));
    QVERIFY(!QFileInfo::exists(env.userApps + "/hidden-file.desktop"));
    QVERIFY(select(backend, "hidden-file"));
    QCOMPARE(selected(backend).value("drawerState").toString(),
             QString("hidden"));

    QVERIFY(select(backend, "only-kde"));
    QCOMPARE(selected(backend).value("drawerState").toString(),
             QString("excluded"));
    QVERIFY(selected(backend)
                .value("visibilityDetail")
                .toString()
                .contains("OnlyShowIn"));

    QVERIFY(select(backend, "not-hyprland"));
    QCOMPARE(selected(backend).value("drawerState").toString(),
             QString("excluded"));
    QVERIFY(selected(backend)
                .value("visibilityDetail")
                .toString()
                .contains("NotShowIn"));

    QVERIFY(select(backend, "only-hyprland"));
    QCOMPARE(selected(backend).value("drawerState").toString(),
             QString("visible"));
    QCOMPARE(selected(backend).value("visibilityToggleAvailable").toBool(),
             true);

    QVERIFY(select(backend, "missing-exec"));
    QCOMPARE(selected(backend).value("drawerState").toString(),
             QString("excluded"));
    QVERIFY(selected(backend)
                .value("visibilityDetail")
                .toString()
                .contains("Exec"));
  }

  void malformedEntriesAreVisibleButReadOnly() {
    Environment env;
    Backend backend(env.paths);
    QVERIFY(select(backend, "malformed"));
    const QVariantMap entry = selected(backend);
    QCOMPARE(entry.value("ownership").toString(), QString("invalid"));
    QCOMPARE(entry.value("canEdit").toBool(), false);
    QVERIFY(!entry.value("status").toString().isEmpty());
    QVERIFY(!backend.renameEntry("malformed", "Cannot Rename"));
  }

  void renamePreservesEntryAndRestoresIt() {
    Environment env;
    const QString source = env.systemApps + "/alpha.desktop";
    const QByteArray sourceHash = hash(source);
    const auto sourcePermissions = QFile::permissions(source);
    Backend backend(env.paths);
    QVERIFY(select(backend, "alpha"));

    QVERIFY2(backend.renameEntry("alpha", "Renamed Alpha"),
             qPrintable(backend.lastError()));
    const QString override = env.userApps + "/alpha.desktop";
    QVERIFY(QFileInfo(override).isFile());
    const DesktopFile changed = readDesktopFile(override);
    QCOMPARE(changed.value("Name"), QString("Renamed Alpha"));
    QCOMPARE(changed.value("Name[fr]"), QString("Alpha fran\u00e7ais"));
    QCOMPARE(changed.value("Exec"), QString("alpha --flag %U"));
    QCOMPARE(changed.value("Categories"), QString("Utility;Accessories;"));
    QCOMPARE(changed.value("MimeType"), QString("text/plain;application/pdf;"));
    QCOMPARE(changed.value("X-Synthetic-Key"), QString("preserve-me"));
    QVERIFY(changed.text.contains("[Desktop Action Action1]"));
    QVERIFY(hasDesktopEntryMarker(changed.text, "X-OmaDrawr-Managed=true"));
    QCOMPARE(sourceHash, hash(source));
    QVERIFY(backupCount(env.paths, "alpha") >= 1);
    const QString backupDirectory = env.stateHome + "/omadrawr/backups/alpha";
    const QString backup =
        QDir(backupDirectory).entryList({"*.desktop"}, QDir::Files).value(0);
    QCOMPARE(QFile::permissions(backupDirectory + "/" + backup),
             sourcePermissions);
    QCOMPARE(backend.count(), 7);

    QVERIFY(select(backend, "alpha"));
    QCOMPARE(selected(backend).value("ownership").toString(),
             QString("managed"));
    QCOMPARE(selected(backend).value("canEdit").toBool(), true);
    QCOMPARE(selected(backend).value("originalName").toString(),
             QString("Alpha"));
    QCOMPARE(selected(backend).value("nameChanged").toBool(), true);

    QVERIFY(backend.restoreOriginalName("alpha"));
    QVERIFY(select(backend, "alpha"));
    QCOMPARE(selected(backend).value("displayName").toString(),
             QString("Alpha"));
    QCOMPARE(selected(backend).value("nameChanged").toBool(), false);

    QVERIFY(backend.restoreOriginalEntry("alpha"));
    QVERIFY(!QFileInfo::exists(override));
    QVERIFY(select(backend, "alpha"));
    QCOMPARE(selected(backend).value("ownership").toString(),
             QString("system"));
    QCOMPARE(sourceHash, hash(source));
  }

  void hideAndShowAreReversible() {
    Environment env;
    Backend backend(env.paths);

    QVERIFY(select(backend, "beta"));
    QCOMPARE(selected(backend).value("hidden").toBool(), true);
    QCOMPARE(selected(backend).value("drawerState").toString(),
             QString("hidden"));
    QVERIFY(backend.setEntryVisible("beta", true));
    QVERIFY(select(backend, "beta"));
    QCOMPARE(selected(backend).value("hidden").toBool(), false);
    QCOMPARE(selected(backend).value("drawerState").toString(),
             QString("visible"));
    QCOMPARE(readDesktopFile(env.userApps + "/beta.desktop").value("NoDisplay"),
             QString("false"));

    QVERIFY(backend.setEntryVisible("beta", false));
    QVERIFY(select(backend, "beta"));
    QCOMPARE(selected(backend).value("hidden").toBool(), true);
    QCOMPARE(selected(backend).value("drawerState").toString(),
             QString("hidden"));
    QCOMPARE(readDesktopFile(env.userApps + "/beta.desktop").value("NoDisplay"),
             QString("true"));
    QVERIFY(backend.restoreOriginalEntry("beta"));
    QVERIFY(!QFileInfo::exists(env.userApps + "/beta.desktop"));
    QCOMPARE(backend.count(), 7);
  }

  void existingOverridesAreReadOnlyUntilRestored() {
    Environment env;
    const QString external = env.userApps + "/external.desktop";
    const QString lacquer = env.userApps + "/lacquer.desktop";
    const QByteArray externalHash = hash(external);
    const QByteArray lacquerHash = hash(lacquer);
    Backend backend(env.paths);

    QVERIFY(select(backend, "external"));
    QCOMPARE(selected(backend).value("ownership").toString(),
             QString("override"));
    QCOMPARE(selected(backend).value("canEdit").toBool(), false);
    QCOMPARE(selected(backend).value("canRestoreOriginal").toBool(), true);
    QVERIFY(!backend.renameEntry("external", "Taken Over"));
    QCOMPARE(externalHash, hash(external));

    QVERIFY(select(backend, "lacquer"));
    QCOMPARE(selected(backend).value("ownership").toString(),
             QString("override"));
    QCOMPARE(selected(backend).value("canEdit").toBool(), false);
    QCOMPARE(selected(backend).value("canRestoreOriginal").toBool(), true);
    QVERIFY(!backend.setEntryVisible("lacquer", false));
    QCOMPARE(lacquerHash, hash(lacquer));
  }

  void legacyIdentityStateRemainsReadableAndMigratesOnWrite() {
    Environment env;
    const QString legacyState = env.stateHome + "/omarchy-app-drawer-manager";
    QVERIFY(QDir().mkpath(legacyState + "/entries"));
    QVERIFY(QDir().mkpath(legacyState + "/backups/alpha"));
    QVERIFY(write(legacyState + "/backups/alpha/legacy.desktop",
                  "[Desktop Entry]\nName=Legacy Backup\n"));
    QVERIFY(write(legacyState + "/entries/alpha.json",
                  "{\n"
                  "  \"schema\": 2,\n"
                  "  \"id\": \"alpha\",\n"
                  "  \"sourcePath\": \"" +
                      env.systemApps.toUtf8() +
                      "/alpha.desktop\",\n"
                      "  \"originalName\": \"Alpha\",\n"
                      "  \"originalNoDisplay\": false,\n"
                      "  \"originalHidden\": false,\n"
                      "  \"originalIcon\": \"test-themed\",\n"
                      "  \"originalIconPresent\": true,\n"
                      "  \"customIconPath\": \"\",\n"
                      "  \"userOnly\": false,\n"
                      "  \"originalSnapshotPath\": \"\"\n"
                      "}\n"));
    const QString legacyOverride = env.userApps + "/alpha.desktop";
    QVERIFY(write(legacyOverride,
                  "[Desktop Entry]\n"
                  "Type=Application\n"
                  "Name=Legacy Managed Name\n"
                  "Exec=alpha --flag %U\n"
                  "Icon=test-themed\n"
                  "Categories=Utility;\n"
                  "X-Omarchy-App-Drawer-Manager-Managed=true\n"));

    Backend backend(env.paths);
    QVERIFY(select(backend, "alpha"));
    QCOMPARE(selected(backend).value("ownership").toString(),
             QString("managed"));
    QCOMPARE(selected(backend).value("canEdit").toBool(), true);
    QCOMPARE(selected(backend).value("originalName").toString(),
             QString("Alpha"));
    QVERIFY(backend.renameEntry("alpha", "Migrated OmaDrawr Name"));

    const DesktopFile migrated = readDesktopFile(legacyOverride);
    QVERIFY(hasDesktopEntryMarker(migrated.text, "X-OmaDrawr-Managed=true"));
    QVERIFY(!hasDesktopEntryMarker(
        migrated.text, "X-Omarchy-App-Drawer-Manager-Managed=true"));
    QVERIFY(QFileInfo::exists(env.stateHome + "/omadrawr/entries/alpha.json"));
    QVERIFY(QFileInfo::exists(legacyState + "/entries/alpha.json"));
    QVERIFY(QFileInfo::exists(legacyState + "/backups/alpha/legacy.desktop"));
  }

  void userOnlyEntryCanBeEditedWithoutPretendingToRestoreAnOriginal() {
    Environment env;
    const QString path = env.userApps + "/useronly.desktop";
    const QByteArray before = hash(path);
    Backend backend(env.paths);

    QVERIFY(select(backend, "useronly"));
    QCOMPARE(selected(backend).value("ownership").toString(), QString("user"));
    QCOMPARE(selected(backend).value("canEdit").toBool(), true);
    QVERIFY2(backend.renameEntry("useronly", "User Renamed"),
             qPrintable(backend.lastError()));
    QVERIFY(QFileInfo::exists(path));
    const DesktopFile changed = readDesktopFile(path);
    QCOMPARE(changed.value("Name"), QString("User Renamed"));
    QCOMPARE(changed.value("X-User-Only-Key"), QString("preserve-this"));
    QVERIFY(hasDesktopEntryMarker(changed.text, "X-OmaDrawr-Managed=true"));
    QVERIFY(backupCount(env.paths, "useronly") >= 1);

    QVERIFY(select(backend, "useronly"));
    QCOMPARE(selected(backend).value("ownership").toString(),
             QString("managed"));
    QCOMPARE(selected(backend).value("hasSystemOriginal").toBool(), false);
    QCOMPARE(selected(backend).value("canRestoreOriginal").toBool(), false);
    QVERIFY(!backend.restoreOriginalEntry("useronly"));
    QVERIFY(backend.lastError().contains("No original system entry"));
    QVERIFY(QFileInfo::exists(path));
    QVERIFY(before != hash(path));
    QVERIFY(backend.restoreOriginalName("useronly"));
    QVERIFY(select(backend, "useronly"));
    QCOMPARE(selected(backend).value("displayName").toString(),
             QString("User Only"));
  }

  void genericBulkRestoreBacksUpEveryOriginalAndKeepsUserOnlyEntries() {
    Environment env;
    QVERIFY(copyTree(QStringLiteral(TEST_SOURCE_DIR) + "/fixtures/lacquer",
                     env.userApps));
    const QString systemSource = env.systemApps + "/lacquer.desktop";
    const QByteArray systemHash = hash(systemSource);
    const QString externalOverride = env.userApps + "/external.desktop";
    const QString externalSystem = env.systemApps + "/external.desktop";
    const QByteArray externalSystemHash = hash(externalSystem);
    const QString otherOverride = env.userApps + "/other-managed.desktop";
    const QString otherSystem = env.systemApps + "/other-managed.desktop";
    QVERIFY(write(otherSystem, "[Desktop Entry]\n"
                               "Type=Application\n"
                               "Name=Other Tool Original\n"
                               "Exec=other-managed\n"
                               "Icon=application-x-executable\n"
                               "Categories=Utility;\n"));
    QVERIFY(write(otherOverride, "[Desktop Entry]\n"
                                 "Type=Application\n"
                                 "Name=Other Tool Override\n"
                                 "Exec=other-managed\n"
                                 "Icon=application-x-executable\n"
                                 "Categories=Utility;\n"
                                 "X-Other-Tool-Managed=true\n"));
    const QByteArray otherSystemHash = hash(otherSystem);
    const QString lacquerOverride = env.userApps + "/lacquer.desktop";
    const QString userOnly = env.userApps + "/user-only.desktop";
    Backend backend(env.paths);

    QCOMPARE(backend.originalRestoreCandidateCount(), 3);
    QCOMPARE(backend.originalRestoreAvailableCount(), 3);
    QCOMPARE(backend.originalRestoreUnavailableCount(), 0);
    QCOMPARE(backend.originalRestorePreview().size(), 3);

    QVERIFY2(backend.restoreOriginalEntries(), qPrintable(backend.lastError()));
    QVERIFY(!QFileInfo::exists(lacquerOverride));
    QVERIFY(!QFileInfo::exists(externalOverride));
    QVERIFY(!QFileInfo::exists(otherOverride));
    QVERIFY(QFileInfo::exists(userOnly));
    QCOMPARE(systemHash, hash(systemSource));
    QCOMPARE(externalSystemHash, hash(externalSystem));
    QCOMPARE(otherSystemHash, hash(otherSystem));
    QCOMPARE(backend.originalRestoreCandidateCount(), 0);
    QCOMPARE(backend.originalRestoreAvailableCount(), 0);

    int lacquerRows = 0;
    int externalRows = 0;
    int otherRows = 0;
    for (int row = 0; row < backend.count(); ++row) {
      const QString id = dataString(backend, row, Backend::EntryIdRole);
      lacquerRows += id == "lacquer";
      externalRows += id == "external";
      otherRows += id == "other-managed";
    }
    QCOMPARE(lacquerRows, 1);
    QCOMPARE(externalRows, 1);
    QCOMPARE(otherRows, 1);
    QVERIFY(select(backend, "lacquer"));
    QCOMPARE(selected(backend).value("ownership").toString(),
             QString("system"));
    QCOMPARE(selected(backend).value("canEdit").toBool(), true);
    QVERIFY2(backend.renameEntry("lacquer", "Restored And Managed"),
             qPrintable(backend.lastError()));

    const QString backupDirectory = backend.lastRestoreBackupPath();
    QVERIFY(QFileInfo(backupDirectory).isDir());
    QVERIFY(QFileInfo(backupDirectory + "/manifest.json").isFile());
    const DesktopFile savedLacquer =
        readDesktopFile(backupDirectory + "/files/lacquer.desktop");
    QVERIFY(hasDesktopEntryMarker(savedLacquer.text, "X-Lacquer-Managed=true"));
    QVERIFY(QFileInfo(backupDirectory + "/files/external.desktop").isFile());
    QVERIFY(
        QFileInfo(backupDirectory + "/files/other-managed.desktop").isFile());
    QVERIFY(!QFileInfo(backupDirectory + "/files/user-only.desktop").exists());
    const QJsonObject manifest =
        QJsonDocument::fromJson(read(backupDirectory + "/manifest.json"))
            .object();
    QCOMPARE(manifest.value("status").toString(), QString("complete"));
    QCOMPARE(manifest.value("entries").toArray().size(), 3);
  }

  void actualOmarchyCmakeAndOverrideRegression() {
    const QString cmakeDesktop =
        QStringLiteral("/usr/share/applications/cmake-gui.desktop");
    const QString hides =
        QStringLiteral("/usr/share/omarchy/default/omarchy/launcher.hides");
    if (!QFileInfo(cmakeDesktop).isFile() || !QFileInfo(hides).isFile())
      QSKIP("The installed Omarchy CMake regression files are unavailable");

    Backend backend;
    QVERIFY(select(backend, "cmake-gui"));
    QCOMPARE(selected(backend).value("drawerState").toString(),
             QString("excluded"));
    QVERIFY(selected(backend)
                .value("visibilityDetail")
                .toString()
                .contains("launcher.hides"));
    QVERIFY(backend.originalRestoreCandidateCount() >= 1);
    QVERIFY(backend.originalRestoreAvailableCount() >= 1);
  }

  void iconResolutionUsesThemeAbsolutePathsAndFallback() {
    Environment env;
    const QString absoluteIcon =
        QStringLiteral(TEST_SOURCE_DIR) + "/fixtures/absolute-icon.svg";
    QVERIFY(write(
        env.systemApps + "/absolute.desktop",
        "[Desktop Entry]\nType=Application\nName=Absolute "
        "Icon\nExec=absolute\nIcon=" +
            QFile::encodeName(QFileInfo(absoluteIcon).absoluteFilePath()) +
            "\nCategories=Utility;\n"));
    Backend backend(env.paths);

    const QString themed = backend.iconSource("test-themed");
    QVERIFY(themed.startsWith("file://"));
    QVERIFY(QFileInfo(QUrl(themed).toLocalFile()).isFile());
    QVERIFY(themed.contains("TestTheme"));

    const QString inherited = backend.iconSource("test-fallback");
    QVERIFY(QFileInfo(QUrl(inherited).toLocalFile()).isFile());
    QVERIFY(inherited.contains("hicolor"));

    const QString absolute =
        backend.iconSource(QFileInfo(absoluteIcon).absoluteFilePath());
    QCOMPARE(QUrl(absolute).toLocalFile(),
             QFileInfo(absoluteIcon).absoluteFilePath());

    const QString missing = backend.iconSource("does-not-exist-anywhere");
    QVERIFY(missing.startsWith("file://") || missing.startsWith("qrc:/"));
    if (missing.startsWith("file://"))
      QVERIFY(QFileInfo(QUrl(missing).toLocalFile()).isFile());
    else
      QCOMPARE(missing, QString("qrc:/application-x-executable.svg"));

    const QString native = backend.iconSource("native-only");
    QCOMPARE(QUrl(native).toLocalFile(), env.nativeIcons + "/native-only.svg");
  }

  void customSvgIconPersistsAndRestoresWithoutLosingOtherMetadata() {
    Environment env;
    const QString systemEntry = env.systemApps + "/alpha.desktop";
    const QByteArray systemHash = hash(systemEntry);
    const QString sourceIcon =
        QStringLiteral(TEST_SOURCE_DIR) + "/fixtures/absolute-icon.svg";
    Backend backend(env.paths);

    QVERIFY(backend.renameEntry("alpha", "Icon Test Name"));
    QVERIFY(backend.setEntryVisible("alpha", false));
    QVERIFY2(backend.prepareCustomIcon("alpha", sourceIcon),
             qPrintable(backend.lastError()));
    QVERIFY(backend.hasPendingIcon());
    const QString customAsset = backend.pendingIconPath();
    QVERIFY(customAsset.startsWith(env.dataHome + "/omadrawr/icons/"));
    QVERIFY(QFileInfo(customAsset).isFile());
    QVERIFY(backend.pendingIconSource().startsWith("file://"));
    QVERIFY2(backend.applyPendingCustomIcon(), qPrintable(backend.lastError()));
    QVERIFY(!backend.hasPendingIcon());

    const QString override = env.userApps + "/alpha.desktop";
    DesktopFile changed = readDesktopFile(override);
    QCOMPARE(changed.value("Icon"), customAsset);
    QCOMPARE(changed.value("Name"), QString("Icon Test Name"));
    QCOMPARE(changed.value("NoDisplay"), QString("true"));
    QCOMPARE(systemHash, hash(systemEntry));
    QVERIFY(select(backend, "alpha"));
    QCOMPARE(selected(backend).value("hasCustomIcon").toBool(), true);
    QCOMPARE(selected(backend).value("canRestoreIcon").toBool(), true);
    QCOMPARE(selected(backend).value("originalIcon").toString(),
             QString("test-themed"));

    // A new Backend represents an application restart.
    Backend restarted(env.paths);
    QVERIFY(select(restarted, "alpha"));
    QCOMPARE(selected(restarted).value("hasCustomIcon").toBool(), true);
    QCOMPARE(selected(restarted).value("originalIcon").toString(),
             QString("test-themed"));
    QCOMPARE(QUrl(restarted.iconSource(customAsset)).toLocalFile(),
             customAsset);
    QVERIFY2(restarted.restoreOriginalIcon("alpha"),
             qPrintable(restarted.lastError()));

    changed = readDesktopFile(override);
    QCOMPARE(changed.value("Icon"), QString("test-themed"));
    QCOMPARE(changed.value("Name"), QString("Icon Test Name"));
    QCOMPARE(changed.value("NoDisplay"), QString("true"));
    QVERIFY(!QFileInfo::exists(customAsset));
    QVERIFY(restarted.iconSource("test-themed").contains("TestTheme"));
    QCOMPARE(systemHash, hash(systemEntry));
  }

  void customTemplateIconRendersPreviewsAndRegenerates() {
    Environment env;
    const QByteArray templateSource =
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32">)"
        R"(<path fill="{{ icon_main }}" d="M2 2h28v28H2z"/></svg>)";
    const QString templatePath = env.root.path() + "/custom-icon.svg.tpl";
    QVERIFY(write(templatePath, templateSource));
    const QByteArray templateHash = hash(templatePath);

    Theme theme(env.omarchyCurrent);
    Backend backend(env.paths);
    backend.followTheme(&theme);
    QVERIFY2(backend.prepareCustomIcon("alpha", templatePath),
             qPrintable(backend.lastError()));
    QVERIFY(backend.pendingIconRendering());
    QVERIFY(!backend.hasPendingIcon());
    QTRY_VERIFY_WITH_TIMEOUT(!backend.pendingIconRendering(), 5000);
    QVERIFY2(backend.hasPendingIcon(), qPrintable(backend.lastError()));

    const QString renderedPath = backend.pendingIconPath();
    QVERIFY(renderedPath.endsWith(".svg"));
    QVERIFY(QFileInfo(renderedPath).isFile());
    QVERIFY(read(renderedPath).contains("#57e389"));
    QVERIFY(backend.pendingIconSource().startsWith("file://"));

    const QString iconRoot = env.dataHome + "/omadrawr/icons";
    const QStringList templateSources =
        QDir(iconRoot).entryList({"*.svg.tpl"}, QDir::Files);
    QCOMPARE(templateSources.size(), 1);
    const QString storedTemplate = iconRoot + "/" + templateSources.first();
    QCOMPARE(read(storedTemplate), templateSource);
    const QByteArray storedTemplateHash = hash(storedTemplate);

    QVERIFY2(backend.applyPendingCustomIcon(), qPrintable(backend.lastError()));
    const QString override = env.userApps + "/alpha.desktop";
    const QUrl desktopIcon(readDesktopFile(override).value("Icon"));
    QVERIFY(desktopIcon.isLocalFile());
    QCOMPARE(desktopIcon.toLocalFile(), renderedPath);
    const QJsonObject state =
        QJsonDocument::fromJson(
            read(env.stateHome + "/omadrawr/entries/alpha.json"))
            .object();
    QCOMPARE(state.value("customIconPath").toString(), renderedPath);
    QCOMPARE(state.value("customIconTemplatePath").toString(), storedTemplate);
    QCOMPARE(state.value("customIconDesktopFile").toString(), override);

    QVERIFY(write(env.themeDirectory + "/colors.toml",
                  "mode = \"dark\"\n"
                  "background = \"#101010\"\n"
                  "foreground = \"#f0f0f0\"\n"
                  "accent = \"#ff3300\"\n"));
    QTRY_VERIFY_WITH_TIMEOUT(read(renderedPath).contains("#ff3300"), 5000);
    QCOMPARE(read(storedTemplate), templateSource);
    QCOMPARE(hash(storedTemplate), storedTemplateHash);
    QCOMPARE(hash(templatePath), templateHash);

    Backend restarted(env.paths);
    QVERIFY(select(restarted, "alpha"));
    QCOMPARE(selected(restarted).value("hasCustomIcon").toBool(), true);
    QVERIFY2(restarted.restoreOriginalIcon("alpha"),
             qPrintable(restarted.lastError()));
    QCOMPARE(readDesktopFile(override).value("Icon"), QString("test-themed"));
    QVERIFY(!QFileInfo::exists(renderedPath));
    QVERIFY(!QFileInfo::exists(storedTemplate));
    QCOMPARE(hash(templatePath), templateHash);
  }

  void customTemplateFailureKeepsTheExistingIcon() {
    Environment env;
    env.paths.templateRenderer = QStringLiteral("/bin/false");
    const QString regularSvg =
        QStringLiteral(TEST_SOURCE_DIR) + "/fixtures/absolute-icon.svg";
    const QByteArray templateSource =
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32">)"
        R"(<path fill="{{ icon_main }}" d="M2 2h28v28H2z"/></svg>)";
    const QString templatePath = env.root.path() + "/broken-template.svg.tpl";
    QVERIFY(write(templatePath, templateSource));

    Backend backend(env.paths);
    QVERIFY(backend.prepareCustomIcon("alpha", regularSvg));
    QVERIFY(backend.applyPendingCustomIcon());
    const QString existingIcon =
        readDesktopFile(env.userApps + "/alpha.desktop").value("Icon");
    QVERIFY(!existingIcon.isEmpty());

    QVERIFY(backend.prepareCustomIcon("alpha", templatePath));
    QVERIFY(backend.pendingIconRendering());
    QTRY_VERIFY_WITH_TIMEOUT(!backend.pendingIconRendering(), 5000);
    QVERIFY(!backend.hasPendingIcon());
    QVERIFY(backend.lastError().contains("Could not render"));
    QCOMPARE(readDesktopFile(env.userApps + "/alpha.desktop").value("Icon"),
             existingIcon);
    QVERIFY(QDir(env.dataHome + "/omadrawr/icons")
                .entryList({"*.svg.tpl"}, QDir::Files)
                .isEmpty());
    QVERIFY(backend.restoreOriginalIcon("alpha"));
    QCOMPARE(readDesktopFile(env.userApps + "/alpha.desktop").value("Icon"),
             QString("test-themed"));
  }

  void customPngAndMissingOriginalIconRestoreExactly() {
    Environment env;
    QTemporaryDir images;
    const QString pngPath = images.path() + "/custom-icon.png";
    QImage image(32, 32, QImage::Format_ARGB32_Premultiplied);
    image.fill(QColor("#27ae60"));
    QVERIFY(image.save(pngPath, "PNG"));

    Backend backend(env.paths);
    QVERIFY2(backend.prepareCustomIcon("alpha", pngPath),
             qPrintable(backend.lastError()));
    const QString pngAsset = backend.pendingIconPath();
    QVERIFY(pngAsset.endsWith(".png"));
    QVERIFY(backend.applyPendingCustomIcon());
    QVERIFY(select(backend, "alpha"));
    QCOMPARE(selected(backend).value("hasCustomIcon").toBool(), true);
    QVERIFY(backend.restoreOriginalIcon("alpha"));
    QVERIFY(!QFileInfo::exists(pngAsset));
    QCOMPARE(readDesktopFile(env.userApps + "/alpha.desktop").value("Icon"),
             QString("test-themed"));

    const QString noIconSystem = env.systemApps + "/no-icon.desktop";
    QVERIFY(write(noIconSystem, "[Desktop Entry]\n"
                                "Type=Application\n"
                                "Name=No Icon Original\n"
                                "Exec=no-icon\n"
                                "Categories=Utility;\n"));
    backend.refresh();
    QVERIFY(backend.prepareCustomIcon("no-icon", pngPath));
    QVERIFY(backend.applyPendingCustomIcon());
    QVERIFY(readDesktopFile(env.userApps + "/no-icon.desktop")
                .values.contains("Icon"));
    QVERIFY(select(backend, "no-icon"));
    QVERIFY(backend.restoreOriginalIcon("no-icon"));
    QVERIFY(!readDesktopFile(env.userApps + "/no-icon.desktop")
                 .values.contains("Icon"));
  }

  void customIconValidationAndCancellationAreSafe() {
    Environment env;
    Backend backend(env.paths);
    const QString textPath = env.root.path() + "/not-an-icon.txt";
    QVERIFY(write(textPath, "not an icon"));
    QVERIFY(!backend.prepareCustomIcon("alpha", textPath));
    QVERIFY(!backend.hasPendingIcon());

    const QString badSvg = env.root.path() + "/bad.svg";
    QVERIFY(write(badSvg, "<svg><broken>"));
    QVERIFY(!backend.prepareCustomIcon("alpha", badSvg));
    QVERIFY(!backend.hasPendingIcon());

    const QString sourceIcon =
        QStringLiteral(TEST_SOURCE_DIR) + "/fixtures/absolute-icon.svg";
    QVERIFY(backend.prepareCustomIcon("alpha", sourceIcon));
    const QString pending = backend.pendingIconPath();
    QVERIFY(QFileInfo(pending).isFile());
    backend.discardPendingCustomIcon();
    QVERIFY(!backend.hasPendingIcon());
    QVERIFY(!QFileInfo::exists(pending));
  }

  void failedWriteLeavesSourceAndOverrideUntouched() {
    Environment env;
    const QString source = env.systemApps + "/alpha.desktop";
    const QByteArray before = hash(source);
    Backend backend(env.paths);
    const auto originalPermissions = QFile::permissions(env.userApps);
    QVERIFY(QFile::setPermissions(env.userApps,
                                  QFile::ReadOwner | QFile::ExeOwner));

    QVERIFY(!backend.renameEntry("alpha", "Should Not Land"));
    QVERIFY(!QFileInfo::exists(env.userApps + "/alpha.desktop"));
    QCOMPARE(before, hash(source));

    QVERIFY(QFile::setPermissions(env.userApps, originalPermissions));
  }

  void themeFallsBack() {
    QTemporaryDir dir;
    Theme theme(dir.path());
    QCOMPARE(theme.accent(), QColor("#FFD60A"));
    QCOMPARE(theme.accentForeground(), QColor("black"));
    QVERIFY(!theme.light());
    QCOMPARE(theme.radius(), 0);
  }

  void themeReadsThePalette() {
    QTemporaryDir dir;
    QVERIFY(QDir(dir.path()).mkpath("theme"));
    QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                     "theme_type = \"dark\"\n"
                                                     "accent = \"#112233\"\n"
                                                     "bg = #fafafa # paper\n"
                                                     "foreground = '#202020'\n"
                                                     "color1 = \"#aa0000\"\n"));
    Theme theme(dir.path());
    QCOMPARE(theme.accent(), QColor("#112233"));
    QCOMPARE(theme.accentForeground(), QColor("white"));
    QCOMPARE(theme.background(), QColor("#fafafa"));
    QCOMPARE(theme.foreground(), QColor("#202020"));
    QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
    QVERIFY(theme.light());
  }

  void themeAsksHyprlandAgainOnlyWhenItReloads() {
    QTemporaryDir dir, hypr;
    const QString command = fakeHyprctl(hypr.path());
    QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
    QLocalServer events;
    const QString eventName =
        "omadrawr-test-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!events.listen(eventName))
      QSKIP("Unix-domain sockets are unavailable in this test sandbox");

    Theme theme(dir.path(), nullptr, command, events.fullServerName());
    QTRY_VERIFY(events.hasPendingConnections());
    QLocalSocket *hyprland = events.nextPendingConnection();
    QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
    QTRY_COMPARE(theme.radius(), 4);

    QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
    QTest::qWait(300);
    QCOMPARE(lines(hypr.filePath("calls")), 2);
    hyprland->write("activewindow>>kitty,~\nconfigrel");
    hyprland->flush();
    QTest::qWait(100);
    QCOMPARE(lines(hypr.filePath("calls")), 2);
    hyprland->write("oaded>>\n");
    QTRY_COMPARE(theme.radius(), 10);
    QCOMPARE(lines(hypr.filePath("calls")), 3);
  }

  void translatorFallsBackToEnglish() {
    QTemporaryDir dir;
    Translator translator(dir.path() + "/language", dir.path());
    QCOMPARE(translator.language(), QString("en"));
    QVERIFY(translator.translate("Main", "Save").isNull());
  }

  void translatorFollowsTheLanguageFile() {
    QTemporaryDir dir;
    QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
    QVERIFY(write(dir.path() + "/pt.json",
                  R"({"Save": "Guardar", "Open": "Abrir"})"));
    QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));
    Translator translator(dir.path() + "/language", dir.path());
    QCOMPARE(translator.language(), QString("pt-BR"));
    QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
    QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
  }

  void englishCatalogListsEveryString() {
    const QString sources =
        QFileInfo(QStringLiteral(TEST_SOURCE_DIR) + "/../src/Main.qml")
            .absolutePath();
    QStringList problems;
    const QMap<QString, bool> used = translatables(sources, &problems);
    const QJsonObject english = readCatalog(sources + "/i18n/en.json");
    for (auto it = used.begin(); it != used.end(); ++it) {
      const QJsonValue value = english.value(it.key());
      if (value.isUndefined())
        problems << "missing from en.json: " + it.key();
      else if (!it.value() && value.toString() != it.key())
        problems << "should be itself: " + it.key();
    }
    for (const QString &key : english.keys())
      if (!used.contains(key))
        problems << "in en.json but no source translates it: " + key;
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
  }

  void catalogsHaveMatchingPlaceholders() {
    const QString folder =
        QFileInfo(QStringLiteral(TEST_SOURCE_DIR) + "/../src/i18n/en.json")
            .absolutePath();
    const QJsonObject english = readCatalog(folder + "/en.json");
    QStringList problems;
    for (const QFileInfo &file :
         QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
      const QString code = file.completeBaseName();
      const QJsonObject catalog = readCatalog(file.filePath());
      if (catalog.isEmpty())
        problems << code + ": not a JSON object, or empty";
      for (auto it = catalog.begin(); it != catalog.end(); ++it) {
        const QJsonValue source = english.value(it.key());
        if (source.isUndefined())
          problems << code + ": " + it.key() + ": not in en.json";
        else if (!it.value().isString() || it.value().toString().isEmpty())
          problems << code + ": " + it.key() + ": needs a translation";
        else if (placeholders(it.value().toString()) != placeholders(it.key()))
          problems << code + ": " + it.key() + ": placeholders differ";
      }
    }
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
  }

  void windowLoadsSearchesAndShowsIcons() {
    Environment env;
    for (int index = 0; index < 80; ++index)
      QVERIFY(write(env.systemApps + QString("/large-list-%1.desktop")
                                         .arg(index, 3, 10, QLatin1Char('0')),
                    QString("[Desktop Entry]\n"
                            "Type=Application\n"
                            "Name=Large List %1\n"
                            "Exec=large-list-%1\n"
                            "Icon=application-x-executable\n"
                            "Categories=Utility;\n")
                        .arg(index)
                        .toUtf8()));
    QTemporaryDir config;
    Translator translator(config.path() + "/language");
    QCoreApplication::installTranslator(&translator);
    Theme theme(config.path());
    Backend backend(env.paths);
    BrandIcon brandIcon(&theme, config.path() + "/theme",
                        config.path() + "/cache", "/bin/false");
    IconChooser iconChooser;

    QQmlApplicationEngine engine;
    QStringList warnings;
    connect(&engine, &QQmlEngine::warnings, this,
            [&](const QList<QQmlError> &errors) {
              for (const auto &error : errors)
                warnings << error.toString();
            });
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("brandIcon", &brandIcon);
    engine.rootContext()->setContextProperty("iconChooser", &iconChooser);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    QCOMPARE(window->title(), QString("OmaDrawr"));
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QCOMPARE(window->color().alpha(), 0);
    auto *windowBackdrop = item(window->contentItem(), "windowBackdrop");
    QVERIFY(windowBackdrop);
    const QColor backdropColor =
        windowBackdrop->property("color").value<QColor>();
    QVERIFY(qAbs(backdropColor.alphaF() - 0.95) < 0.01);
    const QColor panelColor =
        window->property("panelColor").value<QColor>();
    QCOMPARE(panelColor.alpha(), 255);
    QVERIFY(!window->flags().testFlag(Qt::WindowStaysOnTopHint));
    QVERIFY(!window->flags().testFlag(Qt::WindowTransparentForInput));
    const QColor modalScrimColor =
        window->property("modalScrimColor").value<QColor>();
    QVERIFY(modalScrimColor.alpha() > 0);
    QVERIFY(modalScrimColor.alpha() < 255);
    QVERIFY(modalScrimColor.red() < 80);
    QVERIFY(modalScrimColor.green() < 80);
    QVERIFY(modalScrimColor.blue() >= modalScrimColor.red());

    auto *brandImage = item(window->contentItem(), "brandIcon");
    QVERIFY(brandImage);
    QCOMPARE(brandImage->property("source").toString(),
             QString("qrc:/omadrawr.svg"));

    auto *list = item(window->contentItem(), "applicationList");
    QVERIFY(list);
    QCOMPARE(list->property("count").toInt(), 87);
    QVERIFY(list->property("contentHeight").toDouble() >
            list->property("height").toDouble());
    auto *scrollbar = item(window->contentItem(), "applicationListScrollBar");
    QVERIFY(scrollbar);
    QVERIFY(scrollbar->property("interactive").toBool());
    QVERIFY(scrollbar->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtEnd"));
    QTRY_VERIFY(list->property("contentY").toDouble() > 0);
    QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtBeginning"));
    QTRY_VERIFY(list->property("contentY").toDouble() == 0);

    const QSize windowSize = window->size();
    auto *notificationTimer = window->findChild<QObject *>("notificationTimer");
    auto *notificationBanner =
        window->findChild<QObject *>("notificationBanner");
    auto *notificationSlot = item(window->contentItem(), "notificationSlot");
    auto *search = item(window->contentItem(), "searchField");
    QVERIFY(notificationTimer);
    QVERIFY(notificationBanner);
    QVERIFY(notificationSlot);
    QVERIFY(search);
    QCOMPARE(notificationTimer->property("interval").toInt(), 4000);
    QVERIFY(!notificationBanner->property("visible").toBool());
    QVERIFY(!notificationSlot->isVisible());

    QVERIFY(backend.setEntryVisible("alpha", false));
    QTRY_VERIFY(notificationBanner->property("visible").toBool());
    auto *notificationBannerItem =
        qobject_cast<QQuickItem *>(notificationBanner);
    QVERIFY(notificationBannerItem);
    QVERIFY(notificationSlot->isVisible());
    QTRY_COMPARE(notificationSlot->width(), search->width());
    QCOMPARE(notificationSlot->x(), search->x());
    QTRY_VERIFY(notificationBannerItem->height() > 0);
    QVERIFY(notificationBannerItem->height() < 56);
    QTRY_COMPARE(notificationBannerItem->width(),
                 qMin<qreal>(760, notificationSlot->width()));
    const QColor notificationColor =
        notificationBannerItem->property("color").value<QColor>();
    QVERIFY(qAbs(notificationColor.alphaF() - 0.12) < 0.01);
    const QPointF searchBottom =
        search->mapToItem(window->contentItem(),
                          QPointF(search->width() / 2, search->height()));
    const QPointF notificationTop =
        notificationBannerItem->mapToItem(window->contentItem(),
                                          QPointF(notificationBannerItem->width() / 2, 0));
    QVERIFY(qAbs(notificationTop.x() - searchBottom.x()) < 1);
    QVERIFY(qAbs(notificationTop.y() - searchBottom.y() - 8) < 2);
    QVERIFY(notificationTimer->property("running").toBool());
    const QPointF listTop =
        list->mapToItem(window->contentItem(), QPointF(0, 0));
    const QPointF notificationBottom = notificationBannerItem->mapToItem(
        window->contentItem(),
        QPointF(0, notificationBannerItem->height()));
    QVERIFY(notificationBottom.y() <= listTop.y());
    const QString notificationCapture =
        qEnvironmentVariable("OMADRAWR_TEST_SCREENSHOT");
    if (!notificationCapture.isEmpty())
      QVERIFY(window->grabWindow().save(notificationCapture));
    QCOMPARE(window->size(), windowSize);

    QTest::qWait(300);
    const int firstSerial =
        notificationTimer->property("notificationSerial").toInt();
    QVERIFY(backend.renameEntry("alpha", "Alpha Notified"));
    QTRY_VERIFY(notificationTimer->property("notificationSerial").toInt() >
                firstSerial);
    QVERIFY(notificationBanner->property("visible").toBool());

    auto *closeNotification =
        notificationBanner->findChild<QObject *>("notificationCloseButton");
    QVERIFY(closeNotification);
    QVERIFY(QMetaObject::invokeMethod(closeNotification, "clicked"));
    QTRY_VERIFY(!notificationBanner->property("visible").toBool());
    QVERIFY(!notificationSlot->isVisible());
    QVERIFY(!notificationTimer->property("running").toBool());
    QVERIFY(backend.lastStatus().isEmpty());

    QVERIFY(backend.restoreOriginalName("alpha"));
    QTRY_VERIFY(notificationBanner->property("visible").toBool());
    notificationTimer->setProperty("interval", 50);
    QVERIFY(QMetaObject::invokeMethod(notificationTimer, "restart"));
    QTRY_VERIFY(!notificationBanner->property("visible").toBool());
    QVERIFY(backend.lastStatus().isEmpty());
    notificationTimer->setProperty("interval", 4000);

    search->forceActiveFocus();
    for (const char c : QByteArray("Alpha"))
      QTest::keyClick(window, c);
    QTRY_COMPARE(backend.count(), 1);
    QCOMPARE(dataString(backend, 0, Backend::EntryIdRole), QString("alpha"));

    QCOMPARE(list->property("count").toInt(), 1);

    auto *rename = item(window->contentItem(), "renameField");
    QVERIFY(rename);
    QVERIFY(rename->property("enabled").toBool());
    QCOMPARE(rename->property("text").toString(), QString("Alpha"));

    auto *visibility = item(window->contentItem(), "visibilityButton");
    QVERIFY(visibility);
    QVERIFY(visibility->property("enabled").toBool());

    auto *chooseIcon = item(window->contentItem(), "chooseIconButton");
    QVERIFY(chooseIcon);
    QVERIFY(chooseIcon->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(chooseIcon, "clicked"));
    auto *iconDialog = window->findChild<QObject *>("iconDialog");
    QVERIFY(iconDialog);
    QTRY_VERIFY(iconDialog->property("opened").toBool());
    QVERIFY(
        backend.prepareCustomIcon("alpha", QStringLiteral(TEST_SOURCE_DIR) +
                                               "/fixtures/absolute-icon.svg"));
    QTRY_VERIFY(backend.hasPendingIcon());
    auto *iconPreview = iconDialog->findChild<QObject *>("iconDialogPreview");
    auto *applyIcon = iconDialog->findChild<QObject *>("applyIconButton");
    QVERIFY(iconPreview);
    QVERIFY(applyIcon);
    QCOMPARE(iconPreview->property("source").toString(),
             backend.pendingIconSource());
    QVERIFY(applyIcon->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(applyIcon, "clicked"));
    QTRY_VERIFY(!iconDialog->property("visible").toBool());
    QTRY_VERIFY(select(backend, "alpha"));
    QCOMPARE(selected(backend).value("hasCustomIcon").toBool(), true);
    auto *restoreIcon = item(window->contentItem(), "restoreIconButton");
    QVERIFY(restoreIcon);
    QVERIFY(restoreIcon->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(restoreIcon, "clicked"));
    QTRY_VERIFY(select(backend, "alpha"));
    QCOMPARE(selected(backend).value("hasCustomIcon").toBool(), false);

    QVERIFY(QMetaObject::invokeMethod(chooseIcon, "clicked"));
    QTRY_VERIFY(iconDialog->property("opened").toBool());
    QVERIFY(backend.prepareCustomIcon(
        "alpha", QStringLiteral(TEST_SOURCE_DIR) + "/../icon/OmaDrawr.svg.tpl"));
    QTRY_VERIFY_WITH_TIMEOUT(!backend.pendingIconRendering(), 5000);
    QVERIFY2(backend.hasPendingIcon(), qPrintable(backend.lastError()));
    QCOMPARE(iconPreview->property("source").toString(),
             backend.pendingIconSource());
    QVERIFY(QMetaObject::invokeMethod(iconDialog, "close"));
    QTRY_VERIFY(!iconDialog->property("visible").toBool());
    QVERIFY(!backend.hasPendingIcon());

    auto *restoreOriginal =
        item(window->contentItem(), "restoreOriginalButton");
    QVERIFY(restoreOriginal);
    QVERIFY(restoreOriginal->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(restoreOriginal, "clicked"));
    auto *originalDialog =
        window->findChild<QObject *>("restoreOriginalDialog");
    QVERIFY(originalDialog);
    QTRY_VERIFY(originalDialog->property("opened").toBool());
    auto *originalList =
        originalDialog->findChild<QObject *>("originalRestoreList");
    QVERIFY(originalList);
    QCOMPARE(originalList->property("count").toInt(),
             backend.originalRestoreCandidateCount());
    QVERIFY(QMetaObject::invokeMethod(originalDialog, "close"));
    QTRY_VERIFY(!originalDialog->property("visible").toBool());

    backend.setSearchText("My External Override");
    QTRY_COMPARE(backend.count(), 1);
    auto *restoreEntry =
        item(window->contentItem(), "restoreOriginalEntryButton");
    QVERIFY(restoreEntry);
    QVERIFY(restoreEntry->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(restoreEntry, "clicked"));
    auto *restoreDialog = window->findChild<QObject *>("restoreEntryDialog");
    QVERIFY(restoreDialog);
    QTRY_VERIFY(restoreDialog->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(restoreDialog, "close"));
    QTRY_VERIFY(!restoreDialog->property("visible").toBool());
    backend.setSearchText("");

    list->forceActiveFocus();
    QTest::keyClick(window, '?');
    auto *help = window->findChild<QObject *>("help");
    QVERIFY(help);
    QTRY_VERIFY(help->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!help->property("visible").toBool());

    window->resize(760, 540);
    QTRY_COMPARE(window->size(), QSize(760, 540));

    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    QCoreApplication::removeTranslator(&translator);
  }
};

QTEST_MAIN(OmaDrawrTests)
#include "omadrawr_tests.moc"

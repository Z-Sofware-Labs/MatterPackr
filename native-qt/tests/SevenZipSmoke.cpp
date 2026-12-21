#include "ArchiveBackend.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTextStream>

namespace {

int fail(const QString &message) {
  QTextStream(stderr) << message << Qt::endl;
  return 1;
}

}

int main(int argc, char **argv) {
  QCoreApplication application(argc, argv);
  QTemporaryDir workspace;
  if (!workspace.isValid())
    return fail(QStringLiteral("Could not create the smoke-test workspace."));

  const QString sourceDirectory = workspace.filePath(QStringLiteral("source"));
  const QString nestedDirectory = QDir(sourceDirectory).filePath(QStringLiteral("nested"));
  if (!QDir().mkpath(nestedDirectory))
    return fail(QStringLiteral("Could not create the source directory."));

  QFile rootFile(QDir(sourceDirectory).filePath(QStringLiteral("root.txt")));
  if (!rootFile.open(QIODevice::WriteOnly)
      || rootFile.write("matterpackr-root\n") < 0)
    return fail(QStringLiteral("Could not write the root test file."));
  rootFile.close();

  QFile nestedFile(QDir(nestedDirectory).filePath(QStringLiteral("nested.txt")));
  if (!nestedFile.open(QIODevice::WriteOnly)
      || nestedFile.write("matterpackr-nested\n") < 0)
    return fail(QStringLiteral("Could not write the nested test file."));
  nestedFile.close();

  const QString archivePath = workspace.filePath(QStringLiteral("smoke.7z"));
  QString errorMessage;
  if (!ArchiveBackend::create7z(archivePath, {}, &errorMessage))
    return fail(QStringLiteral("Empty 7Z creation failed: %1").arg(errorMessage));

  const QString encryptedPath = workspace.filePath(QStringLiteral("encrypted.7z"));
  ArchiveBackend::ArchiveOptions encryptedOptions;
  encryptedOptions.password = QStringLiteral("smoke-password");
  if (!ArchiveBackend::createEncrypted7z(encryptedPath, {}, encryptedOptions,
                                         &errorMessage)) {
    return fail(QStringLiteral("Encrypted 7Z creation failed: %1")
                    .arg(errorMessage));
  }
  if (!QFileInfo(encryptedPath).exists() || QFileInfo(encryptedPath).size() == 0)
    return fail(QStringLiteral("Encrypted 7Z archive was not created."));

  QVector<ArchiveItem> emptyItems;
  if (!ArchiveBackend::listEntries(archivePath, &emptyItems, &errorMessage))
    return fail(QStringLiteral("Empty archive readback failed: %1")
                   .arg(errorMessage));
  if (!emptyItems.isEmpty())
    return fail(QStringLiteral("Empty archive unexpectedly contains entries."));

  if (!ArchiveBackend::create7z(
          archivePath, {sourceDirectory}, &errorMessage))
    return fail(QStringLiteral("7Z creation failed: %1").arg(errorMessage));

  QVector<ArchiveItem> items;
  if (!ArchiveBackend::listEntries(archivePath, &items, &errorMessage))
    return fail(QStringLiteral("Independent archive readback failed: %1")
                   .arg(errorMessage));

  bool foundRoot = false;
  bool foundNested = false;
  for (const ArchiveItem &item : items) {
    const QString fullPath = item.path.isEmpty()
        ? item.filename
        : item.path + QLatin1Char('/') + item.filename;
    foundRoot |= (item.filename == QStringLiteral("root.txt"));
    foundNested |= (fullPath == QStringLiteral("nested/nested.txt")
                    || item.filename == QStringLiteral("nested.txt"));
  }

  if (!foundRoot || !foundNested)
    return fail(QStringLiteral("Archive readback did not contain both test files."));

  const QString addedFilePath = workspace.filePath(QStringLiteral("added.txt"));
  QFile addedFile(addedFilePath);
  if (!addedFile.open(QIODevice::WriteOnly)
      || addedFile.write("matterpackr-added\n") < 0)
    return fail(QStringLiteral("Could not write the added test file."));
  addedFile.close();

  if (!ArchiveBackend::add7z(archivePath, {addedFilePath}, &errorMessage))
    return fail(QStringLiteral("7Z add failed: %1").arg(errorMessage));
  items.clear();
  if (!ArchiveBackend::listEntries(archivePath, &items, &errorMessage))
    return fail(QStringLiteral("Readback after add failed: %1").arg(errorMessage));
  bool foundAdded = false;
  for (const ArchiveItem &item : items)
    foundAdded |= item.filename == QStringLiteral("added.txt");
  if (!foundAdded)
    return fail(QStringLiteral("Added file was not found after 7Z rebuild."));

  if (!ArchiveBackend::remove7z(
          archivePath, {QStringLiteral("source/nested/nested.txt")}, &errorMessage))
    return fail(QStringLiteral("7Z remove failed: %1").arg(errorMessage));
  items.clear();
  if (!ArchiveBackend::listEntries(archivePath, &items, &errorMessage))
    return fail(QStringLiteral("Readback after remove failed: %1").arg(errorMessage));
  for (const ArchiveItem &item : items) {
    const QString fullPath = item.path.isEmpty()
        ? item.filename
        : item.path + QLatin1Char('/') + item.filename;
    if (fullPath == QStringLiteral("nested/nested.txt")
        || item.filename == QStringLiteral("nested.txt"))
      return fail(QStringLiteral("Removed file is still present after 7Z rebuild."));
  }

  QTemporaryDir extractionDirectory;
  if (!extractionDirectory.isValid()
      || !ArchiveBackend::extractEntries(
          archivePath, extractionDirectory.path(), {}, &errorMessage))
    return fail(QStringLiteral("Extraction failed: %1").arg(errorMessage));
  if (!QFile::exists(QDir(extractionDirectory.path())
                         .filePath(QStringLiteral("source/root.txt")))
      || !QFile::exists(
          QDir(extractionDirectory.path()).filePath(QStringLiteral("added.txt"))))
    return fail(QStringLiteral("Extraction did not produce the expected files."));

  const QString zipPath = workspace.filePath(QStringLiteral("deflated.zip"));
  if (!ArchiveBackend::createEmpty(zipPath, &errorMessage)
      || !ArchiveBackend::addFiles(zipPath, {addedFilePath}, &errorMessage))
    return fail(QStringLiteral("Deflated ZIP setup failed: %1").arg(errorMessage));
  QTemporaryDir zipFullExtractionDirectory;
  if (!zipFullExtractionDirectory.isValid()
      || !ArchiveBackend::extractEntries(
          zipPath, zipFullExtractionDirectory.path(), {}, &errorMessage))
    return fail(QStringLiteral("Deflated ZIP full extraction failed: %1").arg(errorMessage));
  if (!QFile::exists(QDir(zipFullExtractionDirectory.path())
                         .filePath(QStringLiteral("added.txt"))))
    return fail(QStringLiteral("Deflated ZIP full extraction produced no file."));

  QTemporaryDir zipExtractionDirectory;
  if (!zipExtractionDirectory.isValid()
      || !ArchiveBackend::extractEntries(
          zipPath, zipExtractionDirectory.path(), {QStringLiteral("added.txt")}, &errorMessage))
    return fail(QStringLiteral("Deflated ZIP selective extraction failed: %1").arg(errorMessage));
  if (!QFile::exists(QDir(zipExtractionDirectory.path())
                         .filePath(QStringLiteral("added.txt"))))
    return fail(QStringLiteral("Deflated ZIP selective extraction produced no file."));

  const QString externalArchiveDirectory =
      QDir(workspace.path()).filePath(QStringLiteral("archive-directory"));
  if (!QDir().mkpath(externalArchiveDirectory))
    return fail(QStringLiteral("Could not create the replacement test directory."));
  const QString externalArchivePath =
      QDir(externalArchiveDirectory).filePath(QStringLiteral("archive.zip"));
  if (!ArchiveBackend::createEmpty(externalArchivePath, &errorMessage)
      || !ArchiveBackend::addFiles(
          externalArchivePath, {addedFilePath}, &errorMessage))
    return fail(QStringLiteral("Same-directory replacement failed: %1")
                   .arg(errorMessage));

  // Verify Unicode / foreign-language archive paths and inner entry filenames
  const QString unicodeDir = workspace.filePath(QStringLiteral("日本語_中文_Кириллица"));
  const QString unicodeSubDir = QDir(unicodeDir).filePath(QStringLiteral("フォルダ_café"));
  if (!QDir().mkpath(unicodeSubDir))
    return fail(QStringLiteral("Could not create Unicode test directory."));
  const QString unicodeInnerName = QStringLiteral("ドキュメント_тест_한국어.txt");
  QFile unicodeFile(QDir(unicodeSubDir).filePath(unicodeInnerName));
  if (!unicodeFile.open(QIODevice::WriteOnly)
      || unicodeFile.write("unicode-payload\n") < 0)
    return fail(QStringLiteral("Could not write Unicode test file."));
  unicodeFile.close();

  const QString unicodeZipPath =
      QDir(unicodeDir).filePath(QStringLiteral("アーカイブ_测试_архив.zip"));
  if (!ArchiveBackend::createZip(unicodeZipPath, {unicodeSubDir}, {}, &errorMessage))
    return fail(QStringLiteral("Unicode ZIP creation failed: %1").arg(errorMessage));

  QVector<ArchiveItem> unicodeItems;
  if (!ArchiveBackend::listEntries(unicodeZipPath, &unicodeItems, &errorMessage))
    return fail(QStringLiteral("Unicode ZIP listEntries failed: %1").arg(errorMessage));
  bool foundUnicodeInner = false;
  for (const ArchiveItem &item : unicodeItems) {
    if (item.filename == unicodeInnerName)
      foundUnicodeInner = true;
  }
  if (!foundUnicodeInner)
    return fail(QStringLiteral("Unicode inner filename was not preserved during listEntries."));

  QTemporaryDir unicodeExtractDir;
  if (!unicodeExtractDir.isValid())
    return fail(QStringLiteral("Could not create Unicode extraction directory."));
  const QString unicodeDest =
      QDir(unicodeExtractDir.path()).filePath(QStringLiteral("展開先_输出"));
  if (!ArchiveBackend::extractEntries(unicodeZipPath, unicodeDest, {}, &errorMessage))
    return fail(QStringLiteral("Unicode ZIP extraction failed: %1").arg(errorMessage));
  if (!QFile::exists(QDir(unicodeDest).filePath(
          QStringLiteral("フォルダ_café/") + unicodeInnerName)))
    return fail(QStringLiteral("Unicode extracted file not found at expected path."));

  return 0;
}

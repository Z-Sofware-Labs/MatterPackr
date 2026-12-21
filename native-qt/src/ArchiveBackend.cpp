#include "ArchiveBackend.h"

#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QDirIterator>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QThread>
#include <QSet>
#include <QRegularExpression>
#include <QDateTime>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifdef MATTERPACKR_HAS_LIBARCHIVE
#include <archive.h>
#include <archive_entry.h>
#endif

namespace {

QString normalizeEntryPath(const QString &entryPath, bool *isRootEntry = nullptr) {
  if (isRootEntry)
    *isRootEntry = false;

  // Reject raw UNC paths (e.g. //server/share or \\server\share) before stripping leading slashes
  if (entryPath.startsWith(QStringLiteral("//"))
      || entryPath.startsWith(QStringLiteral("\\\\"))) {
    return entryPath;
  }

  QString path = entryPath;
  path.replace('\\', '/');

  // Safely strip leading slashes (like tar and 7-Zip) BEFORE cleanPath so
  // traversal sequences like "/../etc/passwd" cannot be collapsed away.
  bool hadLeadingSlash = false;
  while (path.startsWith('/')) {
    path.remove(0, 1);
    hadLeadingSlash = true;
  }

  if (path.isEmpty()) {
    if (hadLeadingSlash && isRootEntry)
      *isRootEntry = true;
    return QString();
  }

  const QString cleaned = QDir::cleanPath(path).replace('\\', '/');
  if (cleaned == QStringLiteral(".")) {
    if (isRootEntry)
      *isRootEntry = true;
    return QString();
  }
  return cleaned;
}

bool isSafeEntryPath(const QString &entryPath) {
  const QString normalized = QDir::cleanPath(entryPath).replace('\\', '/');
  if (normalized.isEmpty() || normalized == "." || normalized.startsWith('/')
      || normalized.contains(QRegularExpression(QStringLiteral("^[A-Za-z]:")))
      || normalized.startsWith("//")) {
    return false;
  }
  const QStringList parts = normalized.split('/', Qt::SkipEmptyParts);
  for (const QString &part : parts) {
    if (part == QStringLiteral(".."))
      return false;
  }
  return true;
}

QString entryType(const QString &filename, bool directory) {
  if (directory)
    return QObject::tr("Folder");
  const int dot = filename.lastIndexOf('.');
  return dot > 0 ? filename.mid(dot + 1).toUpper() : QObject::tr("File");
}

#ifdef MATTERPACKR_HAS_LIBARCHIVE
int openArchiveForRead(archive *reader, const QString &archivePath, size_t blockSize) {
#ifdef Q_OS_WIN
  const std::wstring wpath = QDir::toNativeSeparators(archivePath).toStdWString();
  return archive_read_open_filename_w(reader, wpath.c_str(), blockSize);
#else
  const QByteArray encodedPath = QFile::encodeName(archivePath);
  return archive_read_open_filename(reader, encodedPath.constData(), blockSize);
#endif
}

int openArchiveForWrite(archive *writer, const QString &outputPath) {
#ifdef Q_OS_WIN
  const std::wstring wpath = QDir::toNativeSeparators(outputPath).toStdWString();
  return archive_write_open_filename_w(writer, wpath.c_str());
#else
  const QByteArray encodedPath = QFile::encodeName(outputPath);
  return archive_write_open_filename(writer, encodedPath.constData());
#endif
}

QString readEntryPathname(archive_entry *entry) {
#ifdef Q_OS_WIN
  if (const wchar_t *wpath = archive_entry_pathname_w(entry); wpath && *wpath) {
    return QString::fromWCharArray(wpath);
  }
  if (const char *u8path = archive_entry_pathname_utf8(entry); u8path && *u8path) {
    return QString::fromUtf8(u8path);
  }
  if (const char *cpath = archive_entry_pathname(entry); cpath && *cpath) {
    return QString::fromLocal8Bit(cpath);
  }
#else
  if (const char *u8path = archive_entry_pathname_utf8(entry); u8path && *u8path) {
    return QString::fromUtf8(u8path);
  }
  if (const wchar_t *wpath = archive_entry_pathname_w(entry); wpath && *wpath) {
    return QString::fromWCharArray(wpath);
  }
  if (const char *cpath = archive_entry_pathname(entry); cpath && *cpath) {
    return QString::fromUtf8(cpath);
  }
#endif
  return QString();
}

void setDiskEntryPathname(archive_entry *entry, const QString &targetPath) {
#ifdef Q_OS_WIN
  const std::wstring wtarget = QDir::toNativeSeparators(targetPath).toStdWString();
  archive_entry_copy_pathname_w(entry, wtarget.c_str());
#else
  const QByteArray encodedTarget = QFile::encodeName(targetPath);
  archive_entry_set_pathname(entry, encodedTarget.constData());
#endif
}

void setArchiveEntryPathname(archive_entry *entry, const QString &relativePath) {
#ifdef Q_OS_WIN
  const std::wstring wpath = relativePath.toStdWString();
  archive_entry_copy_pathname_w(entry, wpath.c_str());
#else
  archive_entry_set_pathname_utf8(entry, relativePath.toUtf8().constData());
#endif
}
#endif

}

namespace ArchiveBackend {

Capabilities capabilitiesForArchive(const QString &archivePath) {
  const QString lower = archivePath.toLower();
  Capabilities capabilities;
#ifdef MATTERPACKR_HAS_LIBARCHIVE
  capabilities.canList = true;
  capabilities.canExtract = true;
  capabilities.canTest = true;
#endif
#ifdef MATTERPACKR_HAS_7Z_SDK
  if (lower.endsWith(QStringLiteral(".7z")))
    capabilities.supportsPassword = true;
#endif

  if (lower.endsWith(QStringLiteral(".zip"))
      || lower.endsWith(QStringLiteral(".tar"))
      || lower.endsWith(QStringLiteral(".7z"))) {
    capabilities.canCreate = capabilities.canList;
    capabilities.canAdd = capabilities.canList;
    capabilities.canRemove = capabilities.canList;
  }
  return capabilities;
}

bool isAvailable() {
#ifdef MATTERPACKR_HAS_LIBARCHIVE
  return true;
#else
  return false;
#endif
}

static void stampMatterPackrZipComment(const QString &filePath, bool encrypted) {
  QFile file(filePath);
  if (!file.open(QIODevice::ReadWrite))
    return;
  qint64 size = file.size();
  if (size < 22)
    return;
  qint64 searchStart = qMax<qint64>(0, size - 1024);
  file.seek(searchStart);
  QByteArray buffer = file.read(1024);
  int pos = buffer.lastIndexOf("\x50\x4B\x05\x06");
  if (pos >= 0) {
    qint64 eocdPos = searchStart + pos;
    QByteArray comment = encrypted ? QByteArray("MatterPackr:Encrypted") : QByteArray("MatterPackr");
    quint16 commentLen = static_cast<quint16>(comment.size());
    file.seek(eocdPos + 20);
    char lenBytes[2] = {
      static_cast<char>(commentLen & 0xFF),
      static_cast<char>((commentLen >> 8) & 0xFF)
    };
    file.write(lenBytes, 2);
    file.write(comment);
    file.resize(eocdPos + 22 + comment.size());
    file.flush();
    file.close();
  }
}

bool isArchiveCreatedByApp(const QString &archivePath) {
  QFile file(archivePath);
  if (!file.open(QIODevice::ReadOnly))
    return false;
  qint64 size = file.size();
  if (size < 22)
    return false;
  qint64 searchStart = qMax<qint64>(0, size - 1024);
  file.seek(searchStart);
  QByteArray tail = file.read(1024);
  return tail.contains("MatterPackr");
}

bool archiveRequiresPasswordBeforeOpen(const QString &archivePath) {
  // If created by MatterPackr with encryption marker:
  QFile file(archivePath);
  if (file.open(QIODevice::ReadOnly)) {
    qint64 size = file.size();
    if (size >= 22) {
      qint64 searchStart = qMax<qint64>(0, size - 1024);
      file.seek(searchStart);
      QByteArray tail = file.read(1024);
      if (tail.contains("MatterPackr:Encrypted")) {
        return true;
      }
    }
  }

  // If it's a 7Z archive, check if headers are encrypted:
  const QString lower = archivePath.toLower();
  if (lower.endsWith(QStringLiteral(".7z"))) {
    bool needsPw = false;
    bool hasEnc = false;
    QVector<ArchiveItem> items;
    QString err;
    if (!listEntries(archivePath, &items, &err, QString(), &needsPw, &hasEnc)) {
      if (needsPw || err.toLower().contains("passphrase") || err.toLower().contains("encrypted"))
        return true;
    }
  }

  return false;
}

bool listEntries(const QString &archivePath, QVector<ArchiveItem> *items,
                 QString *errorMessage, const QString &password,
                 bool *needsPassword, bool *hasEncryptedEntries) {
  if (needsPassword)
    *needsPassword = false;
  if (hasEncryptedEntries)
    *hasEncryptedEntries = false;

#ifdef MATTERPACKR_HAS_LIBARCHIVE
  archive *reader = archive_read_new();
  if (!reader) {
    if (errorMessage)
      *errorMessage = QObject::tr("Could not initialize the libarchive reader.");
    return false;
  }

  archive_read_support_filter_all(reader);
  archive_read_support_format_all(reader);
  archive_read_set_option(reader, "zip", "mac-ext", nullptr);
  archive_read_set_option(reader, "tar", "mac-ext", nullptr);
  if (!password.isEmpty()) {
    archive_read_add_passphrase(reader, password.toUtf8().constData());
  }
  if (openArchiveForRead(reader, archivePath, 131072) != ARCHIVE_OK) {
    if (errorMessage) {
      *errorMessage = QString::fromUtf8(archive_error_string(reader));
      if (errorMessage->isEmpty())
        *errorMessage = QObject::tr("The libarchive reader could not open the archive.");
    }
    const QString errStr = errorMessage ? errorMessage->toLower() : QString();
    if (errStr.contains("passphrase") || errStr.contains("password") || errStr.contains("encrypted")) {
      if (needsPassword)
        *needsPassword = true;
    }
    archive_read_free(reader);
    return false;
  }

  QVector<ArchiveItem> result;
  archive_entry *entry = nullptr;
  int id = 0;
  int status = ARCHIVE_OK;
  while ((status = archive_read_next_header(reader, &entry)) == ARCHIVE_OK
         || status == ARCHIVE_WARN) {
    const QString entryPath = readEntryPathname(entry);
    bool isRootEntry = false;
    const QString cleanPath = normalizeEntryPath(entryPath, &isRootEntry);
    if (isRootEntry) {
      archive_read_data_skip(reader);
      continue;
    }

    if (!isSafeEntryPath(cleanPath)) {
      if (errorMessage)
        *errorMessage = QObject::tr("The archive contains an unsafe path: %1").arg(entryPath);
      archive_read_free(reader);
      return false;
    }

    const bool directory = archive_entry_filetype(entry) == AE_IFDIR;
    const int separator = cleanPath.lastIndexOf('/');
    const QString filename = separator >= 0 ? cleanPath.mid(separator + 1) : cleanPath;
    const QString directoryPath = separator >= 0 ? cleanPath.left(separator) : QString();

    ArchiveItem item;
    item.id = QStringLiteral("entry-%1").arg(++id);
    item.filename = filename;
    item.path = directoryPath;
    item.type = entryType(filename, directory);
    item.isDirectory = directory;
    item.size = static_cast<qint64>(archive_entry_size(entry));
    item.packedSize = 0;
    item.ratio = 0;
    item.crc32 = QStringLiteral("-");
    item.modified = QDateTime::fromSecsSinceEpoch(
        static_cast<qint64>(archive_entry_mtime(entry)));

    if (archive_entry_is_encrypted(entry)) {
      item.isEncrypted = true;
      item.encryptionMethod = QStringLiteral("AES");
      if (hasEncryptedEntries)
        *hasEncryptedEntries = true;
    }

    result.append(item);

    const int skipStatus = archive_read_data_skip(reader);
    if (skipStatus != ARCHIVE_OK && skipStatus != ARCHIVE_WARN) {
      if (errorMessage)
        *errorMessage = QString::fromUtf8(archive_error_string(reader));
      const QString errStr = errorMessage ? errorMessage->toLower() : QString();
      if (errStr.contains("passphrase") || errStr.contains("password") || errStr.contains("encrypted")) {
        if (needsPassword)
          *needsPassword = true;
      }
      archive_read_free(reader);
      return false;
    }
  }

  if (archive_read_has_encrypted_entries(reader) == 1) {
    if (hasEncryptedEntries)
      *hasEncryptedEntries = true;
  }

  if (status != ARCHIVE_EOF) {
    if (errorMessage) {
      *errorMessage = QString::fromUtf8(archive_error_string(reader));
      if (errorMessage->isEmpty())
        *errorMessage = QObject::tr("The libarchive reader failed while reading entries.");
    }
    const QString errStr = errorMessage ? errorMessage->toLower() : QString();
    if (errStr.contains("passphrase") || errStr.contains("password") || errStr.contains("encrypted")) {
      if (needsPassword)
        *needsPassword = true;
    }
    archive_read_free(reader);
    return false;
  }

  archive_read_free(reader);
  *items = result;
  return true;
#else
  Q_UNUSED(archivePath);
  Q_UNUSED(items);
  Q_UNUSED(errorMessage);
  Q_UNUSED(password);
  Q_UNUSED(needsPassword);
  Q_UNUSED(hasEncryptedEntries);
  return false;
#endif
}

bool extractEntries(const QString &archivePath, const QString &destinationPath,
                    const QStringList &selectedEntries, QString *errorMessage,
                    const OperationCancel &cancel,
                    const QString &password) {
#ifdef MATTERPACKR_HAS_LIBARCHIVE
  archive *reader = archive_read_new();
  archive *writer = archive_write_disk_new();
  if (!reader || !writer) {
    if (errorMessage)
      *errorMessage = QObject::tr("Could not initialize the libarchive extractor.");
    if (reader)
      archive_read_free(reader);
    if (writer)
      archive_write_free(writer);
    return false;
  }

  archive_read_support_filter_all(reader);
  archive_read_support_format_all(reader);
  archive_read_set_option(reader, "zip", "mac-ext", nullptr);
  archive_read_set_option(reader, "tar", "mac-ext", nullptr);
  if (!password.isEmpty()) {
    archive_read_add_passphrase(reader, password.toUtf8().constData());
  }
  archive_write_disk_set_options(writer, ARCHIVE_EXTRACT_TIME
                                           | ARCHIVE_EXTRACT_PERM
                                           | ARCHIVE_EXTRACT_SECURE_SYMLINKS);
  if (openArchiveForRead(reader, archivePath, 131072) != ARCHIVE_OK) {
    if (errorMessage)
      *errorMessage = QString::fromUtf8(archive_error_string(reader));
    archive_write_free(writer);
    archive_read_free(reader);
    return false;
  }

  const QSet<QString> selected(selectedEntries.cbegin(), selectedEntries.cend());
  QSet<QString> createdDirs;
  createdDirs.insert(QDir::cleanPath(destinationPath).replace('\\', '/'));

  archive_entry *entry = nullptr;
  int status = ARCHIVE_OK;
  while (true) {
    status = archive_read_next_header(reader, &entry);
    if (status != ARCHIVE_OK && status != ARCHIVE_WARN)
      break;

    if (cancel && cancel->load()) {
      if (errorMessage)
        *errorMessage = QObject::tr("The archive operation was cancelled.");
      archive_write_free(writer);
      archive_read_free(reader);
      return false;
    }

    const QString entryPath = readEntryPathname(entry);
    bool isRootEntry = false;
    const QString cleanPath = normalizeEntryPath(entryPath, &isRootEntry);
    if (isRootEntry) {
      archive_read_data_skip(reader);
      continue;
    }
    if (!isSafeEntryPath(cleanPath)) {
      if (errorMessage)
        *errorMessage = QObject::tr("The archive contains an unsafe path: %1").arg(entryPath);
      archive_write_free(writer);
      archive_read_free(reader);
      return false;
    }
    bool selectedForExtraction = selected.isEmpty() || selected.contains(cleanPath);
    if (!selectedForExtraction) {
      for (const QString &selectedPath : selected) {
        if (cleanPath.startsWith(selectedPath + '/')) {
          selectedForExtraction = true;
          break;
        }
      }
    }

    if (!selectedForExtraction) {
      const int skipStatus = archive_read_data_skip(reader);
      if (skipStatus != ARCHIVE_OK && skipStatus != ARCHIVE_WARN) {
        if (errorMessage)
          *errorMessage = QString::fromUtf8(archive_error_string(reader));
        archive_write_free(writer);
        archive_read_free(reader);
        return false;
      }
      continue;
    }

    const QString targetPath = QDir(destinationPath).filePath(cleanPath);
    const QString targetDir = QFileInfo(targetPath).path();
    if (!createdDirs.contains(targetDir)) {
      if (!QDir().exists(targetDir)) {
        QDir().mkpath(targetDir);
      }
      createdDirs.insert(targetDir);
    }

    setDiskEntryPathname(entry, targetPath);
    const int headerStatus = archive_write_header(writer, entry);
    if (headerStatus != ARCHIVE_OK && headerStatus != ARCHIVE_WARN) {
      if (errorMessage)
        *errorMessage = QString::fromUtf8(archive_error_string(writer));
      archive_write_free(writer);
      archive_read_free(reader);
      return false;
    }

    const void *buffer = nullptr;
    size_t size = 0;
    la_int64_t offset = 0;
    while (true) {
      status = archive_read_data_block(reader, &buffer, &size, &offset);
      if (status != ARCHIVE_OK && status != ARCHIVE_WARN)
        break;

      if (cancel && cancel->load()) {
        if (errorMessage)
          *errorMessage = QObject::tr("The archive operation was cancelled.");
        archive_write_free(writer);
        archive_read_free(reader);
        return false;
      }

      if (archive_write_data_block(writer, buffer, size, offset) < ARCHIVE_WARN) {
        if (errorMessage)
          *errorMessage = QString::fromUtf8(archive_error_string(writer));
        archive_write_free(writer);
        archive_read_free(reader);
        return false;
      }
    }

    if (status != ARCHIVE_EOF && status != ARCHIVE_OK && status != ARCHIVE_WARN) {
      if (errorMessage)
        *errorMessage = QString::fromUtf8(archive_error_string(reader));
      archive_write_free(writer);
      archive_read_free(reader);
      return false;
    }

    archive_write_finish_entry(writer);
  }

  if (status != ARCHIVE_EOF) {
    if (errorMessage)
      *errorMessage = QString::fromUtf8(archive_error_string(reader));
    archive_write_free(writer);
    archive_read_free(reader);
    return false;
  }
  archive_write_free(writer);
  archive_read_free(reader);
  return true;
#else
  Q_UNUSED(archivePath);
  Q_UNUSED(destinationPath);
  Q_UNUSED(selectedEntries);
  Q_UNUSED(errorMessage);
  Q_UNUSED(cancel);
  Q_UNUSED(password);
  return false;
#endif
}

namespace {

bool supportedWritableArchive(const QString &archivePath) {
  const QString lower = archivePath.toLower();
  return lower.endsWith(QStringLiteral(".zip"))
      || lower.endsWith(QStringLiteral(".tar"))
      || lower.endsWith(QStringLiteral(".tar.gz"))
      || lower.endsWith(QStringLiteral(".tgz"))
      || lower.endsWith(QStringLiteral(".7z"));
}

bool writeDirectoryArchive(const QString &outputPath, const QString &formatPath,
                           const QString &rootPath,
                           QString *errorMessage, const OperationCancel &cancel,
                           const ArchiveOptions &options = {}) {
#ifdef MATTERPACKR_HAS_LIBARCHIVE
  archive *writer = archive_write_new();
  if (!writer) {
    if (errorMessage)
      *errorMessage = QObject::tr("Could not initialize the libarchive writer.");
    return false;
  }
  const QString lower = formatPath.toLower();
  int formatStatus = ARCHIVE_OK;
  if (lower.endsWith(QStringLiteral(".zip")))
    formatStatus = archive_write_set_format_zip(writer);
  else if (lower.endsWith(QStringLiteral(".7z")))
    formatStatus = archive_write_set_format_7zip(writer);
  else
    formatStatus = archive_write_set_format_pax_restricted(writer);
  if (formatStatus != ARCHIVE_OK) {
    if (errorMessage)
      *errorMessage = QString::fromUtf8(archive_error_string(writer));
    archive_write_free(writer);
    return false;
  }
  if (!lower.endsWith(QStringLiteral(".7z"))) {
    archive_write_set_options(writer, "hdrcharset=UTF-8");
  }
  if (!options.password.isEmpty() && lower.endsWith(QStringLiteral(".zip"))) {
    if (archive_write_set_options(writer, "encryption=aes256") != ARCHIVE_OK
        || archive_write_set_passphrase(
               writer, options.password.toUtf8().constData()) != ARCHIVE_OK) {
      if (errorMessage)
        *errorMessage = QString::fromUtf8(archive_error_string(writer));
      archive_write_free(writer);
      return false;
    }
    if (lower.endsWith(QStringLiteral(".tar.gz"))
        || lower.endsWith(QStringLiteral(".tgz"))) {
      if (archive_write_add_filter_gzip(writer) != ARCHIVE_OK) {
        if (errorMessage)
          *errorMessage = QString::fromUtf8(archive_error_string(writer));
        archive_write_free(writer);
        return false;
      }
    }
  }

  if (openArchiveForWrite(writer, outputPath) != ARCHIVE_OK) {
    if (errorMessage)
      *errorMessage = QString::fromUtf8(archive_error_string(writer));
    archive_write_free(writer);
    return false;
  }

  QDir root(rootPath);
  QDirIterator iterator(rootPath, QDir::AllEntries | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);
  while (iterator.hasNext()) {
    if (cancel && cancel->load()) {
      if (errorMessage)
        *errorMessage = QObject::tr("The archive operation was cancelled.");
      archive_write_free(writer);
      return false;
    }
    const QString sourcePath = iterator.next();
    const QString relativePath = root.relativeFilePath(sourcePath).replace('\\', '/');
    if (!isSafeEntryPath(relativePath))
      continue;

    QFileInfo info(sourcePath);
    archive_entry *entry = archive_entry_new();
    setArchiveEntryPathname(entry, relativePath);
    archive_entry_set_filetype(entry, info.isDir() ? AE_IFDIR : AE_IFREG);
    archive_entry_set_perm(entry, info.isDir() ? 0755 : 0644);
    archive_entry_set_mtime(entry, info.lastModified().toSecsSinceEpoch(), 0);
    archive_entry_set_size(entry, info.isFile() ? info.size() : 0);
    if (archive_write_header(writer, entry) != ARCHIVE_OK) {
      if (errorMessage)
        *errorMessage = QString::fromUtf8(archive_error_string(writer));
      archive_entry_free(entry);
      archive_write_free(writer);
      return false;
    }

    if (info.isFile()) {
      QFile input(sourcePath);
      if (!input.open(QIODevice::ReadOnly)) {
        if (errorMessage)
          *errorMessage = QObject::tr("Could not read file: %1").arg(sourcePath);
        archive_entry_free(entry);
        archive_write_free(writer);
        return false;
      }
      QByteArray buffer;
      buffer.resize(1024 * 1024);
      while (!input.atEnd()) {
        if (cancel && cancel->load()) {
          if (errorMessage)
            *errorMessage = QObject::tr("The archive operation was cancelled.");
          archive_entry_free(entry);
          archive_write_free(writer);
          return false;
        }
        const qint64 read = input.read(buffer.data(), buffer.size());
        if (read < 0 || archive_write_data(writer, buffer.constData(), read) < 0) {
          if (errorMessage)
            *errorMessage = QString::fromUtf8(archive_error_string(writer));
          archive_entry_free(entry);
          archive_write_free(writer);
          return false;
        }
      }
    }
    archive_write_finish_entry(writer);
    archive_entry_free(entry);
  }

  if (archive_write_close(writer) != ARCHIVE_OK) {
    if (errorMessage)
      *errorMessage = QString::fromUtf8(archive_error_string(writer));
    archive_write_free(writer);
    return false;
  }
  archive_write_free(writer);
  if (lower.endsWith(QStringLiteral(".zip"))) {
    stampMatterPackrZipComment(outputPath, !options.password.isEmpty());
  }
  return true;
#else
  Q_UNUSED(outputPath); Q_UNUSED(formatPath); Q_UNUSED(rootPath);
  Q_UNUSED(errorMessage); Q_UNUSED(cancel);
  return false;
#endif
}

bool replaceFromDirectory(const QString &archivePath, const QString &rootPath,
                          QString *errorMessage, const OperationCancel &cancel) {
  const QFileInfo archiveInfo(archivePath);
  const QString archiveDir = archiveInfo.absolutePath();

  auto cleanupFile = [](const QString &path) {
    if (path.isEmpty())
      return;
    for (int i = 0; i < 10; ++i) {
      if (!QFile::exists(path))
        return;
      if (QFile::remove(path))
        return;
      QThread::msleep(50);
    }
#ifdef Q_OS_WIN
    if (QFile::exists(path)) {
      DeleteFileW(QDir::toNativeSeparators(path).toStdWString().c_str());
    }
#endif
  };

  // Clean up any stale leftover replacement or backup files from previous runs
  QDir dir(archiveDir);
  const QStringList staleFiles = dir.entryList(
      {QStringLiteral(".matterpackr-replacement-*"), QStringLiteral("*.matterpackr-backup")},
      QDir::Files | QDir::Hidden);
  for (const QString &stale : staleFiles) {
    cleanupFile(dir.filePath(stale));
  }

  // Generate a unique replacement filename and immediately close and destroy QTemporaryFile
  // so no file handle is kept open by Qt's QFSFileEngine on Windows.
  QString replacementPath;
  {
    QTemporaryFile temp(dir.filePath(QStringLiteral(".matterpackr-replacement-XXXXXX")));
    temp.setAutoRemove(false);
    if (!temp.open()) {
      if (errorMessage)
        *errorMessage = QObject::tr("Could not prepare the replacement archive.");
      return false;
    }
    replacementPath = temp.fileName();
    temp.close();
  }
  cleanupFile(replacementPath);

  if (!writeDirectoryArchive(replacementPath, archivePath, rootPath,
                             errorMessage, cancel)) {
    cleanupFile(replacementPath);
    return false;
  }

  const QString backupPath = archivePath + QStringLiteral(".matterpackr-backup");
  cleanupFile(backupPath);

  bool installed = false;
#ifdef Q_OS_WIN
  const std::wstring wArchive = QDir::toNativeSeparators(archivePath).toStdWString();
  const std::wstring wReplacement = QDir::toNativeSeparators(replacementPath).toStdWString();
  const std::wstring wBackup = QDir::toNativeSeparators(backupPath).toStdWString();

  // Try Win32 ReplaceFileW first (atomic, preserves NTFS metadata and handles)
  for (int attempt = 0; attempt < 5 && !installed; ++attempt) {
    if (ReplaceFileW(wArchive.c_str(), wReplacement.c_str(), wBackup.c_str(),
                     REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr)) {
      installed = true;
      break;
    }
    QThread::msleep(100);
  }
#endif

  if (!installed) {
    if (!QFile::rename(archivePath, backupPath)) {
      cleanupFile(replacementPath);
      if (errorMessage)
        *errorMessage = QObject::tr("Could not safely replace the original archive.");
      return false;
    }
    for (int attempt = 0; attempt < 5 && !installed; ++attempt) {
      installed = QFile::rename(replacementPath, archivePath);
      if (!installed)
        QThread::msleep(100);
    }
  }

  if (!installed) {
    // Fallback: copy replacement over destination
    cleanupFile(archivePath);
    for (int attempt = 0; attempt < 5 && !installed; ++attempt) {
      installed = QFile::copy(replacementPath, archivePath);
      if (!installed)
        QThread::msleep(100);
    }
    if (installed) {
      cleanupFile(replacementPath);
      cleanupFile(backupPath);
      return true;
    }
    // Restore backup if copy failed
    QFile::rename(backupPath, archivePath);
    cleanupFile(replacementPath);
    if (errorMessage)
      *errorMessage = QObject::tr("Could not install the replacement archive.");
    return false;
  }

  cleanupFile(replacementPath);
  cleanupFile(backupPath);
  return true;
}

bool copyTree(const QString &sourcePath, const QString &destinationPath,
              QString *errorMessage) {
  const QFileInfo sourceInfo(sourcePath);
  if (sourceInfo.isDir()) {
    if (!QDir().mkpath(destinationPath))
      return false;
    QDirIterator iterator(sourcePath, QDir::AllEntries | QDir::NoDotAndDotDot);
    while (iterator.hasNext()) {
      const QString child = iterator.next();
      if (!copyTree(child, QDir(destinationPath).filePath(QFileInfo(child).fileName()),
                    errorMessage))
        return false;
    }
    return true;
  }
  if (!QFile::copy(sourcePath, destinationPath)) {
    if (errorMessage)
      *errorMessage = QObject::tr("Could not stage file: %1").arg(sourcePath);
    return false;
  }
  return true;
}

}

bool createEmpty(const QString &archivePath, QString *errorMessage,
                 const OperationCancel &cancel, const ArchiveOptions &options) {
  if (!supportedWritableArchive(archivePath)) {
    if (errorMessage)
      *errorMessage = QObject::tr("Native writing supports only ZIP and uncompressed TAR files.");
    return false;
  }
  QTemporaryDir root;
  return root.isValid() && writeDirectoryArchive(archivePath, archivePath, root.path(),
                                                 errorMessage, cancel, options);
}

bool addFiles(const QString &archivePath, const QStringList &files,
              QString *errorMessage, const OperationCancel &cancel) {
  if (!supportedWritableArchive(archivePath)) {
    if (errorMessage)
      *errorMessage = QObject::tr("Native writing supports only ZIP and uncompressed TAR files.");
    return false;
  }
  QTemporaryDir root;
  if (!root.isValid() || !extractEntries(archivePath, root.path(), {}, errorMessage, cancel))
    return false;
  for (const QString &filePath : files) {
    if (cancel && cancel->load())
      return false;
    const QFileInfo info(filePath);
    const QString destination = QDir(root.path()).filePath(info.fileName());
    if (!copyTree(filePath, destination, errorMessage))
      return false;
  }
  return replaceFromDirectory(archivePath, root.path(), errorMessage, cancel);
}

bool removeEntries(const QString &archivePath, const QStringList &entryPaths,
                   QString *errorMessage, const OperationCancel &cancel) {
  if (!supportedWritableArchive(archivePath)) {
    if (errorMessage)
      *errorMessage = QObject::tr("Native writing supports only ZIP and uncompressed TAR files.");
    return false;
  }
  QTemporaryDir root;
  if (!root.isValid() || !extractEntries(archivePath, root.path(), {}, errorMessage, cancel))
    return false;
  for (const QString &entryPath : entryPaths) {
    if (cancel && cancel->load())
      return false;
    if (!isSafeEntryPath(entryPath))
      continue;
    const QString target = QDir(root.path()).filePath(QDir::cleanPath(entryPath));
    QFileInfo info(target);
    if (info.isDir()) {
      if (!QDir(target).removeRecursively()) {
        if (errorMessage)
          *errorMessage = QObject::tr("Could not remove archive directory: %1").arg(entryPath);
        return false;
      }
    } else if (info.exists() && !QFile::remove(target)) {
      if (errorMessage)
        *errorMessage = QObject::tr("Could not remove archive entry: %1").arg(entryPath);
      return false;
    }
  }
  return replaceFromDirectory(archivePath, root.path(), errorMessage, cancel);
}

bool create7z(const QString &archivePath, const QStringList &files,
              QString *errorMessage, const OperationCancel &cancel,
              const ArchiveOptions &options) {
  Q_UNUSED(options);
  if (!files.isEmpty()) {
    QTemporaryDir root;
    if (!root.isValid()) {
      if (errorMessage)
        *errorMessage = QObject::tr("Could not prepare the new archive.");
      return false;
    }
    for (const QString &filePath : files) {
      const QFileInfo info(filePath);
      if (!info.exists() || !copyTree(filePath,
          QDir(root.path()).filePath(info.fileName()), errorMessage))
        return false;
    }
    return writeDirectoryArchive(archivePath, archivePath, root.path(),
                                 errorMessage, cancel);
  }
  return createEmpty(archivePath, errorMessage, cancel, options);
}

bool createZip(const QString &archivePath, const QStringList &files,
               const ArchiveOptions &options, QString *errorMessage,
               const OperationCancel &cancel) {
  QTemporaryDir root;
  if (!root.isValid()) {
    if (errorMessage)
      *errorMessage = QObject::tr("Could not prepare the new archive.");
    return false;
  }
  for (const QString &filePath : files) {
    const QFileInfo info(filePath);
    if (!info.exists() || !copyTree(filePath,
        QDir(root.path()).filePath(info.fileName()), errorMessage))
      return false;
  }
  return writeDirectoryArchive(archivePath, archivePath, root.path(),
                               errorMessage, cancel, options);
}

bool add7z(const QString &archivePath, const QStringList &files,
           QString *errorMessage, const OperationCancel &cancel) {
  return addFiles(archivePath, files, errorMessage, cancel);
}

bool remove7z(const QString &archivePath, const QStringList &entryPaths,
              QString *errorMessage, const OperationCancel &cancel) {
  return removeEntries(archivePath, entryPaths, errorMessage, cancel);
}

}

#include "device_source.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <cerrno>
#include <dirent.h>

namespace kobalt::pocketbook {
QVector<library::Folder> shelfFolders(const QString &internal, const QString &card)
{
    QVector<library::Folder> folders;
    for (const auto &root : { internal, card }) {
        const auto path = QDir::cleanPath(root);
        if (root.isEmpty() || path == QLatin1String("/"))
            continue;
        bool known = false;
        for (const auto &folder : folders)
            known = known || folder.key == path;
        if (!known)
            folders.append({ path, QFileInfo(path).fileName() });
    }
    return folders;
}

bool shelfSkipsFolder(const QString &name)
{
    return name.isEmpty() || name.startsWith('.')
            || name.compare(QLatin1String("system"), Qt::CaseInsensitive) == 0
            || name.compare(QLatin1String("applications"), Qt::CaseInsensitive) == 0;
}

DeviceSource::DeviceSource(QString card)
    : local(library::LocalSource::Options{ {}, QDir::cleanPath(card) })
{
}

bool DeviceSource::available(const QString &folder) const
{
    return local.available(folder);
}

std::unique_ptr<QIODevice> DeviceSource::open(const library::Entry &entry)
{
    return local.open(entry);
}

bool DeviceSource::list(const library::Folder &folder, QVector<library::Entry> &files,
                        const std::atomic<bool> &cancelled)
{
    const QFileInfo root(folder.key);
    if (!root.isDir() || !root.isReadable() || !available(folder.key))
        return false;
    // As the local source reads a folder: a failed read must not look like an empty one, or
    // the scan would take every book of the root off the shelf.
    const QDir directory(root.absoluteFilePath());
    const auto close = [](DIR *dir) { ::closedir(dir); };
    const std::unique_ptr<DIR, decltype(close)> stream(
            ::opendir(QFile::encodeName(directory.path()).constData()), close);
    if (!stream)
        return false;
    bool complete = true;
    QStringList names;
    while (!cancelled.load()) {
        errno = 0;
        const auto *entry = ::readdir(stream.get());
        if (!entry) {
            if (errno)
                complete = false;
            break;
        }
        const auto name = QFile::decodeName(entry->d_name);
        if (!shelfSkipsFolder(name))
            names.append(name);
    }
    names.sort();
    for (const auto &name : names) {
        if (cancelled.load())
            return false;
        const QFileInfo info(directory, name);
        if (info.isSymLink())
            continue;
        if (!info.exists()) {
            complete = false;
            continue;
        }
        const auto path = info.absoluteFilePath();
        if (info.isDir()) {
            QVector<library::Entry> below;
            if (!local.list({ path, {} }, below, cancelled))
                complete = false;
            // The books belong to the storage root, whichever folder of it they are in.
            for (auto &file : below) {
                file.folder = folder.key;
                files.append(file);
            }
            continue;
        }
        if (!info.isFile() || !info.isReadable() || !library::isBookName(name))
            continue;
        files.append({ path, folder.key, info.fileName(), info.size(),
                       info.lastModified().toMSecsSinceEpoch() });
    }
    return complete && !cancelled.load() && available(folder.key);
}
} // namespace kobalt::pocketbook

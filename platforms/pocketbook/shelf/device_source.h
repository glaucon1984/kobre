#pragma once
#include "library/scanner.h"

namespace kobalt::pocketbook {
// The folders of the Library's shelf: the whole internal storage and the whole memory card,
// which is what the PocketBook's own library lists. The card's folder is kept when no card is
// in: a root that is not mounted lists as unavailable and its books stay on the shelf.
QVector<library::Folder> shelfFolders(const QString &internal, const QString &card);

// A folder at the top of a storage root that holds no books of the user's: the firmware's
// `system`, `applications` (this reader's own files, and other apps') and anything hidden.
// FAT keeps the case a folder was made with, so the name is compared without it.
bool shelfSkipsFolder(const QString &name);

// Lists a storage root without those folders. Everything below the others is listed by the
// Library's own local source, so the rules for links, unreadable files and book names are its.
class DeviceSource final : public library::Source
{
public:
    // `card`: the memory card's mount point. Empty while there is none, it is not a card.
    explicit DeviceSource(QString card);

    bool list(const library::Folder &folder, QVector<library::Entry> &files,
              const std::atomic<bool> &cancelled) override;
    bool available(const QString &folder) const override;
    std::unique_ptr<QIODevice> open(const library::Entry &entry) override;

private:
    library::LocalSource local;
};
} // namespace kobalt::pocketbook

#pragma once
#include "library/library_index.h"
#include <QHash>
#include <QString>

namespace kobalt::pocketbook {
// What the PocketBook's library database (explorer-3.db, table books_settings) holds about a
// book the user has opened: when it was last opened, how far it was read and whether it is
// finished. The reader keeps those rows itself while a book is open (host/explorer_progress.h),
// and the firmware's own reader keeps them for the books it opens, so the database is the one
// record of reading that both readers share.
struct FirmwareState
{
    // Milliseconds since the epoch, as the shelf keeps its own times.
    qint64 opened = 0;
    int percent = 0;
    bool finished = false;
};

// The state of every book the profile has opened, by the book's path. Read-only, on the
// calling thread, which must not be the GUI thread on the device. `ok` is false when the
// database could not be read; no state is then known, which is not the same as no book read.
QHash<QString, FirmwareState> readFirmwareStates(const QString &database, const QString &profile,
                                                 bool *ok = nullptr);

// Whether the shelf's entry takes the firmware's state. It does when the firmware saw the book
// opened later than the shelf did. A book the user marked in the Library keeps the mark until
// it is opened again, and a book the shelf hides stays as it is.
bool takesFirmwareState(const library::Book &book, const FirmwareState &state);
} // namespace kobalt::pocketbook

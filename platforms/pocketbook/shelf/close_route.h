#pragma once

namespace kobalt::pocketbook {
// Where the reader's book came from, which decides where its close leads.
enum class BookOrigin {
    // The firmware started the reader with the book: PocketBook's library, its home screen,
    // "Open with", or the last book reopened at boot.
    PocketBook,
    // The book was chosen in the reader's own Library.
    Library
};

// What follows a closed book.
enum class AfterClose {
    // The reader ends and PocketBook's home screen is next, as before there was a Library.
    Leave,
    // The reader shows its Library.
    Library,
    // The reader opens the book chosen in Recent books.
    RecentBook
};

struct CloseRequest
{
    BookOrigin origin = BookOrigin::PocketBook;
    // The reader is on its way out whatever the book: the Home key, an update that the
    // launcher installs at the next start, the storage leaving for a computer.
    bool leaving = false;
    // A book was chosen in Recent books and is still there to open.
    bool recentChosen = false;
    // The user's setting "Return to the Library", off unless chosen.
    bool returnToLibrary = false;
};

// A book goes back to where it was opened from, unless the reader is leaving or another book
// was chosen. The setting sends the books opened from PocketBook to the Library as well. A
// book that could not be opened is closed like any other: its error shows over the Library
// when that is where the close leads.
inline AfterClose afterClose(const CloseRequest &request)
{
    if (request.leaving)
        return AfterClose::Leave;
    if (request.recentChosen)
        return AfterClose::RecentBook;
    if (request.origin == BookOrigin::Library || request.returnToLibrary)
        return AfterClose::Library;
    return AfterClose::Leave;
}

// The label of the reading menu's way out says where it leads.
inline bool closeLeadsToLibrary(BookOrigin origin, bool returnToLibrary)
{
    return afterClose({ origin, false, false, returnToLibrary }) == AfterClose::Library;
}
} // namespace kobalt::pocketbook

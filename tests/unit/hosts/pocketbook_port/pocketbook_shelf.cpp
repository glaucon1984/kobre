// The PocketBook port's Library, off the device: where a closed book leads, which folders of
// the storage the shelf lists, what it reads from the firmware's library database, and a scan
// of a storage root through to a shelf entry that takes the firmware's reading state. The
// screen and the host's half (platforms/pocketbook/host/library.cpp) need the device.
#include "shelf/close_route.h"
#include "shelf/device_source.h"
#include "shelf/firmware_states.h"
#include "library/library_store.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <atomic>
using namespace kobalt;
using namespace kobalt::pocketbook;

namespace {
void require(bool condition, const char *what)
{
    if (!condition)
        qFatal("%s", what);
}

bool touch(const QString &path)
{
    QFile file(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly);
}

// A book returns to where it was opened from; the setting sends the books opened from
// PocketBook to the Library too; leaving and a book chosen in Recent books come first.
void checkRoute()
{
    using Origin = BookOrigin;
    require(afterClose({ Origin::PocketBook, false, false, false }) == AfterClose::Leave,
            "a book from PocketBook leaves for PocketBook, as before there was a Library");
    require(afterClose({ Origin::PocketBook, false, false, true }) == AfterClose::Library,
            "the setting sends a book from PocketBook to the Library");
    for (bool setting : { false, true }) {
        require(afterClose({ Origin::Library, false, false, setting }) == AfterClose::Library,
                "a book from the Library returns to it, whatever the setting");
        for (auto origin : { Origin::PocketBook, Origin::Library }) {
            require(afterClose({ origin, true, false, setting }) == AfterClose::Leave,
                    "the Home key, an update and the storage leaving end the reader");
            require(afterClose({ origin, true, true, setting }) == AfterClose::Leave,
                    "leaving comes before a book chosen in Recent books");
            require(afterClose({ origin, false, true, setting }) == AfterClose::RecentBook,
                    "a book chosen in Recent books opens, wherever the first came from");
        }
    }
    require(!closeLeadsToLibrary(Origin::PocketBook, false)
                    && closeLeadsToLibrary(Origin::PocketBook, true)
                    && closeLeadsToLibrary(Origin::Library, false),
            "the Back key follows the same rule");
}

void checkFolders()
{
    const auto both = shelfFolders("/mnt/ext1", "/mnt/ext2");
    require(both.size() == 2 && both[0].key == "/mnt/ext1" && both[1].key == "/mnt/ext2",
            "the internal storage and the memory card");
    require(shelfFolders("/mnt/ext1/", "").size() == 1
                    && shelfFolders("/mnt/ext1/", "")[0].key == "/mnt/ext1",
            "no card, and a path as the shelf keys it");
    require(shelfFolders("/mnt/ext1", "/mnt/ext1").size() == 1, "one root is listed once");
    require(shelfFolders("/", "").isEmpty(), "never the whole file system");
    for (const auto *name :
         { "system", "System", "applications", "APPLICATIONS", ".thumbnails", "" })
        require(shelfSkipsFolder(QString::fromLatin1(name)),
                "a folder without books of the user's");
    for (const auto *name : { "Books", "Preloaded Books", "systems", "My applications", "Kobalt" })
        require(!shelfSkipsFolder(QString::fromLatin1(name)), "a folder of the user's");
}

// The storage root as the device has it: books in any folder, the firmware's and the apps'
// folders beside them.
void checkSource()
{
    QTemporaryDir storage;
    const auto root = storage.path();
    for (const auto *file :
         { "top.epub", "Books/a.epub", "Books/Series/b.epub3", "Preloaded Books/c.epub",
           "Books/notes.txt", "Books/.hidden.epub", "system/cover.epub", "System/other.epub",
           "applications/kobalt/help.epub", ".trash/gone.epub", "Books/.private/secret.epub" })
        require(touch(root + '/' + QString::fromLatin1(file)), "the storage's files");
    DeviceSource source({});
    std::atomic<bool> cancelled{ false };
    QVector<library::Entry> files;
    require(source.list({ root, "storage" }, files, cancelled), "a complete listing");
    QStringList keys;
    for (const auto &file : files) {
        require(file.folder == root, "every book belongs to the storage root");
        require(file.key == root + '/' + file.key.mid(root.size() + 1) && !file.name.isEmpty(),
                "a book's key is its path");
        keys.append(file.key.mid(root.size() + 1));
    }
    keys.sort();
    require(keys
                    == QStringList({ "Books/Series/b.epub3", "Books/a.epub",
                                     "Preloaded Books/c.epub", "top.epub" }),
            "the user's books, without the firmware's folders, the apps' and anything hidden");

    files.clear();
    require(!source.list({ root + "/missing", {} }, files, cancelled) && files.isEmpty(),
            "a root that is not there lists nothing and removes nothing");
    require(!source.list({ root + "/top.epub", {} }, files, cancelled), "a file is not a root");
    cancelled = true;
    require(!source.list({ root, {} }, files, cancelled), "a cancelled listing is not complete");

    // A card's mount point without a card in it is a folder of the root file system.
    DeviceSource carded(root + "/Books");
    cancelled = false;
    files.clear();
    require(!carded.available(root + "/Books")
                    && !carded.list({ root + "/Books", {} }, files, cancelled) && files.isEmpty(),
            "no card in the slot: unavailable, so its books stay on the shelf");
    require(carded.available(root), "the internal storage is always there");
}

// The firmware's library database with the columns the shelf reads.
QString makeDatabase(const QString &directory, const QString &root)
{
    const auto path = directory + "/explorer-3.db";
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", "fixture");
        db.setDatabaseName(path);
        require(db.open(), "create the fixture database");
        QSqlQuery query(db);
        for (const auto *sql :
             { "CREATE TABLE profiles(id INTEGER PRIMARY KEY,name TEXT)",
               "CREATE TABLE folders(id INTEGER PRIMARY KEY,storageid INTEGER,name TEXT)",
               "CREATE TABLE files(id INTEGER PRIMARY KEY,storageid INTEGER,folder_id INTEGER,book_id INTEGER,"
               "filename TEXT)",
               "CREATE TABLE books_settings(bookid INTEGER,profileid INTEGER,position TEXT,position_ts INTEGER,"
               "cpage INTEGER,npage INTEGER,opentime INTEGER,completed INTEGER,PRIMARY KEY(bookid,profileid))",
               "INSERT INTO profiles VALUES(1,'default'),(2,'guest')" })
            require(query.exec(QString::fromLatin1(sql)), sql);
        require(query.prepare("INSERT INTO folders VALUES(?,1,?)"), "prepare a folder");
        int id = 0;
        for (const auto *folder : { "/Books", "/Books/Series", "/Preloaded Books" }) {
            query.addBindValue(++id);
            query.addBindValue(root + QString::fromLatin1(folder));
            require(query.exec(), "add a folder");
        }
        for (const auto *sql :
             { // book 10 is the same file in two folders; 14 was never opened; 15 has no pages yet.
               "INSERT INTO files VALUES(1,1,1,10,'a.epub'),(2,1,2,10,'a.epub'),(3,1,2,11,'b.epub3'),"
               "(4,1,3,12,'c.epub'),(5,1,1,13,'guest.epub'),(6,1,1,14,'new.epub'),(7,1,1,15,'opened.epub')",
               "INSERT INTO books_settings(bookid,profileid,cpage,npage,opentime,completed) VALUES"
               "(10,1,234,447,1797625787,0),(11,1,0,1037,1794532858,0),(12,1,886,887,1796254588,1),"
               "(13,2,5,10,1796000000,0),(14,1,NULL,NULL,0,0),(15,1,NULL,NULL,1790000000,0)" })
            require(query.exec(QString::fromLatin1(sql)), sql);
    }
    QSqlDatabase::removeDatabase("fixture");
    return path;
}

void checkStates(const QString &database, const QString &root)
{
    bool ok = false;
    const auto states = readFirmwareStates(database, "default", &ok);
    require(ok && states.size() == 5, "every book the profile opened, by each of its paths");
    const auto a = states.value(root + "/Books/a.epub");
    require(a.opened == 1797625787000LL && a.percent == 52 && !a.finished,
            "page 235 of 447, last opened by the firmware's clock in milliseconds");
    require(states.value(root + "/Books/Series/a.epub").opened == a.opened,
            "the same book in its other folder");
    require(states.value(root + "/Books/Series/b.epub3").percent == 0,
            "the first page of a long book is 0 %");
    const auto c = states.value(root + "/Preloaded Books/c.epub");
    require(c.finished && c.percent == 100, "a finished book");
    const auto opened = states.value(root + "/Books/opened.epub");
    require(opened.opened == 1790000000000LL && opened.percent == 0,
            "opened, with no page written yet");
    require(!states.contains(root + "/Books/guest.epub")
                    && !states.contains(root + "/Books/new.epub"),
            "not another profile's reading, and not a book that was never opened");
    require(readFirmwareStates(database, "guest", &ok).size() == 1 && ok,
            "each profile has its own");
    require(readFirmwareStates(database, "nobody", &ok).isEmpty() && ok,
            "an unknown profile has read nothing");
    require(readFirmwareStates(root + "/no-such.db", "default", &ok).isEmpty() && !ok
                    && !QFileInfo::exists(root + "/no-such.db"),
            "a missing database is not created, and is not the same as nothing read");

    library::Book book;
    book.key = root + "/Books/a.epub";
    require(takesFirmwareState(book, a), "a book the shelf has never seen opened");
    book.opened = a.opened;
    require(!takesFirmwareState(book, a), "the shelf already has this opening");
    book.opened = a.opened + 1;
    require(!takesFirmwareState(book, a), "the shelf's own record is the later one");
    book.opened = 1;
    book.mark = library::Book::Mark::Unread;
    require(!takesFirmwareState(book, a), "marked unread in the Library, until it is opened again");
    book.mark = library::Book::Mark::Finished;
    require(!takesFirmwareState(book, a), "marked finished in the Library");
    book.mark = library::Book::Mark::None;
    book.hidden = true;
    require(!takesFirmwareState(book, a), "a file the shelf hides");
    require(!takesFirmwareState(library::Book{}, a) && !takesFirmwareState(book, FirmwareState{}),
            "nothing to take without a book or without an opening");
}

// The whole way: a storage root scanned through the port's source, then the firmware's states
// taken over as the host does when the Library is shown.
void checkShelf(const QString &database, const QString &root, const QString &profile)
{
    const auto book = root + "/Books/a.epub", preloaded = root + "/Preloaded Books/c.epub";
    for (const auto &copy :
         { book, preloaded, root + "/system/cover.epub", root + "/Books/new.epub" }) {
        QFile::remove(copy);
        require(QDir().mkpath(QFileInfo(copy).absolutePath())
                        && QFile::copy(QStringLiteral(KOBALT_TEST_SHELF_BOOK), copy),
                "copy the test book");
    }
    library::Store store(profile, std::make_shared<DeviceSource>(QString()));
    require(store.available(), "the shelf's catalogue");
    store.addFolders(shelfFolders(root, {}));
    QElapsedTimer elapsed;
    elapsed.start();
    while (store.scanning() && elapsed.elapsed() < 20000)
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 50);
    require(!store.scanning(), "the scan did not finish");
    const auto &books = store.index().books;
    require(books.contains(book) && books.contains(preloaded)
                    && books.contains(root + "/Books/new.epub")
                    && !books.contains(root + "/system/cover.epub")
                    && store.index().visibleCount() == 3,
            "the scan lists the user's books and not the firmware's folder");
    require(books.value(book).status() == library::Status::New && books.value(book).folder == root,
            "a scanned book is new, in the storage root");

    int revisions = 0, immediate = 0;
    store.changed = [&](library::Store::Change change) {
        ++revisions;
        immediate += change != library::Store::Change::Scan;
    };
    bool ok = false;
    const auto states = readFirmwareStates(database, "default", &ok);
    const auto snapshot = store.index().books;
    int taken = 0;
    for (const auto &entry : snapshot) {
        const auto state = states.constFind(entry.key);
        if (state == states.constEnd() || !takesFirmwareState(entry, *state))
            continue;
        store.setReadingState(entry.key, state->opened, state->percent, state->finished);
        ++taken;
    }
    require(ok && taken == 2 && revisions == 2 && immediate == 0,
            "two books take a state, as scan progress that the view redraws at its own pace");
    require(books.value(book).status() == library::Status::Reading
                    && books.value(book).percent == 52
                    && books.value(book).opened == 1797625787000LL,
            "the book read on the device is being read on the shelf");
    require(books.value(preloaded).status() == library::Status::Finished,
            "the finished book is finished");
    require(books.value(root + "/Books/new.epub").status() == library::Status::New,
            "the unopened one is new");
    for (const auto &entry : books) {
        const auto state = states.constFind(entry.key);
        require(state == states.constEnd() || !takesFirmwareState(entry, *state),
                "a second pass takes nothing");
    }
    // What the host writes when the reader closes the book: the reader's own figure, stamped
    // after the firmware's row, so the next pass leaves it alone.
    store.setReadingState(book, states.value(book).opened + 5000, 60, false);
    require(books.value(book).percent == 60
                    && !takesFirmwareState(books.value(book), states.value(book)),
            "the shelf keeps what the reader saved at the close");
    store.setReadingState(root + "/Books/missing.epub", 1, 1, false);
    require(!books.contains(root + "/Books/missing.epub"),
            "no entry is made for a book the shelf does not list");
    store.setReadingState(book, 7, 250, true);
    require(books.value(book).percent == 100 && books.value(book).finished,
            "a percentage stays in range");
    store.changed = {};
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    checkRoute();
    checkFolders();
    checkSource();
    QTemporaryDir storage;
    const auto database = makeDatabase(storage.path(), storage.path());
    checkStates(database, storage.path());
    QTemporaryDir profile;
    checkShelf(database, storage.path(), profile.path());
    qInfo("PASS: the close route, the shelf's folders and source, the firmware's reading states and a scanned "
          "shelf that takes them");
    return 0;
}

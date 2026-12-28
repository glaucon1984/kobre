// The host's Library: Kobalt's Library screen (hosts/shared/start_screen.h) over a shelf of the
// books on the device, shown when the reader is started without a book, and the route a closed
// book takes (shelf/close_route.h). What is decided here for the port is in
// doc/pocketbook-notes.md, "The Library and Recent books".
#include "host.h"
#include "services.h"
#include "sleep_screen_files.h"
#include "shelf/device_source.h"
#include "shelf/firmware_states.h"
#include "hosts/pocketbook/home_progress.h"
#include "hosts/shared/canvas.h"
#include "hosts/shared/start_screen.h"
#include "app/library/library_view.h"
#include "library/library_store.h"
#include "storage/reader_storage.h"
#include "storage/record_writer.h"
#include "support/main_thread.h"
#include "support/qt_compat.h"
#include <QApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QScreen>
#include <QTimer>
#include <inkview.h>
#include <unistd.h>

namespace kobalt::platform {
void flashNextFrame();
}

namespace kobalt::pocketbook {
namespace {
// The firmware's library database, which the reader's progress bridge writes too
// (explorer_progress.cpp), and the two storage roots it lists books from.
const char *libraryDatabase = "/mnt/ext1/system/explorer-3/explorer-3.db";
const char *internalStorage = "/mnt/ext1";
const char *memoryCard = SDCARDDIR;

// Widgets below `root` whose painting is off although their parent paints and nobody asked
// for it to be off: what a parent that stopped painting for a while leaves behind when a
// child was made or shown meanwhile.
bool leftUnpainted(const QWidget *widget)
{
    return !widget->updatesEnabled() && !widget->testAttribute(Qt::WA_ForceUpdatesDisabled)
            && widget->parentWidget() && widget->parentWidget()->updatesEnabled();
}

int unpainted(const QWidget *root)
{
    int count = 0;
    for (const auto *child : root->findChildren<QWidget *>())
        count += !child->updatesEnabled();
    return count;
}

// Parents come before their children in the list, so one pass reaches the whole tree.
int repairUpdates(QWidget *root)
{
    int count = 0;
    for (auto *child : root->findChildren<QWidget *>())
        if (leftUnpainted(child)) {
            child->setUpdatesEnabled(true);
            ++count;
        }
    return count;
}

QString firmwareProfile()
{
    const char *name = GetCurrentProfile();
    return name && *name ? QString::fromUtf8(name) : QStringLiteral("default");
}
} // namespace

// The shelf is Kobalt's own catalogue in the profile, scanned from the storage. Recent books
// are not taken from it but from the firmware's history of opened books, as upstream's own
// PocketBook host lists them for a book that PocketBook opened: the list is then the same
// whether or not the shelf was ever scanned, and it has the books read before there was one.
library::Store &Host::shelf()
{
    if (shelf_)
        return *shelf_;
    // Known exception: the catalogue is read on this thread, once per process.
    mainthread::AllowBlocking allow("library opening");
    shelf_ = std::make_unique<library::Store>(
            profileDirectory, std::make_shared<DeviceSource>(QString::fromLatin1(memoryCard)));
    auto recent = HomeProgress(QString::fromLatin1(libraryDatabase), {}, firmwareProfile())
                          .recentSource(profileDirectory, QString::fromLatin1(internalStorage),
                                        QString::fromLatin1(memoryCard));
    // The list is read on a worker with nothing on the panel moving: the device would suspend
    // under it two seconds after the tap that asked for it (Host::pollIdleWork).
    recent.load = [load = std::move(recent.load), busy = recentWork](
                          library::Index &index, const QString &current, const QString &target,
                          int capacity, const std::atomic_bool &cancelled) {
        ++*busy;
        auto books = load(index, current, target, capacity, cancelled);
        --*busy;
        return books;
    };
    shelf_->setRecentSource(std::move(recent));
    return *shelf_;
}

shell::StartScreen *Host::startScreen()
{
    if (libraryScreen)
        return libraryScreen;
    const auto services = readerServices();
    auto &store = shelf();
    // The folder named in the empty shelf's "Copy books to %1, then rescan."
    libraryScreen = new shell::StartScreen(
            services.display.presentation, store, {}, this, QStringLiteral("your PocketBook"),
            QGraphicsItem::NoCache, {}, shell::StartScreen::InitialPage::Book);
    libraryScreen->setLibraryExitAction([this] { close(); }, {},
                                        shell::StartScreen::Destination::Home);
    libraryScreen->setKeyboardFactory(services.integrations.keyboard);
    libraryScreen->applyLibraryTheme(controller.preferences(), controller.fontInputs());
    addWidget(libraryScreen);
    connect(libraryScreen, &shell::StartScreen::bookRequested, this,
            [this](const QString &key) { openFromLibrary(key); });
    connect(libraryScreen, &shell::StartScreen::passageRequested, this, &Host::openFromLibrary);
    // Cancel on the loading screen closes the opening, and the close leads back here.
    libraryScreen->bindOpening(controller);
    connect(libraryScreen, &shell::StartScreen::removeBookRequested, &store,
            &library::Store::removeBook);
    connect(libraryScreen, &shell::StartScreen::markUnreadRequested, this,
            [this](const QString &key) {
                if (controller.resetBook(key))
                    shelf().setMark(key, library::Book::Mark::Unread);
            });
    return libraryScreen;
}

bool Host::libraryShown() const
{
    return libraryScreen && currentWidget() == libraryScreen && libraryScreen->libraryShown();
}

void Host::showLibrary()
{
    auto *screen = startScreen();
    auto &store = shelf();
    screen->setEnabled(true);
    // The reader's theme and text size may have changed in the book that just closed.
    screen->applyLibraryTheme(controller.preferences(), controller.fontInputs());
    const auto error = std::exchange(openError, {});
    if (error.isEmpty())
        screen->showLibrary();
    else
        screen->showLibraryError(error);
    setCurrentWidget(screen);
    if (const int repaired = repairUpdates(this))
        qInfo("kobalt-pb: painting switched on again for %d widgets of the Library", repaired);
    update();
    // Whatever was on the panel (a page, the loading screen) goes in one flash.
    platform::flashNextFrame();
    // The scan, once per start: the folders at the first start of all, then what changed in
    // them, unless the Library's "check at start" is off. A scan that a book interrupted
    // (beginLibraryOpen) goes on with the books it has not read yet.
    if (!std::exchange(shelfScanned, true)) {
        QVector<library::Folder> missing;
        for (const auto &folder :
             shelfFolders(QString::fromLatin1(internalStorage), QString::fromLatin1(memoryCard)))
            if (!store.index().hasFolder(folder.key))
                missing.append(folder);
        if (!missing.isEmpty())
            store.addFolders(missing);
        else if (store.index().settings.checkAtStart || std::exchange(scanInterrupted, false))
            store.scan();
        scanInterrupted = false;
        qInfo("kobalt-pb: Library shown, %d books on the shelf%s", int(store.index().books.size()),
              store.scanning() ? ", scanning" : "");
    }
    importFirmwareStates();
    libraryPoll.start();
    pollLibrary();
}

// The reading state the firmware's database has for the shelf's books: read off this thread,
// taken over where the firmware saw the book opened later than the shelf did (a book read in
// PocketBook's own reader, or in this one before the shelf listed it).
void Host::importFirmwareStates()
{
    if (!libraryWrites)
        libraryWrites =
                std::make_unique<storage::RecordWriter>(storage::RecordWriter::Delivery::All);
    statesRead.start();
    auto states = std::make_shared<QHash<QString, FirmwareState>>();
    libraryWrites->post(
            [states, profile = firmwareProfile()] {
                bool ok = false;
                *states = readFirmwareStates(QString::fromLatin1(libraryDatabase), profile, &ok);
                return ok;
            },
            [this, states](bool ok) {
                qt::invoke(
                        this,
                        [this, states, ok] {
                            if (!ok || !shelf_) {
                                // Once: a scan asks again every few seconds.
                                static bool told = false;
                                if (!std::exchange(told, true))
                                    qInfo("kobalt-pb: the library database's reading states were not read");
                                return;
                            }
                            int taken = 0;
                            // A copy: taking a state over changes the shelf it is read from.
                            const auto books = shelf_->index().books;
                            for (const auto &book : books) {
                                const auto state = states->constFind(book.key);
                                if (state == states->constEnd()
                                    || !takesFirmwareState(book, *state))
                                    continue;
                                shelf_->setReadingState(book.key, state->opened, state->percent,
                                                        state->finished);
                                ++taken;
                            }
                            if (taken)
                                qInfo("kobalt-pb: %d books of the shelf took the firmware library's reading "
                                      "state",
                                      taken);
                        },
                        Qt::QueuedConnection);
            });
}

// Every 500 ms of awake time while the Library is shown. The scan reads each new book (its
// metadata and cover) on its own thread, minutes for a first scan of a few hundred books, and
// a suspended device reads none: awake while it runs, for scanLimit at most at a time; a touch
// or key starts the count again.
void Host::pollLibrary()
{
    if (!libraryScreen || currentWidget() != libraryScreen || libraryAsleep || quitting) {
        libraryPoll.stop();
        if (std::exchange(scanBusy, false))
            updateKeepAwake();
        return;
    }
    const bool scanning = shelf_ && shelf_->scanning();
    // The books a scan adds get the firmware's reading state as they come, and the last of
    // them when it ends: a first scan would otherwise show every book as new for minutes.
    if (scanning ? !statesRead.isValid() || statesRead.elapsed() >= 5000
                 : std::exchange(scanSeen, false))
        importFirmwareStates();
    scanSeen = scanning;
    if (scanning && !scanBusy && !scanSpent) {
        scanBusy = true;
        scanHeld.start();
        updateKeepAwake();
    } else if (scanBusy && (!scanning || scanHeld.elapsed() >= scanLimit)) {
        scanBusy = false;
        scanSpent = scanning;
        updateKeepAwake();
        if (scanning)
            qWarning(
                    "kobalt-pb: Library scan still running after %lld s awake, the device may sleep again",
                    static_cast<long long>(scanHeld.elapsed() / 1000));
        else
            qInfo("kobalt-pb: Library scan done, awake for it %lld s, %d books on the shelf",
                  static_cast<long long>(scanHeld.elapsed() / 1000),
                  int(shelf_->index().books.size()));
    }
}

// EVT_BACKGROUND with the Library on the panel: a standby, or a cable to a computer, which
// ends the app without another word once PC Link is chosen and takes the storage with it.
// What the shelf has not saved yet goes to the flash now, and a scan is stopped before the
// storage leaves; after a standby the next start's scan reads what this one did not.
void Host::libraryStandby()
{
    if (libraryAsleep)
        return;
    libraryAsleep = true;
    const bool usbPlug = IsUSBconnected() > 0 && !usbAtLastInput;
    libraryPoll.stop();
    if (std::exchange(scanBusy, false))
        updateKeepAwake();
    if (libraryScreen->libraryShown())
        libraryScreen->library()->prepareForSleep();
    if (shelf_) {
        if (usbPlug) {
            mainthread::AllowBlocking allow("library save");
            shelf_->finishScan();
        }
        shelf_->save();
    }
    ::sync();
    qInfo("kobalt-pb: %s with the Library shown, shelf saved",
          usbPlug ? "USB connected" : "standby");
}

void Host::setReturnToLibrary(bool on, std::function<void(bool)> done)
{
    if (!libraryWrites)
        libraryWrites =
                std::make_unique<storage::RecordWriter>(storage::RecordWriter::Delivery::All);
    libraryWrites->post(
            [path = preferencesPath, on] {
                return storage::updatePreferences(
                        path, {}, qt::object({ { QString::fromLatin1(returnToLibraryKey), on } }));
            },
            [this, on, done = std::move(done)](bool saved) {
                qt::invoke(
                        this,
                        [this, on, saved, done] {
                            if (saved)
                                returnToLibrary = on;
                            qInfo("kobalt-pb: return to the Library %s%s", on ? "on" : "off",
                                  saved ? "" : " NOT saved");
                            if (done)
                                done(saved);
                        },
                        Qt::QueuedConnection);
            });
}

// The page is on the panel. The book's entry on the shelf, when it has one, is marked as
// opened now, and the reader gets its Recent books.
void Host::attachShelf()
{
    if (!controller.reading())
        return;
    QElapsedTimer clock;
    clock.start();
    const bool made = !shelf_;
    auto &store = shelf();
    shelfKey = store.index().books.contains(bookPath) ? bookPath : QString();
    if (!shelfKey.isEmpty())
        store.setOpened(shelfKey);
    controller.enableRecentBooks(store);
    // On the GUI thread, with a page on the panel: worth a line when it is not nothing.
    if (made || clock.elapsed() > 20)
        qInfo("kobalt-pb: shelf %s in %lld ms, %d books, this one %s", made ? "read" : "attached",
              static_cast<long long>(clock.elapsed()), int(store.index().books.size()),
              shelfKey.isEmpty() ? "not on it" : "on it");
}

void Host::openFromLibrary(const QString &key, const QString &position, const QString &fingerprint)
{
    if (closing || quitting || openingBusy || !controller.idle())
        return;
    const QString path = QFileInfo(key).absoluteFilePath();
    const auto &books = shelf().index().books;
    const auto book = books.constFind(path);
    if (book == books.constEnd() || book->hidden)
        return;
    // A finished book starts again, as in Kobalt's Library everywhere, and so does one marked
    // unread: the firmware's database still has the place PocketBook's reader left it at.
    const bool restart =
            book->mark != library::Book::Mark::None || book->status() == library::Status::Finished;
    origin = BookOrigin::Library;
    beginLibraryOpen(path, restart, position, fingerprint, true);
}

// A book opened by this process itself: from the shelf (the Library stays on the panel until
// the loading screen is due, or the book is there first) or from Recent books (the loading
// screen at once). Its `origin` is set by the caller: a book chosen in Recent books keeps the
// origin of the book it was chosen from.
void Host::beginLibraryOpen(const QString &path, bool restart, const QString &position,
                            const QString &fingerprint, bool fromShelf)
{
    resetBook();
    openError.clear();
    bookPath = path;
    // The page turn is sacred: a scan does not read books beside the one being read. It stops
    // after the book it is on and goes on when the Library is shown again.
    if (shelf_ && shelf_->scanning()) {
        mainthread::AllowBlocking allow("library save");
        shelf_->finishScan();
        shelfScanned = false;
        scanInterrupted = true;
        qInfo("kobalt-pb: Library scan interrupted for the book");
    }
    auto *screen = startScreen();
    screen->setEnabled(true);
    if (!fromShelf) {
        screen->applyLibraryTheme(controller.preferences(), controller.fontInputs());
        platform::flashNextFrame();
    }
    using Origin = shell::StartScreen::Origin;
    screen->showOpening(path, fromShelf ? Origin::Library : Origin::Direct);
    setCurrentWidget(screen);
    openingBusy = true;
    updateKeepAwake();
    qInfo("kobalt-pb: opening %s from %s", qPrintable(path),
          fromShelf ? "the Library" : "Recent books");
    // Painting may have been left switched off below this window by the close (seen on the
    // device: the loading screen of a second switch was never painted). Put right what can
    // paint again, as upstream's canvas does for its own pages, and ask for the frame.
    int repaired = repairUpdates(this);
    // The loading screen itself is a window of its own inside the canvas, not a child of this one.
    if (auto *canvas = screen->openingCanvas(); canvas && canvas->content) {
        if (!canvas->content->updatesEnabled()) {
            canvas->content->setUpdatesEnabled(true);
            ++repaired;
        }
        repaired += repairUpdates(canvas->content);
        canvas->viewport()->update();
    }
    if (repaired)
        qInfo("kobalt-pb: painting switched on again for %d widgets under the loading screen",
              repaired);
    update();
    const quint64 serial = bookSerial;
    auto begun = std::make_shared<bool>(false);
    const auto begin = [this, screen, serial, begun, path, restart, position, fingerprint] {
        if (std::exchange(*begun, true) || serial != bookSerial || closing || !controller.idle())
            return;
        controller.open(path, size(), {}, restart, position, screen->openingThumbnail(),
                        fingerprint);
    };
    // The loading screen first, so that it is on the panel while the engine works. The open
    // does not depend on it: that frame once did not come, and the book then never opened.
    screen->whenOpeningReady(begin);
    QTimer::singleShot(600, this, [this, begun, begin] {
        if (*begun)
            return;
        qWarning("kobalt-pb: the loading screen was not painted in 600 ms (window %s, painting %s, "
                 "%d widgets not painting): opening the book anyway",
                 isVisible() ? "visible" : "hidden", updatesEnabled() ? "on" : "off",
                 unpainted(this));
        begin();
    });
}

// A book is closed and its engine has drained (the controller's `closed`), or a book did not
// open. The shelf's entry takes the place the reader saved, then the close goes where
// afterClose() says.
void Host::bookClosed()
{
    if (shelf_ && !shelfKey.isEmpty()) {
        const auto state = controller.savedState(shelfKey);
        if (!state.isEmpty()) {
            const auto progress = library::savedProgress(state);
            // Stamped now, which is after the last save the reader made through the firmware's
            // database: the shelf keeps the reader's own figure (importFirmwareStates).
            shelf_->setReadingState(shelfKey, QDateTime::currentMSecsSinceEpoch(), progress.percent,
                                    progress.finished);
        }
    }
    shelfKey.clear();
    const QString recent = shelf_ ? controller.takeRecentBook(*shelf_) : QString();
    switch (afterClose({ origin, closing, !recent.isEmpty(), returnToLibrary })) {
    case AfterClose::Leave:
        // As before there was a Library: the app ends and PocketBook's home screen is next.
        if (closing)
            close();
        else
            qApp->quit();
        return;
    case AfterClose::RecentBook:
        qInfo("kobalt-pb: switching to the book chosen in Recent books");
        beginLibraryOpen(recent, false, {}, {}, false);
        return;
    case AfterClose::Library:
        resetBook();
        showLibrary();
        return;
    }
}

// Between two books of one process: everything the host kept for the closed book goes, the
// panel is turned as the device is held (the reader's own restore of the start orientation
// was not shown, see rotateScreen), and painting is on again for the page set next.
void Host::resetBook()
{
    ++bookSerial;
    bookPath.clear();
    notePages.clear();
    notePagesAsked.invalidate();
    bookCover = {};
    bookPrivate = bootLogoForBook = stockApplied = firmwareScreensLeft = false;
    asleep = false;
    openingBusy = downloadBusy = syncBusy = notesBusy = false;
    syncPoll.stop();
    idleWorkPoll.stop();
    releaseIdleWork("book closed");
    idleWorkSeen.invalidate();
    idleWorkSpent = false;
    sleepRefreshTimer.stop();
    sleepRefreshBusyTimeout.stop();
    sleepRefreshHolds = sleepRefreshRetries = 0;
    sleepRefreshTurn = composingSleepImage = false;
    lastPageTurn.invalidate();
    heldTurnClock.invalidate();
    dialogClock.invalidate();
    settingsClock.invalidate();
    rotationClock.invalidate();
    // The firmware's own lock picture is back (leaveFirmwareScreens): nothing of the closed
    // book's is left to reload at the next book's first page turn.
    takeLockReloadPending();
    settingsFlushed = false;
    quitting = false;
    const auto held =
            startOrientation(heldOrientation >= 0 ? heldOrientation : GetGSensorOrientation());
    if (const auto *screen = QGuiApplication::primaryScreen();
        screen && screen->orientation() != held)
        rotateScreen(held);
    setUpdatesEnabled(true);
    updateKeepAwake();
}
} // namespace kobalt::pocketbook

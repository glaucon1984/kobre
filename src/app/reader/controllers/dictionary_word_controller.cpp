#include "dictionary_word_controller.h"
#include "app/reader/panels/bookmark_list.h"
#include "app/reader/panels/dictionary_panel.h"
#include "app/reader/panels/word_list.h"
#include "app/reader/panels/word_page.h"
#include "app/reader/settings/dictionaries_page.h"
#include "dictionaries/manager.h"
#include "settings/features.h"
#include "reading/reader_session.h"
#include "reading/reading_book.h"
#include "reading/reading_progress.h"
#include "storage/bookmark_store.h"
#include "support/qt_compat.h"
#include "support/strings.h"
#include "ui/dialogs/modals.h"
#include "ui/panel_timing.h"
#include <QDateTime>
#include <QJsonObject>
#include <QUrl>
#include <utility>

namespace kobalt::reader {
DictionaryWordController::DictionaryWordController(ReadingBook &book,
                                                   const QJsonObject &preferences,
                                                   OverlayPiece<DictionaryPanel> &panel)
    : book(book), preferences(preferences), dictionaryPanel(panel)
{
}

DictionaryWordController::~DictionaryWordController()
{
    detachSettings();
}

void DictionaryWordController::initialize(std::unique_ptr<DictionaryService> service,
                                          bool downloadable, QObject *owner)
{
    if (downloadable) {
        auto manager = std::make_unique<DictionaryManager>(book.paths().directory + "/dictionaries",
                                                           std::move(service), owner);
        downloads = manager.get();
        service = std::move(manager);
    }
    dictionary = std::move(service);
    if (!book.dictionaryChoice().isEmpty()) {
        QString error;
        dictionary->select(book.identity(), book.dictionaryChoice(), &error);
    }
}

void DictionaryWordController::attachSettings(DictionariesPage &page, const QString &language,
                                              SyncNetworkFactory network,
                                              SyncNetworkFactory wifiFallback)
{
    detachSettings();
    if (!downloads)
        return;
    settingsPage = &page;
    auto *dictionarySettings = &page;
    auto *manager = downloads;
    dictionarySettings->setLanguage(language);
    const auto catalog = kobalt::DictionaryManager::catalog();
    dictionarySettings->setCatalog(catalog);
    auto updateDictionaries = [this, manager, dictionarySettings, catalog,
                               previous = QSet<QString>{},
                               sizes = QHash<QString, qint64>{}]() mutable {
        QSet<QString> installed;
        for (const auto &entry : catalog)
            if (manager->installed(entry.id))
                installed.insert(entry.id);
        if (installed != previous) {
            sizes = manager->installedSizes();
            previous = installed;
        }
        dictionarySettings->setStorage(sizes, manager->availableBytes());
        const auto transfer = manager->transfer();
        dictionarySettings->setTransfer(transfer);
        dictionarySettings->setState(installed, manager->busy(), transfer.result,
                                     manager->removingIds());
        if (dictionaryPanel.built())
            dictionaryPanel->setChoices(manager->choices());
    };
    dictionarySettings->installRequested = [this, manager, network,
                                            wifiFallback](const QString &id) {
        if (wifiFallback || !network) {
            manager->download(id);
            return;
        }
        if (!dictionaryNetwork)
            dictionaryNetwork = network();
        if (!dictionaryNetwork) {
            manager->download(id);
            return;
        }
        dictionaryNetwork->prepare(true,
                                   [guard = QPointer<DictionaryManager>(manager), id](bool ready) {
                                       if (guard && ready)
                                           guard->download(id);
                                   });
    };
    if (wifiFallback) {
        offerWifi =
                connect(manager, &DictionaryManager::downloadConnectionFailed, dictionarySettings,
                        [wifiFallback, dictionarySettings](const QString &id) {
                            dictionarySettings->offerWifiDownload(id, wifiFallback());
                        });
    }
    dictionarySettings->removeRequested = [manager, dictionarySettings,
                                           catalog](const QString &id) {
        QString error;
        if (!manager->remove(id, &error)) {
            QSet<QString> installed;
            for (const auto &entry : catalog)
                if (manager->installed(entry.id))
                    installed.insert(entry.id);
            dictionarySettings->setState(installed, manager->busy(), DictionaryDownloadResult::None,
                                         manager->removingIds());
        }
    };
    dictionarySettings->cancelRequested = [this, manager] {
        if (dictionaryNetwork)
            dictionaryNetwork->cancel();
        manager->cancel();
    };
    // The page's controls go with Settings, and the connection with them.
    transferProgress = connect(manager, &DictionaryManager::progressChanged, dictionarySettings,
                               [manager, dictionarySettings] {
                                   dictionarySettings->setTransfer(manager->transfer());
                               });
    transferChanged =
            connect(manager, &DictionaryManager::changed, dictionarySettings, updateDictionaries);
    updateDictionaries();
}

void DictionaryWordController::detachSettings()
{
    // A transfer can outlive a settings rebuild. Only release the old page.
    disconnect(transferChanged);
    disconnect(transferProgress);
    disconnect(offerWifi);
    if (settingsPage) {
        settingsPage->installRequested = {};
        settingsPage->removeRequested = {};
        settingsPage->cancelRequested = {};
        settingsPage.clear();
    }
}

void DictionaryWordController::enableWords()
{
    savedWords = std::make_unique<SavedWords>(book.paths().directory);
}

void DictionaryWordController::watchWords()
{
    if (!savedWords)
        return;
    savedWords->relocate(wordsBook(), wordsSource(), book.session()->title(),
                         book.session()->author());
    savedWords->changed = [this] { reloadWords(); };
}

bool DictionaryWordController::wordsEnabled() const
{
    return savedWords && features::enabled(preferences, features::Words);
}

bool DictionaryWordController::discardQueuedWrites()
{
    return !savedWords || savedWords->discardQueuedWrites();
}

void DictionaryWordController::closeStore()
{
    detach();
    savedWords.reset();
}

void DictionaryWordController::buildFeedback(QWidget &parent)
{
    if (!savedWords)
        return;
    feedback = new ui::ButtonFeedback(&parent);
    feedback->setObjectName("wordNotice");
}

void DictionaryWordController::stackPanel(OverlayManager::Stack &stack)
{
    stack.panel(dictionaryPanel);
}

void DictionaryWordController::stackFeedback(OverlayManager::Stack &stack) const
{
    stack.anchor(feedback.data());
}

void DictionaryWordController::addFeedback(OverlayManager::Inventory &inventory) const
{
    inventory.add({ { feedback.data(), OverlayManager::Role::Popup,
                      OverlayManager::Removal::Controls } });
}

void DictionaryWordController::addPanel(OverlayManager::Inventory &inventory) const
{
    inventory.add({ { dictionaryPanel.built(), OverlayManager::Role::Panel,
                      OverlayManager::Removal::Controls } });
}

bool DictionaryWordController::isFeedback(const QObject *object) const
{
    return feedback && feedback.data() == object;
}

void DictionaryWordController::placeFeedback(const QRect &area)
{
    if (feedback) {
        feedback->setGeometry(area);
        feedback->reposition();
    }
}

void DictionaryWordController::showWordNotice(const QString &text)
{
    if (feedback && feedback->parentWidget()->isVisible() && dictionaryPanel.built()
        && canShowFeedback())
        feedback->showFor(dictionaryPanel->saveActionButton(), text);
}

void DictionaryWordController::attachDictionary(std::function<bool()> available,
                                                std::function<void(bool)> present,
                                                std::function<void()> writeError)
{
    lookupAvailable = available;
    const auto canRequest = [guard = QPointer<DictionaryWordController>(this),
                             panel = QPointer<DictionaryPanel>(dictionaryPanel.built()),
                             available = std::move(available)] {
        return guard && panel && guard->dictionaryPanel.is(panel.data()) && available();
    };
    canShowFeedback = canRequest;
    dictionaryPanel->requested = [this, canRequest, present](const QString &query) {
        if (!canRequest())
            return;
        // With plugin answers first, the sheet keeps its content until the new word's card
        // or definition is ready.
        if (pluginAnswersFirst()) {
            pending = true;
            syncPluginControls();
            askPlugins(query, [this, canRequest, present, query](const plugins::Card &card) {
                syncPluginControls();
                // Suspension alone dismisses nothing; end the lookup as closing the sheet does.
                if (!canRequest()) {
                    if (plugins.dismiss)
                        plugins.dismiss();
                    return;
                }
                dictionaryVisit = { query, lookup(query) };
                if (!canRequest())
                    return;
                openingCard = card;
                present(true);
                openingCard = {};
            });
            return;
        }
        dictionaryVisit = { query, lookup(query) };
        present(true);
        askPlugins(query);
    };
    // A word inside a definition opens on its own definition at once, also with plugin
    // answers first; plugin answers join it as choices.
    dictionaryPanel->nestedRequested = [this, canRequest, present](const QString &query) {
        if (!canRequest() || dictionaryVisit.query.isEmpty() || query == dictionaryVisit.query)
            return;
        endLookupWait();
        dictionaryVisit.page = dictionaryPanel->definitionPage();
        dictionaryVisit.definitionWord = dictionaryPanel->definitionWord();
        dictionaryHistory.append(std::move(dictionaryVisit));
        dictionaryVisit = { query, lookup(query) };
        present(true);
        askPlugins(query);
    };
    dictionaryPanel->backRequested = [this, canRequest, present] {
        if (!canRequest() || dictionaryHistory.isEmpty())
            return;
        endLookupWait();
        dictionaryVisit = dictionaryHistory.takeLast();
        present(false);
        askPlugins(dictionaryVisit.query);
    };
    dictionaryPanel->chosen = [this, canRequest, present, writeError](const QString &id) {
        if (!canRequest())
            return;
        const auto previous = dictionaryPanel->shownDictionary();
        QString error;
        if (!dictionary->select(book.identity(), id, &error)) {
            kobalt::DictionaryResult result;
            result.error = error;
            dictionaryVisit.result = result;
            dictionaryVisit.page = 0;
            dictionaryVisit.definitionWord = {};
            present(false);
            return;
        }
        book.saveDictionaryChoice(
                id, [this, previous, canRequest, present, writeError](bool saved) {
                    if (!saved) {
                        if (!previous.isEmpty()) {
                            QString ignored;
                            dictionary->select(book.identity(), previous, &ignored);
                        }
                        writeError();
                        return;
                    }
                    if (!canRequest() || !dictionaryPanel.shown())
                        return;
                    dictionaryVisit.result = lookup(dictionaryVisit.query);
                    dictionaryVisit.page = 0;
                    dictionaryVisit.definitionWord = {};
                    present(true);
                });
    };
    if (savedWords)
        dictionaryPanel->saveToggled = [this, canRequest](bool save) {
            if (canRequest())
                saveLookedUpWord(save);
        };
}

DictionaryResult DictionaryWordController::lookup(const QString &query)
{
    return dictionary->lookup(book.identity(), query);
}

void DictionaryWordController::lookupSelection(const TextRange &selection, SelectionActions actions)
{
    if (selection.start.isEmpty() || selection.end.isEmpty())
        return;
    const auto epoch = ++selectionEpoch;
    pending = true;
    QPointer<DictionaryWordController> guard(this);
    actions.syncControls();
    if (!guard || guard->selectionEpoch != epoch)
        return;
    ui::PanelTiming timing("dictionary");
    book.session()->textRange(
            selection.start, selection.end,
            [guard, epoch, actions = std::move(actions), timing](TextRange range) mutable {
                if (!guard || guard->selectionEpoch != epoch || actions.hidden()
                    || actions.suspended())
                    return;
                timing.stage("range");
                guard->pending = false;
                const auto query = range.text.simplified();
                if (query.isEmpty()) {
                    actions.syncControls();
                    return;
                }
                actions.locate();
                guard->dictionaryHistory.clear();
                guard->lookupContext = range.context;
                guard->lookupPosition = range.start;
                // The definition opens at once and plugin answers join it as choices. When
                // the user chose plugin answers first, the sheet instead waits a moment for
                // a card and opens on it, or on the definition when no plugin answers in time.
                if (guard->pluginAnswersFirst()) {
                    guard->pending = true;
                    actions.syncControls();
                    guard->askPlugins(query,
                                      [guard, epoch, actions, timing,
                                       query](const plugins::Card &card) mutable {
                                          if (!guard || guard->selectionEpoch != epoch)
                                              return;
                                          if (!guard->lookupAvailable
                                              || !guard->lookupAvailable()) {
                                              // Suspension alone dismisses nothing.
                                              if ((actions.hidden() || actions.suspended())
                                                  && guard->plugins.dismiss)
                                                  guard->plugins.dismiss();
                                              return;
                                          }
                                          timing.stage("plugins");
                                          guard->openSelection(query, card, actions, timing);
                                      });
                    return;
                }
                guard->openSelection(query, {}, actions, timing);
                if (guard && guard->selectionEpoch == epoch && guard->dictionaryPanel.shown())
                    guard->askPlugins(query);
            },
            true);
}

void DictionaryWordController::openSelection(const QString &query, const plugins::Card &first,
                                             SelectionActions &actions, ui::PanelTiming &timing)
{
    const auto epoch = selectionEpoch;
    QPointer<DictionaryWordController> guard(this);
    const auto result = lookup(query);
    // A native dictionary can reenter the reader and dismiss this visit.
    if (!guard || selectionEpoch != epoch || actions.hidden())
        return;
    timing.stage("lookup");
    timing.field("chars", result.html.size());
    dictionaryVisit = { query, result };
    openingCard = first;
    actions.present(timing);
    if (!guard)
        return;
    openingCard = {};
    actions.syncControls();
}

void DictionaryWordController::syncPluginControls() const
{
    if (plugins.syncControls)
        plugins.syncControls();
}

void DictionaryWordController::endLookupWait()
{
    if (!pluginWait)
        return;
    pluginWait = 0;
    pending = false;
    syncPluginControls();
}

void DictionaryWordController::askPlugins(const QString &query,
                                          std::function<void(const plugins::Card &)> opening)
{
    pluginWait = 0;
    if (dictionaryPanel.built())
        dictionaryPanel->clearPluginCards();
    QPointer<DictionaryWordController> guard(this);
    // Ends the wait of a lookup that opens on a plugin's answer.
    const auto open = [guard, opening](const plugins::Card &card) {
        guard->pluginWait = 0;
        guard->pending = false;
        opening(card);
    };
    if (!plugins.ask) {
        if (opening)
            open({});
        return;
    }
    const quint64 request = ++pluginRequest;
    const auto epoch = selectionEpoch;
    if (opening)
        pluginWait = request;
    // True while the sheet still waits for this request to open it.
    const auto waiting = [guard, request, epoch] {
        return guard && guard->pluginWait == request && guard->selectionEpoch == epoch;
    };
    const bool asked = plugins.ask(
            query,
            [guard, request, epoch, waiting, open](plugins::Card card) {
                if (waiting()) {
                    open(card);
                    return;
                }
                if (!guard || guard->pluginRequest != request || guard->selectionEpoch != epoch
                    || !guard->lookupAvailable || !guard->lookupAvailable()
                    || !guard->dictionaryPanel.shown())
                    return;
                guard->dictionaryPanel->addPluginCard(card);
            },
            [waiting, open] {
                if (waiting())
                    open({});
            });
    if (!asked) {
        if (opening && waiting())
            open({});
        return;
    }
    if (opening)
        kobalt::qt::later(plugins.waitMs, this, [waiting, open] {
            if (waiting())
                open({});
        });
}

std::function<void()> DictionaryWordController::forCurrentVisit(std::function<void()> ready)
{
    QPointer<DictionaryWordController> guard(this);
    return [guard, epoch = selectionEpoch, ready = std::move(ready)] {
        if (guard && guard->selectionEpoch == epoch)
            ready();
    };
}

void DictionaryWordController::showVisit(const QRect &bounds, const QRect &area, bool vertical,
                                         bool record)
{
    if (feedback)
        feedback->hide();
    dictionaryPanel->open(dictionaryVisit.query, dictionaryVisit.result, bounds,
                          !dictionaryHistory.isEmpty(), dictionaryVisit.page,
                          dictionaryVisit.definitionWord, area, vertical,
                          openingCard.isEmpty() ? nullptr : &openingCard);
    updateLookupSavedState(record);
}

void DictionaryWordController::cancelVisit()
{
    if (feedback)
        feedback->hide();
    ++selectionEpoch;
    pending = false;
    pluginWait = 0;
    openingCard = {};
    dictionaryVisit = {};
    dictionaryHistory.clear();
    lookupContext.clear();
    lookupPosition.clear();
    ++savedLookupEpoch;
    lookupSnapshot = {};
}

void DictionaryWordController::disableSaving()
{
    if (feedback)
        feedback->hide();
    ++savedLookupEpoch;
    lookupSnapshot = {};
    if (dictionaryPanel.built())
        dictionaryPanel->setSaved(false, false);
}

void DictionaryWordController::setSortOrder(const QString &order)
{
    if (wordList)
        wordList->setSortOrder(order);
}

void DictionaryWordController::setUseScreens(bool screens)
{
    if (wordList)
        wordList->useScreens = screens;
}

void DictionaryWordController::closeWordPages()
{
    if (allWords)
        allWords->hide();
    if (wordPage)
        wordPage->hide();
}

void DictionaryWordController::detach()
{
    detachSettings();
    cancelVisit();
    ++listRequest;
    if (dictionaryPanel.built()) {
        dictionaryPanel->requested = {};
        dictionaryPanel->nestedRequested = {};
        dictionaryPanel->backRequested = {};
        dictionaryPanel->chosen = {};
        dictionaryPanel->saveToggled = {};
        dictionaryPanel->cardSizeChanged = {};
        dictionaryPanel->dismissed = {};
        dictionaryPanel->searchRequested = {};
        dictionaryPanel->webSearchAvailable = {};
        dictionaryPanel->webSearchRequested = {};
    }
    if (bookmarkList) {
        bookmarkList->wordsRequested = {};
        bookmarkList->allWordsRequested = {};
        bookmarkList->wordsLayoutRequested = {};
    }
    if (wordList) {
        wordList->cancelPendingSelection();
        wordList->selected = {};
        wordList->removeRequested = {};
    }
    if (allWords) {
        allWords->cancelPendingSelection();
        allWords->selected = {};
        allWords->removeRequested = {};
        allWords->back = {};
        allWords->layoutRequested = {};
    }
    if (wordPage) {
        wordPage->back = {};
        wordPage->removeRequested = {};
        wordPage->passageRequested = {};
    }
    dictionaryPanel.reset();
    feedback.clear();
    canShowFeedback = {};
    bookmarkList = nullptr;
    wordList = nullptr;
    allWords = nullptr;
    wordPage = nullptr;
}

void DictionaryWordController::attachWords(BookmarkList &marks, WordList &words, WordList &library,
                                           WordPage &page, std::function<WordStyle()> style,
                                           std::function<void()> hidePopover,
                                           std::function<void(const QString &)> goToPassage)
{
    wordStyle = std::move(style);
    hideAnnotationPopover = std::move(hidePopover);
    bookmarkList = &marks;
    wordList = &words;
    wordList->setSortOrder(preferences.value("marks_sort").toString("position"));
    wordList->selected = [this](const SavedWord &word) { openWord(*wordList, word); };
    wordList->removeRequested = [this](const SavedWord &word) {
        savedWords->removeKey(word.book, word.storedKey);
    };
    bookmarkList->wordsRequested = [this] {
        if (features::enabled(preferences, features::Words))
            showWords();
    };
    bookmarkList->allWordsRequested = [this] { showAllWords(); };
    // Both cover the Bookmarks list and share its place between the reader's bars.
    allWords = &library;
    allWords->back = [this] { allWords->hide(); };
    allWords->selected = [this](const SavedWord &word) { openWord(*allWords, word); };
    allWords->removeRequested = wordList->removeRequested;
    const auto changeWordsLayout = [this](bool enabled) {
        largeWords = enabled;
        wordList->setLargeWords(enabled);
        allWords->setLargeWords(enabled);
        bookmarkList->setLargeWords(enabled);
    };
    bookmarkList->wordsLayoutRequested = [this, changeWordsLayout] {
        changeWordsLayout(!wordList->largeWordsShown());
    };
    allWords->layoutRequested = changeWordsLayout;
    if (!largeWords)
        changeWordsLayout(false);
    wordPage = &page;
    wordPage->back = [this] { wordPage->hide(); };
    wordPage->removeRequested = [this](const SavedWord &word) {
        savedWords->removeKey(word.book, word.storedKey);
        wordPage->hide();
    };
    wordPage->passageRequested = [this, goToPassage](const SavedWord &word) {
        wordPage->hide();
        if (allWords)
            allWords->hide();
        bookmarkList->hide();
        goToPassage(word.position);
    };
}

void DictionaryWordController::saveLookedUpWord(bool save)
{
    if (lookupSnapshot.book.isEmpty() || !features::enabled(preferences, features::Words))
        return;
    const auto epoch = ++savedLookupEpoch;
    QPointer<DictionaryWordController> guard(this);
    const auto finished = [guard, epoch, save](bool ok) {
        if (!guard || guard->savedLookupEpoch != epoch || !guard->dictionaryPanel.built()
            || guard->dictionaryPanel->isHidden()
            || !features::enabled(guard->preferences, features::Words))
            return;
        if (!ok)
            guard->dictionaryPanel->setSaved(!save, true);
        guard->showWordNotice(strings::get(!ok            ? "words.update_failed"
                                                   : save ? "words.added"
                                                          : "words.removed"));
    };
    if (save)
        savedWords->record(lookupSnapshot, finished);
    else
        savedWords->remove(lookupSnapshot.book, lookupSnapshot.word, finished);
    dictionaryPanel->setSaved(save, true);
}

// The Library's key for this file: the host's source key, or a local path.
QString DictionaryWordController::wordsSource() const
{
    return book.sourceKey().isEmpty() && book.identity().startsWith("file://")
            ? QUrl(book.identity()).toLocalFile()
            : book.sourceKey();
}

QString DictionaryWordController::wordsBook() const
{
    return BookmarkStore::bookKey(book.identity(), book.fingerprint());
}

void DictionaryWordController::updateLookupSavedState(bool record)
{
    const auto &query = dictionaryVisit.query;
    const auto &result = dictionaryVisit.result;
    const auto epoch = ++savedLookupEpoch;
    const bool found = result.received && result.error.isEmpty()
            && !DictionaryPanel::formatDefinition(result.html).trimmed().isEmpty();
    if (!savedWords || query.simplified().isEmpty() || wordsBook().isEmpty()
        || !features::enabled(preferences, features::Words)) {
        dictionaryPanel->setSaved(false, false);
        return;
    }
    SavedWord word;
    word.book = wordsBook();
    word.word = query;
    word.identity = book.identity();
    word.fingerprint = QString::fromLatin1(book.fingerprint());
    word.sourceKey = wordsSource();
    word.title = book.session()->title();
    word.author = book.session()->author();
    word.chapter = book.session()->chapterTitle();
    if (dictionaryHistory.isEmpty()) {
        word.context = lookupContext;
        word.position = lookupPosition;
    }
    // A word without an entry, such as a name from the book, is saved
    // without a definition, and only by hand.
    word.dictionary = found ? result.dictionary : QString();
    word.definition = found ? result.html : QString();
    word.created = word.lookedUp = QDateTime::currentMSecsSinceEpoch();
    lookupSnapshot = word;
    if (!record || !found || !preferences.value("save_looked_up_words").toBool(true)) {
        // The sheet shows whether an earlier lookup saved the word.
        dictionaryPanel->setSaved(false, true);
        QPointer<DictionaryWordController> guard(this);
        savedWords->contains(wordsBook(), query, [guard, epoch](bool saved) {
            if (guard && guard->savedLookupEpoch == epoch && guard->dictionaryPanel.built()
                && !guard->dictionaryPanel->isHidden())
                guard->dictionaryPanel->setSaved(saved, true);
        });
        return;
    }
    savedWords->record(word);
    dictionaryPanel->setSaved(true, true);
}

void DictionaryWordController::showWords()
{
    if (!savedWords)
        return;
    hideAnnotationPopover();
    const auto style = wordStyle();
    wordList->setExcerptFont(style.bookFace);
    wordList->setGlossFont(style.dictionaryFace.isEmpty() ? style.bookFace : style.dictionaryFace);
    wordList->showLoading();
    bookmarkList->showWords();
    reloadWords();
}

void DictionaryWordController::showAllWords()
{
    if (!savedWords)
        return;
    allWords->setGeometry(bookmarkList->rect());
    const auto style = wordStyle();
    allWords->setExcerptFont(style.bookFace);
    allWords->setGlossFont(style.dictionaryFace.isEmpty() ? style.bookFace : style.dictionaryFace);
    allWords->showLoading();
    allWords->show();
    allWords->raise();
    reloadWords();
}

// Lists are read when they open and after each change, on the writer thread.
void DictionaryWordController::reloadWords()
{
    if (!savedWords)
        return;
    QPointer<DictionaryWordController> guard(this);
    const auto request = ++listRequest;
    if (bookmarkList && bookmarkList->isVisible() && bookmarkList->wordsShown())
        savedWords->load(
                wordsBook(),
                [guard, request](bool ok, QVector<SavedWord> words) {
                    if (!guard || !ok || guard->listRequest != request || !guard->wordList)
                        return;
                    QStringList positions;
                    for (const auto &word : words)
                        positions.append(word.position);
                    guard->wordList->setWords(std::move(words), guard->savedWords.get());
                    // Pages follow the current layout, as bookmark pages do.
                    guard->book.session()->bookmarkPageLabels(
                            positions, [guard, request, positions](BookmarkLocations locations) {
                                const auto &found = locations.bookPages;
                                if (!guard || guard->listRequest != request || !guard->wordList
                                    || found.size() != positions.size())
                                    return;
                                QHash<QString, int> pages;
                                QHash<QString, QString> labels;
                                for (int i = 0; i < positions.size(); ++i) {
                                    pages.insert(positions[i], found[i]);
                                    if (guard->wordList->useScreens)
                                        labels.insert(positions[i],
                                                      locations.printedPages.value(i));
                                }
                                guard->wordList->setPages(std::move(pages), std::move(labels));
                            });
                },
                SavedWords::Fields::List);
    if (allWords && allWords->isVisible())
        savedWords->load(
                {},
                [guard, request](bool ok, QVector<SavedWord> words) {
                    if (guard && ok && guard->listRequest == request && guard->allWords)
                        guard->allWords->setWords(std::move(words), guard->savedWords.get());
                },
                SavedWords::Fields::List);
}

void DictionaryWordController::openWord(WordList &source, const SavedWord &word)
{
    const auto request = source.selectionId();
    const auto style = wordStyle();
    wordPage->setFonts(style.bookFace, style.dictionaryFace, style.dictionarySize, style.alignment);
    wordPage->setGeometry(bookmarkList->rect());
    if (word.book != wordsBook()) {
        wordPage->open(word, {}, strings::get("words.open_book_first"));
        return;
    }
    QPointer<DictionaryWordController> guard(this);
    book.session()->bookmarkPageLabels(
            { word.position },
            [guard, list = QPointer<WordList>(&source), request,
             word](BookmarkLocations locations) {
                if (!guard || !list || !list->isVisible() || list->selectionId() != request
                    || !guard->wordPage || !guard->wordList)
                    return;
                const int page = locations.bookPages.value(0, -1);
                const bool useScreens = guard->wordList->useScreens;
                const auto printed = useScreens ? locations.printedPages.value(0) : QString();
                const auto action =
                        strings::get(useScreens && printed.isEmpty() ? "words.go_to_screen"
                                                                     : "words.go_to_page");
                guard->wordPage->open(
                        word, page >= 0 ? action.arg(locationPageLabel(page, printed)) : QString(),
                        page >= 0 ? QString() : strings::get("words.passage_missing"));
            });
}
} // namespace kobalt::reader

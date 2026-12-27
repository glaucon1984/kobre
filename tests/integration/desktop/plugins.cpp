#include "suite.h"

#include "fixture.h"

#include "app/reader/dictionaries/dictionary_panel.h"
#include "ui/controls/paged_text.h"

#include <QDynamicPropertyChangeEvent>

using namespace desktop_tests;

namespace {
// Points the reader at one fixture plugin folder under tests/fixtures/plugins/reader.
// `answerWait` is the time a lookup waits for a card when plugin answers open first.
std::function<void(ReaderHostServices &)> pluginServices(const QString &folder, int answerWait = -1)
{
    return [folder, answerWait](ReaderHostServices &services) {
        services.integrations.pluginDirectory = nullptr;
        if (!folder.isEmpty())
            services.integrations.pluginDirectory =
                    [path = QStringLiteral(KOBALT_TEST_PLUGIN_FIXTURES) + '/' + folder] {
                        return path;
                    };
        if (answerWait >= 0)
            services.integrations.pluginAnswerWaitMs = answerWait;
    };
}

void openPluginBook(Fixture &fixture)
{
    QVERIFY(fixture.prepared);
    QSignalSpy opened(&fixture.window, &desktop::Window::bookOpened);
    fixture.window.openBook(book);
    QTRY_COMPARE_WITH_TIMEOUT(opened.count(), 1, 10000);
    QTRY_VERIFY(!fixture.state().value("busy").toBool());
    openPrologueBody(fixture);
}

// The text of the word under `point`, as the reader resolves a long press.
QString wordText(Fixture &fixture, QPoint point)
{
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    const auto body = point - QPoint(0, page ? page->topHeight() : 0);
    return fixture.coordinateQuery(book, QString(), [body](EngineDocument &coordinates) {
        return coordinates.wordAt(body).text;
    });
}

// The card from tests/fixtures/plugins/reader/card.
const QString pluginCardName = QStringLiteral("Card fixture");
const QString pluginCardTitle = QStringLiteral("Maren Holt");
const QString pluginCardFooter = QStringLiteral("X-Ray fixture: known up to this page");

bool pluginCardShown(Fixture &fixture)
{
    auto *headword = qobject_cast<QLabel *>(fixture.widget("dictionaryWord"));
    return fixture.visible("dictionary") && headword && headword->text() == pluginCardTitle;
}

// The normal dictionary sheet with its definition actions.
bool dictionaryShown(Fixture &fixture)
{
    // A reading card keeps edit and search in its actions menu; a wide sheet shows their cells.
    return fixture.visible("dictionary") && fixture.visible("dictionarySelect")
            && (fixture.visible("dictionaryActions")
                || (fixture.visible("dictionaryEdit") && fixture.visible("dictionarySearch")));
}

bool pluginMarkerShown(Fixture &fixture)
{
    return fixture.visible("dictionary") && fixture.visible("dictionaryPluginMarker");
}

// The object name of the open chooser's row titled `name`, or empty.
QString pluginChoice(Fixture &fixture, const QString &name)
{
    auto *choices = fixture.widget("dictionaryChoices");
    if (!choices || !choices->isVisible())
        return {};
    for (auto *row : choices->findChildren<QPushButton *>())
        if (row->isVisible() && row->toolTip() == name && !row->objectName().isEmpty())
            return row->objectName();
    return {};
}

QString checkedChoice(Fixture &fixture)
{
    auto *choices = fixture.widget("dictionaryChoices");
    if (!choices)
        return {};
    for (auto *row : choices->findChildren<QPushButton *>())
        if (row->isVisible() && row->isChecked() && !row->objectName().isEmpty())
            return row->objectName();
    return {};
}

bool pluginChoiceHeading(Fixture &fixture)
{
    return fixture.visible("dictionaryPluginsHeading");
}

// Counts paint events of one widget.
class DefinitionPaints final : public QObject
{
public:
    explicit DefinitionPaints(QWidget *widget) : widget(widget)
    {
        widget->installEventFilter(this);
    }

    ~DefinitionPaints() override
    {
        if (widget)
            widget->removeEventFilter(this);
    }

    int count = 0;

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (object == widget && event->type() == QEvent::Paint)
            ++count;
        return false;
    }

private:
    QPointer<QWidget> widget;
};

int pluginReplies(Fixture &fixture)
{
    auto *reader = fixture.window.readerWindow();
    return reader ? reader->property("reader_plugin_replies").toInt() : 0;
}

// Runs `posted` once, synchronously, as soon as the reader has posted a lookup
// to its plugins. The reply is a queued main-thread call, so it cannot arrive first.
class PluginRequestWatch final : public QObject
{
public:
    PluginRequestWatch(QObject *reader, std::function<void()> posted)
        : reader(reader), posted(std::move(posted))
    {
        reader->installEventFilter(this);
    }

    ~PluginRequestWatch() override
    {
        if (reader)
            reader->removeEventFilter(this);
    }

    bool fired = false;

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (!fired && object == reader && event->type() == QEvent::DynamicPropertyChange
            && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName()
                    == "reader_plugin_requests") {
            fired = true;
            posted();
        }
        return false;
    }

private:
    QPointer<QObject> reader;
    std::function<void()> posted;
};

// An early review image of the reader, rendered as the gallery renders it.
bool saveReaderImage(Fixture &fixture, const QString &directory, const QString &name)
{
    if (directory.isEmpty())
        return true;
    QCoreApplication::processEvents();
    auto *surface = fixture.window.readerWindow();
    if (!surface || !QDir().mkpath(directory))
        return false;
    QImage pixels(surface->size(), QImage::Format_ARGB32_Premultiplied);
    pixels.fill(Qt::transparent);
    surface->render(&pixels);
    pixels.setDotsPerMeterX(qRound(300 / 0.0254));
    pixels.setDotsPerMeterY(qRound(300 / 0.0254));
    return pixels.save(QDir(directory).filePath(name + ".png"));
}

// Points the reader at a plugin folder and a plugin data folder by path.
std::function<void(ReaderHostServices &)> pluginFolders(const QString &plugins, const QString &data)
{
    return [plugins, data](ReaderHostServices &services) {
        services.integrations.pluginDirectory = [plugins] { return plugins; };
        services.integrations.pluginDataDirectory = [data] { return data; };
        services.integrations.pluginFolderLabel = QStringLiteral("the test plugin folder");
    };
}

const QString pluginStatusFixtures =
        QStringLiteral(KOBALT_TEST_PLUGIN_FIXTURES "/../host/statuses");

// Opens Settings > System with the Plugins section in view.
bool openPluginSettings(Fixture &fixture, const char *row = "settingsSystemPluginsHeading")
{
    return fixture.press("readingPage") && fixture.press("readingMenuSettings")
            && fixture.press("settingsSystem") && revealSettingsOption(fixture, row);
}

QString pluginRowStatus(Fixture &fixture, const char *row)
{
    auto *button = fixture.widget(row);
    return button ? button->accessibleDescription() : QString();
}

// Turns on Settings > System > Plugins > Plugin answers first and returns to the page.
void choosePluginAnswersFirst(Fixture &fixture)
{
    QVERIFY(openPluginSettings(fixture, "settingsPluginAnswersFirst"));
    auto *first = qobject_cast<QCheckBox *>(fixture.widget("settingsPluginAnswersFirst"));
    QVERIFY(first && !first->isChecked());
    QVERIFY(fixture.press("settingsPluginAnswersFirst"));
    QVERIFY(first->isChecked());
    QVERIFY(fixture.press("settingsClose"));
    QTRY_COMPARE(storage::readJson(fixture.paths.preferences()).value("plugins_answer_first"),
                 QJsonValue(true));
}

void reopenPluginBook(Fixture &fixture)
{
    QSignalSpy opened(&fixture.window, &desktop::Window::bookOpened);
    fixture.window.readerWindow()->close();
    QTRY_VERIFY(!fixture.window.readerWindow());
    fixture.window.openBook(book);
    QTRY_COMPARE_WITH_TIMEOUT(opened.count(), 1, 10000);
    QTRY_VERIFY(!fixture.state().value("busy").toBool());
    openPrologueBody(fixture);
}

} // namespace

// Checks that the definition opens before any plugin answers, and the answer becomes a choice.
void DesktopTests::pluginDefinitionOpensFirst()
{
    Fixture fixture(false, false, false, true, false, false, pluginServices("card"));
    openPluginBook(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    auto *reader = fixture.window.readerWindow();
    bool openFirst = false;
    PluginRequestWatch watch(reader, [&] {
        openFirst = dictionaryShown(fixture) && !pluginMarkerShown(fixture)
                && pluginReplies(fixture) == 0;
    });
    QVERIFY(fixture.selectWord(page, fixture.wordPoint()));
    QTRY_VERIFY(watch.fired);
    QVERIFY(openFirst);
    QTRY_VERIFY(pluginMarkerShown(fixture));
    QVERIFY(dictionaryShown(fixture));
    QVERIFY(fixture.press("dictionarySelect"));
    QTRY_VERIFY(!pluginChoice(fixture, pluginCardName).isEmpty());
    QVERIFY(pluginChoiceHeading(fixture));
}

// Checks that choosing the plugin shows its card, and choosing the dictionary shows the definition again.
void DesktopTests::pluginChoiceShowsCard()
{
    const auto capture = qEnvironmentVariable("KOBALT_PLUGIN_CAPTURE");
    Fixture fixture(false, false, false, true, false, false, pluginServices("card"));
    if (!capture.isEmpty())
        selectPreview(fixture, 1);
    openPluginBook(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    const auto position = fixture.state().value("position");
    const auto point = fixture.wordPoint();
    const auto word = wordText(fixture, point);
    QVERIFY(fixture.selectWord(page, point));
    QTRY_VERIFY(pluginMarkerShown(fixture));
    auto *headword = qobject_cast<QLabel *>(fixture.widget("dictionaryWord"));
    auto *definition = dynamic_cast<ui::PagedText *>(fixture.widget("dictionaryDefinition"));
    QVERIFY(headword && definition);
    QCOMPARE(headword->text(), word);
    const auto definitionHtml = definition->html();
    const auto dictionaryChoice = fixture.state().value("dictionary");
    QVERIFY(saveReaderImage(fixture, capture, "plugin-marker"));
    QVERIFY(fixture.press("dictionarySelect"));
    const auto card = pluginChoice(fixture, pluginCardName);
    QTRY_VERIFY(!card.isEmpty());
    const auto checked = checkedChoice(fixture);
    QVERIFY(!checked.isEmpty());
    QVERIFY(saveReaderImage(fixture, capture, "plugin-choices"));
    QVERIFY(fixture.press(qPrintable(card)));
    QTRY_VERIFY(pluginCardShown(fixture));
    QVERIFY(definition->html().contains("Harbourmaster of Saltmarsh."));
    QVERIFY(definition->html().contains(pluginCardFooter.toHtmlEscaped()));
    QVERIFY(fixture.visible("dictionarySelect"));
    QVERIFY(!fixture.visible("dictionaryEdit"));
    QVERIFY(!fixture.visible("dictionarySearch"));
    QVERIFY(!fixture.visible("dictionaryActions"));
    QVERIFY(!fixture.visible("dictionaryEditWord"));
    QVERIFY(saveReaderImage(fixture, capture, "plugin-card"));
    QVERIFY(fixture.press("dictionarySelect"));
    QTRY_VERIFY(!pluginChoice(fixture, pluginCardName).isEmpty());
    QCOMPARE(checkedChoice(fixture), pluginChoice(fixture, pluginCardName));
    QVERIFY(fixture.press(qPrintable(checked)));
    QTRY_VERIFY(dictionaryShown(fixture));
    QCOMPARE(headword->text(), word);
    QCOMPARE(definition->html(), definitionHtml);
    QVERIFY(pluginMarkerShown(fixture));
    QCOMPARE(fixture.state().value("dictionary"), dictionaryChoice);
    QCOMPARE(fixture.state().value("position"), position);
}

// Checks that choosing the shown definition again, when it has no dictionary id, keeps it.
void DesktopTests::pluginDefinitionEntryKeepsDefinition()
{
    Fixture fixture(false, false, false, true, false, false, pluginServices("card"));
    openPluginBook(fixture);
    auto *panel = dynamic_cast<DictionaryPanel *>(fixture.widget("dictionary"));
    QVERIFY(panel);
    DictionaryResult result;
    result.word = "type";
    result.dictionary = "Saved definition";
    result.received = result.restored = true;
    result.html = "<p><b>type</b> A printed character.</p>";
    panel->open("type", result, { 100, 100, 50, 40 });
    QTRY_VERIFY(panel->isVisible());
    auto *definition = dynamic_cast<ui::PagedText *>(fixture.widget("dictionaryDefinition"));
    QVERIFY(definition);
    const auto html = definition->html();
    panel->addPluginCard({ "card", pluginCardName, "Card", "<p>Card</p>", {} });
    QVERIFY(fixture.press("dictionarySelect"));
    QTRY_VERIFY(fixture.visible("dictionaryChoices"));
    const auto current = checkedChoice(fixture);
    QVERIFY(!current.isEmpty());
    QVERIFY(fixture.press(qPrintable(current)));
    QTRY_VERIFY(!fixture.visible("dictionaryChoices"));
    QCOMPARE(definition->html(), html);

    // Beside the word, a card and the definition behind it each fit their own text.
    QWidget surface;
    surface.resize(ui::px(1072), ui::px(1448));
    surface.show();
    DictionaryPanel beside(&surface);
    beside.setCardMode(true, false);
    beside.setChoices({ { "first", "First" } });
    result = {};
    result.received = true;
    result.dictionaryId = "first";
    result.html = QStringLiteral("<p>A short definition.</p>").repeated(6);
    const QRect anchor(ui::px(100), ui::px(100), ui::px(60), ui::px(40));
    beside.open("word", result, anchor, false, 0, {}, surface.rect());
    const auto fitted = beside.geometry();
    auto *body = static_cast<ui::PagedText *>(beside.findChild<QWidget *>("dictionaryDefinition"));
    QCOMPARE(body->pages(), 1);
    beside.addPluginCard({ "card", pluginCardName, "Card", "<p>Card</p>", {} });
    QCOMPARE(beside.geometry(), fitted);
    const auto choose = [&](const QString &name) {
        beside.findChild<QPushButton *>("dictionarySelect")->click();
        auto *choices = beside.findChild<QWidget *>("dictionaryChoices");
        for (auto *row : choices->findChildren<QPushButton *>())
            if (row->isVisible() && row->toolTip() == name) {
                row->click();
                return true;
            }
        return false;
    };
    QVERIFY(choose(pluginCardName));
    QVERIFY(beside.geometry().height() < fitted.height());
    QCOMPARE(beside.geometry().topLeft(), fitted.topLeft());
    QCOMPARE(body->height(), body->contentHeight());
    QVERIFY(choose("First"));
    QCOMPARE(beside.geometry(), fitted);
}

// Checks that the next lookup opens on the definition after a card was chosen.
void DesktopTests::pluginChoiceNotRemembered()
{
    Fixture fixture(false, false, false, true, false, false, pluginServices("card"));
    openPluginBook(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    const auto point = fixture.wordPoint();
    QVERIFY(fixture.selectWord(page, point));
    QTRY_VERIFY(pluginMarkerShown(fixture));
    QVERIFY(fixture.press("dictionarySelect"));
    QTRY_VERIFY(!pluginChoice(fixture, pluginCardName).isEmpty());
    QVERIFY(fixture.press(qPrintable(pluginChoice(fixture, pluginCardName))));
    QTRY_VERIFY(pluginCardShown(fixture));
    QVERIFY(fixture.dismissDictionary());
    QTRY_VERIFY(!fixture.visible("dictionary"));
    QVERIFY(fixture.selectWord(page, point));
    QTRY_VERIFY(dictionaryShown(fixture));
    auto *headword = qobject_cast<QLabel *>(fixture.widget("dictionaryWord"));
    QCOMPARE(headword->text(), wordText(fixture, point));
    QTRY_VERIFY(pluginMarkerShown(fixture));
    QVERIFY(dictionaryShown(fixture));
}

// Checks that a slow plugin's card joins the open sheet without repainting the definition.
void DesktopTests::pluginLateCardAddsChoice()
{
    Fixture fixture(false, false, false, true, false, false, pluginServices("slow"));
    openPluginBook(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    auto *reader = fixture.window.readerWindow();
    std::unique_ptr<DefinitionPaints> paints;
    PluginRequestWatch watch(reader, [&] {
        paints = std::make_unique<DefinitionPaints>(fixture.widget("dictionaryDefinition"));
    });
    QVERIFY(fixture.selectWord(page, fixture.wordPoint()));
    QTRY_VERIFY(watch.fired);
    QVERIFY(dictionaryShown(fixture));
    QCoreApplication::processEvents();
    QVERIFY(!pluginMarkerShown(fixture));
    const int before = paints->count;
    QTRY_VERIFY_WITH_TIMEOUT(pluginMarkerShown(fixture), 10000);
    QCoreApplication::processEvents();
    QCOMPARE(paints->count, before);
    QVERIFY(fixture.widget("dictionarySelect")
                    ->isAncestorOf(fixture.widget("dictionaryPluginMarker")));
    QVERIFY(dictionaryShown(fixture));
    QVERIFY(fixture.press("dictionarySelect"));
    QTRY_VERIFY(!pluginChoice(fixture, QStringLiteral("slow")).isEmpty());
}

// Checks that a submitted edit asks the plugins again for the new word.
void DesktopTests::pluginEditAsksAgain()
{
    Fixture fixture(false, false, false, true, false, false, pluginServices("card"));
    openPluginBook(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    auto *reader = fixture.window.readerWindow();
    QVERIFY(fixture.selectWord(page, fixture.wordPoint()));
    QTRY_VERIFY(pluginMarkerShown(fixture));
    const int requests = reader->property("reader_plugin_requests").toInt();
    QVERIFY(fixture.editDictionary());
    auto *query = qobject_cast<QLineEdit *>(fixture.widget("dictionaryQuery"));
    QVERIFY(query);
    query->setText(QStringLiteral("harbour"));
    bool cleared = false;
    PluginRequestWatch watch(reader, [&] { cleared = !pluginMarkerShown(fixture); });
    QTest::keyClick(query, Qt::Key_Return);
    QTRY_VERIFY(watch.fired);
    QVERIFY(cleared);
    QCOMPARE(reader->property("reader_plugin_requests").toInt(), requests + 1);
    QTRY_VERIFY(pluginMarkerShown(fixture));
    auto *headword = qobject_cast<QLabel *>(fixture.widget("dictionaryWord"));
    QCOMPARE(headword->text(), QStringLiteral("harbour"));
}

// Checks that a plugin without a card leaves the sheet without a plugin choice.
void DesktopTests::pluginSilentOpensDictionary()
{
    Fixture fixture(false, false, false, true, false, false, pluginServices("silent"));
    openPluginBook(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    QVERIFY(fixture.selectWord(page, fixture.wordPoint()));
    QTRY_VERIFY(dictionaryShown(fixture));
    QTRY_COMPARE(pluginReplies(fixture), 1);
    QCoreApplication::processEvents();
    QVERIFY(!pluginMarkerShown(fixture));
}

// Checks that a failing plugin leaves the sheet without a plugin choice.
void DesktopTests::pluginErrorOpensDictionary()
{
    Fixture fixture(false, false, false, true, false, false, pluginServices("broken"));
    openPluginBook(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    QVERIFY(fixture.selectWord(page, fixture.wordPoint()));
    QTRY_VERIFY(dictionaryShown(fixture));
    QTRY_COMPARE(pluginReplies(fixture), 1);
    QCoreApplication::processEvents();
    QVERIFY(!pluginMarkerShown(fixture));
}

// Checks that a card arriving after a page tap dismissed the sheet shows nothing.
void DesktopTests::pluginReplyAfterPageTurnDropped()
{
    Fixture fixture(false, false, false, true, false, false, pluginServices("slow"));
    openPluginBook(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    auto *reader = fixture.window.readerWindow();
    const auto word = fixture.wordPoint();
    bool tapped = false;
    // The definition can be a card anywhere on the page, so tap a part it leaves free.
    PluginRequestWatch watch(reader, [&] {
        QCOMPARE(pluginReplies(fixture), 0);
        tapped = fixture.dismissDictionary();
    });
    QVERIFY(fixture.selectWord(page, word));
    QTRY_VERIFY(watch.fired);
    QVERIFY(tapped);
    QTRY_VERIFY_WITH_TIMEOUT(pluginReplies(fixture) == 1, 10000);
    QCoreApplication::processEvents();
    QVERIFY(!fixture.visible("dictionary"));
    QVERIFY(!pluginMarkerShown(fixture));
    QVERIFY(fixture.turnPage(1));
    QVERIFY(!fixture.visible("dictionary"));
}

// Checks that a card arriving while the app is suspended is dropped.
void DesktopTests::pluginSuspendCancelsLookup()
{
    auto suspended = std::make_shared<bool>(false);
    Fixture fixture(
            false, false, false, true, false, false, [suspended](ReaderHostServices &services) {
                pluginServices("card")(services);
                services.lifecycle.suspended = [suspended, host = services.lifecycle.suspended] {
                    return *suspended || (host && host());
                };
            });
    openPluginBook(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    auto *reader = fixture.window.readerWindow();
    const auto word = fixture.wordPoint();
    PluginRequestWatch watch(reader, [suspended] { *suspended = true; });
    QVERIFY(fixture.selectWord(page, word));
    QTRY_VERIFY(watch.fired);
    QTRY_COMPARE(pluginReplies(fixture), 1);
    *suspended = false;
    QCoreApplication::processEvents();
    QVERIFY(!pluginMarkerShown(fixture));
    if (fixture.visible("dictionary"))
        QVERIFY(fixture.dismissDictionary());
    QTRY_VERIFY(!fixture.visible("dictionary"));
    QVERIFY(fixture.turnPage(1));
    QVERIFY(!fixture.visible("dictionary"));
}

void DesktopTests::pluginCardDismissal_data()
{
    QTest::addColumn<int>("action");
    const QStringList actions{ "left", "centre", "right", "close", "hide-reader" };
    for (int action = 0; action < actions.size(); ++action)
        QTest::newRow(qPrintable(actions[action])) << action;
}

// Checks that the dictionary sheet's dismissal actions also close a plugin card.
void DesktopTests::pluginCardDismissal()
{
    QFETCH(int, action);
    Fixture fixture(false, false, false, true, false, false, pluginServices("card"));
    openPluginBook(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    auto *reader = fixture.window.readerWindow();
    const auto word = fixture.wordPoint();
    const auto position = fixture.state().value("position");
    QVERIFY(fixture.selectWord(page, word));
    QTRY_VERIFY(pluginMarkerShown(fixture));
    QVERIFY(fixture.press("dictionarySelect"));
    QTRY_VERIFY(!pluginChoice(fixture, pluginCardName).isEmpty());
    QVERIFY(fixture.press(qPrintable(pluginChoice(fixture, pluginCardName))));
    QTRY_VERIFY(pluginCardShown(fixture));
    if (action == 4) {
        auto *dictionary = fixture.widget("dictionary");
        reader->hide();
        const bool dismissedWhileHidden = dictionary->isHidden();
        reader->show();
        QVERIFY(dismissedWhileHidden);
        QTRY_VERIFY(!fixture.visible("dictionary"));
        QCOMPARE(fixture.state().value("position"), position);
        return;
    }
    if (action == 3) {
        QVERIFY(fixture.dismissDictionary());
    } else {
        auto *dictionary = fixture.widget("dictionary");
        const int y = dictionary->y() > 0 ? dictionary->y() - ui::px(24)
                                          : dictionary->geometry().bottom() + ui::px(24);
        const auto point =
                page->mapFrom(reader, QPoint((1 + 4 * action) * reader->width() / 10, y));
        QVERIFY(!page->annotationContains(point - QPoint(0, page->topHeight())));
        QCOMPARE(reader->childAt(page->mapTo(reader, point)), page);
        QVERIFY(fixture.click(page, point));
    }
    QTRY_VERIFY(!fixture.visible("dictionary"));
    QTRY_VERIFY(!fixture.state().value("busy").toBool());
    QCOMPARE(fixture.state().value("position"), position);
    QVERIFY(!fixture.visible("readingMenuControlsTop"));
    QTRY_VERIFY(!page->annotationContains(word - QPoint(0, page->topHeight())));
}

// Checks that with plugin answers first the sheet opens on the card, the chooser leads
// to the definition of the selected word, and the choice applies without reopening the book.
void DesktopTests::pluginAnswerOpensFirst()
{
    Fixture fixture(false, false, false, true, false, false, pluginServices("card", 10000));
    openPluginBook(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    auto *reader = fixture.window.readerWindow();
    const auto point = fixture.wordPoint();
    const auto word = wordText(fixture, point);
    // Without the choice, the sheet opens on the definition.
    QVERIFY(fixture.selectWord(page, point));
    QTRY_VERIFY(pluginMarkerShown(fixture));
    QVERIFY(dictionaryShown(fixture));
    auto *headword = qobject_cast<QLabel *>(fixture.widget("dictionaryWord"));
    auto *definition = dynamic_cast<ui::PagedText *>(fixture.widget("dictionaryDefinition"));
    QVERIFY(headword && definition);
    const auto definitionHtml = definition->html();
    QVERIFY(fixture.press("dictionarySelect"));
    QTRY_VERIFY(!pluginChoice(fixture, pluginCardName).isEmpty());
    const auto dictionaryRow = checkedChoice(fixture);
    QVERIFY(!dictionaryRow.isEmpty());
    QVERIFY(fixture.press("dictionarySelect"));
    QVERIFY(fixture.dismissDictionary());
    QTRY_VERIFY(!fixture.visible("dictionary"));
    choosePluginAnswersFirst(fixture);
    // The sheet stays closed while the plugins are asked, then opens on the card.
    bool closedWhileAsked = false;
    PluginRequestWatch watch(reader, [&] { closedWhileAsked = !fixture.visible("dictionary"); });
    QVERIFY(fixture.selectWord(page, point));
    QTRY_VERIFY(watch.fired);
    QVERIFY(closedWhileAsked);
    QTRY_VERIFY(pluginCardShown(fixture));
    QVERIFY(definition->html().contains("Harbourmaster of Saltmarsh."));
    QVERIFY(definition->html().contains(pluginCardFooter.toHtmlEscaped()));
    QVERIFY(pluginMarkerShown(fixture));
    QVERIFY(!fixture.visible("dictionaryEdit"));
    QVERIFY(!fixture.visible("dictionarySearch"));
    QVERIFY(!fixture.visible("dictionaryActions"));
    QVERIFY(!fixture.visible("dictionaryEditWord"));
    QVERIFY(fixture.press("dictionarySelect"));
    QTRY_VERIFY(!pluginChoice(fixture, pluginCardName).isEmpty());
    QCOMPARE(checkedChoice(fixture), pluginChoice(fixture, pluginCardName));
    QVERIFY(fixture.press(qPrintable(dictionaryRow)));
    QTRY_VERIFY(dictionaryShown(fixture));
    QCOMPARE(headword->text(), word);
    QCOMPARE(definition->html(), definitionHtml);
    QVERIFY(pluginMarkerShown(fixture));
    QVERIFY(fixture.dismissDictionary());
    QTRY_VERIFY(!fixture.visible("dictionary"));
    QVERIFY(fixture.turnPage(1));
}

void DesktopTests::pluginAnswerFirstFallsBack_data()
{
    QTest::addColumn<QString>("folder");
    QTest::newRow("silent") << QStringLiteral("silent");
    QTest::newRow("broken") << QStringLiteral("broken");
}

// Checks that with plugin answers first a word no plugin answers opens on its definition.
void DesktopTests::pluginAnswerFirstFallsBack()
{
    QFETCH(QString, folder);
    Fixture fixture(false, false, false, true, false, false, pluginServices(folder, 10000));
    openPluginBook(fixture);
    choosePluginAnswersFirst(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    const auto point = fixture.wordPoint();
    QVERIFY(fixture.selectWord(page, point));
    QTRY_VERIFY(dictionaryShown(fixture));
    auto *headword = qobject_cast<QLabel *>(fixture.widget("dictionaryWord"));
    QVERIFY(headword);
    QCOMPARE(headword->text(), wordText(fixture, point));
    QCoreApplication::processEvents();
    QVERIFY(!pluginMarkerShown(fixture));
    QVERIFY(fixture.dismissDictionary());
    QTRY_VERIFY(!fixture.visible("dictionary"));
    QVERIFY(fixture.turnPage(1));
}

// Checks that with plugin answers first the definition opens when the plugin misses its
// time, and its late card joins the sheet as a choice.
void DesktopTests::pluginAnswerFirstTimeLimit()
{
    Fixture fixture(false, false, false, true, false, false, pluginServices("slow", 1));
    openPluginBook(fixture);
    choosePluginAnswersFirst(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    const auto point = fixture.wordPoint();
    const auto word = wordText(fixture, point);
    QVERIFY(fixture.selectWord(page, point));
    QTRY_VERIFY(dictionaryShown(fixture));
    auto *headword = qobject_cast<QLabel *>(fixture.widget("dictionaryWord"));
    QVERIFY(headword);
    QCOMPARE(headword->text(), word);
    QTRY_VERIFY_WITH_TIMEOUT(pluginMarkerShown(fixture), 10000);
    QVERIFY(dictionaryShown(fixture));
    QCOMPARE(headword->text(), word);
    QVERIFY(fixture.press("dictionarySelect"));
    QTRY_VERIFY(!pluginChoice(fixture, QStringLiteral("slow")).isEmpty());
}

// Checks that a page tap while the sheet waits for a card ends the lookup, and the card
// that arrives afterwards shows nothing.
void DesktopTests::pluginAnswerFirstTapWhileWaiting()
{
    Fixture fixture(false, false, false, true, false, false, pluginServices("slow", 10000));
    openPluginBook(fixture);
    choosePluginAnswersFirst(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    auto *reader = fixture.window.readerWindow();
    const auto word = fixture.wordPoint();
    const QPoint tap(9 * page->width() / 10, page->height() / 2);
    QVERIFY(!page->annotationContains(tap - QPoint(0, page->topHeight())));
    const int replies = pluginReplies(fixture);
    bool tapped = false, closed = false;
    PluginRequestWatch watch(reader, [&] {
        closed = pluginReplies(fixture) == replies && !fixture.visible("dictionary");
        tapped = fixture.click(page, tap);
    });
    QVERIFY(fixture.selectWord(page, word));
    QTRY_VERIFY(watch.fired);
    QVERIFY(closed);
    QVERIFY(tapped);
    QTRY_VERIFY_WITH_TIMEOUT(pluginReplies(fixture) == replies + 1, 10000);
    QCoreApplication::processEvents();
    QVERIFY(!fixture.visible("dictionary"));
    // The lookup no longer holds page turns back.
    QTRY_VERIFY(!fixture.state().value("busy").toBool());
    QVERIFY(fixture.turnPage(1));
    QVERIFY(!fixture.visible("dictionary"));
}

// Checks that suspending the app while the sheet waits for a card ends the lookup
// instead of stranding it.
void DesktopTests::pluginAnswerFirstSuspended()
{
    auto suspended = std::make_shared<bool>(false);
    Fixture fixture(
            false, false, false, true, false, false, [suspended](ReaderHostServices &services) {
                pluginServices("card", 10000)(services);
                services.lifecycle.suspended = [suspended, host = services.lifecycle.suspended] {
                    return *suspended || (host && host());
                };
            });
    openPluginBook(fixture);
    choosePluginAnswersFirst(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    auto *reader = fixture.window.readerWindow();
    const auto word = fixture.wordPoint();
    const int replies = pluginReplies(fixture);
    PluginRequestWatch watch(reader, [suspended] { *suspended = true; });
    QVERIFY(fixture.selectWord(page, word));
    QTRY_VERIFY(watch.fired);
    QTRY_COMPARE(pluginReplies(fixture), replies + 1);
    *suspended = false;
    QCoreApplication::processEvents();
    QVERIFY(!fixture.visible("dictionary"));
    QVERIFY(!page->annotationContains(word - QPoint(0, page->topHeight())));
    QVERIFY(fixture.turnPage(1));
    QVERIFY(!fixture.visible("dictionary"));
}

// Checks that with plugin answers first a submitted edit opens on the new word's card,
// and its definition is for the new word.
void DesktopTests::pluginAnswerFirstEdit()
{
    Fixture fixture(false, false, false, true, false, false, pluginServices("card", 10000));
    openPluginBook(fixture);
    choosePluginAnswersFirst(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    auto *reader = fixture.window.readerWindow();
    QVERIFY(fixture.selectWord(page, fixture.wordPoint()));
    QTRY_VERIFY(pluginCardShown(fixture));
    // The card has no edit cell; the definition behind the chooser has.
    QVERIFY(fixture.press("dictionarySelect"));
    QTRY_VERIFY(!pluginChoice(fixture, pluginCardName).isEmpty());
    const auto cardRow = pluginChoice(fixture, pluginCardName);
    QString dictionaryRow;
    for (auto *row : fixture.widget("dictionaryChoices")->findChildren<QPushButton *>())
        if (row->isVisible() && !row->objectName().isEmpty() && row->objectName() != cardRow
            && (dictionaryRow.isEmpty() || row->objectName() < dictionaryRow))
            dictionaryRow = row->objectName();
    QVERIFY(!dictionaryRow.isEmpty());
    QVERIFY(fixture.press(qPrintable(dictionaryRow)));
    QTRY_VERIFY(dictionaryShown(fixture));
    const int requests = reader->property("reader_plugin_requests").toInt();
    QVERIFY(fixture.editDictionary());
    auto *query = qobject_cast<QLineEdit *>(fixture.widget("dictionaryQuery"));
    QVERIFY(query);
    query->setText(QStringLiteral("harbour"));
    QTest::keyClick(query, Qt::Key_Return);
    QTRY_VERIFY(pluginCardShown(fixture));
    QCOMPARE(reader->property("reader_plugin_requests").toInt(), requests + 1);
    QVERIFY(fixture.press("dictionarySelect"));
    QTRY_VERIFY(!pluginChoice(fixture, pluginCardName).isEmpty());
    QVERIFY(fixture.press(qPrintable(dictionaryRow)));
    QTRY_VERIFY(dictionaryShown(fixture));
    auto *headword = qobject_cast<QLabel *>(fixture.widget("dictionaryWord"));
    QCOMPARE(headword->text(), QStringLiteral("harbour"));
}

// Checks that without a plugin folder the dictionary opens without asking any plugin.
void DesktopTests::pluginNoDirectoryUnchanged()
{
    QVERIFY(!ReaderHostServices().integrations.pluginDirectory);
    Fixture fixture(false, false, false, true, false, false, pluginServices({}));
    openPluginBook(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    QVERIFY(fixture.selectWord(page, fixture.wordPoint()));
    QTRY_VERIFY(dictionaryShown(fixture));
    QCOMPARE(pluginReplies(fixture), 0);
    QVERIFY(!pluginMarkerShown(fixture));
}

// Checks that the Plugins section lists every plugin folder and saved data with its status.
void DesktopTests::pluginListShowsStatuses()
{
    QTemporaryDir data;
    QDir(data.path()).mkpath("ghost");
    Fixture fixture(false, false, false, true, false, false,
                    pluginFolders(pluginStatusFixtures, data.path()));
    if (!qEnvironmentVariable("KOBALT_PLUGIN_CAPTURE").isEmpty())
        selectPreview(fixture, 1);
    openPluginBook(fixture);
    QVERIFY(openPluginSettings(fixture, "settingsPlugin_ok"));
    auto *ok = dynamic_cast<ui::CaptionButton *>(fixture.widget("settingsPlugin_ok"));
    QVERIFY(ok);
    QCOMPARE(ok->text(), QStringLiteral("Okay"));
    QCOMPARE(pluginRowStatus(fixture, "settingsPlugin_ok"), QStringLiteral("Running"));
    QVERIFY(pluginRowStatus(fixture, "settingsPlugin_no_main").startsWith("Not loaded:"));
    QVERIFY(pluginRowStatus(fixture, "settingsPlugin_mismatch_dir")
                    .contains("folder name must match id"));
    QVERIFY(pluginRowStatus(fixture, "settingsPlugin_load_error").startsWith("Not loaded:"));
    QCOMPARE(pluginRowStatus(fixture, "settingsPlugin_ghost"),
             QStringLiteral("Not installed, has saved data"));
    auto *use = qobject_cast<QCheckBox *>(fixture.widget("settingsUsePlugins"));
    QVERIFY(use && use->isChecked());
    const auto capture = qEnvironmentVariable("KOBALT_PLUGIN_CAPTURE");
    if (capture.isEmpty())
        return;
    QVERIFY(saveReaderImage(fixture, capture, "plugins-rows"));
    QVERIFY(revealSettingsOption(fixture, "settingsUsePlugins"));
    QVERIFY(saveReaderImage(fixture, capture, "plugins-section"));
    QVERIFY(revealSettingsOption(fixture, "settingsPlugin_ok"));
    QVERIFY(fixture.press("settingsPlugin_ok"));
    QTRY_VERIFY(fixture.visible("settingsPluginDetails"));
    QVERIFY(saveReaderImage(fixture, capture, "plugin-details"));
    QVERIFY(fixture.press("settingsPluginDeleteData"));
    QTRY_VERIFY(fixture.visible("settingsPluginDataConfirmation"));
    QVERIFY(saveReaderImage(fixture, capture, "plugin-delete"));
}

// Checks that turning one plugin off is saved and applies when the next book opens.
void DesktopTests::pluginSwitchAppliesNextBook()
{
    QTemporaryDir data;
    Fixture fixture(false, false, false, true, false, false,
                    pluginFolders(pluginStatusFixtures, data.path()));
    openPluginBook(fixture);
    QVERIFY(openPluginSettings(fixture, "settingsPlugin_ok"));
    QVERIFY(fixture.press("settingsPlugin_ok"));
    QTRY_VERIFY(fixture.visible("settingsPluginDetails"));
    // The folder is named as the reader knows it, not by its path on this computer.
    auto *about = qobject_cast<QLabel *>(fixture.widget("settingsPluginDetailsDescription"));
    QVERIFY(about);
    QVERIFY2(about->text().contains("the test plugin folder/ok"), qPrintable(about->text()));
    QVERIFY(!about->text().contains(pluginStatusFixtures));
    auto *enabled = qobject_cast<QCheckBox *>(fixture.widget("settingsPluginEnabled"));
    QVERIFY(enabled && enabled->isChecked());
    QVERIFY(fixture.press("settingsPluginEnabled"));
    QVERIFY(!enabled->isChecked());
    QVERIFY(fixture.press("settingsPluginDone"));
    QTRY_VERIFY(!fixture.visible("settingsPluginDetails"));
    QCOMPARE(pluginRowStatus(fixture, "settingsPlugin_ok"),
             QStringLiteral("Changes apply when the next book opens"));
    QVERIFY(fixture.press("settingsClose"));
    QTRY_COMPARE(storage::readJson(fixture.paths.preferences()).value("plugins_disabled"),
                 QJsonValue(QJsonArray{ "ok" }));
    // The fixture's "off" plugin also answers, so its entry shows that plugins ran.
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    QVERIFY(fixture.selectWord(page, fixture.wordPoint()));
    QTRY_VERIFY(pluginMarkerShown(fixture));
    QVERIFY(fixture.press("dictionarySelect"));
    QTRY_VERIFY(!pluginChoice(fixture, QStringLiteral("off")).isEmpty());
    QVERIFY(!pluginChoice(fixture, QStringLiteral("Okay")).isEmpty());
    QVERIFY(fixture.press("dictionarySelect"));
    QVERIFY(fixture.dismissDictionary());
    reopenPluginBook(fixture);
    page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    QVERIFY(fixture.selectWord(page, fixture.wordPoint()));
    QTRY_VERIFY(pluginMarkerShown(fixture));
    QVERIFY(fixture.press("dictionarySelect"));
    QTRY_VERIFY(!pluginChoice(fixture, QStringLiteral("off")).isEmpty());
    QVERIFY(pluginChoice(fixture, QStringLiteral("Okay")).isEmpty());
    QVERIFY(fixture.press("dictionarySelect"));
    QVERIFY(fixture.dismissDictionary());
    QVERIFY(openPluginSettings(fixture, "settingsPlugin_ok"));
    QCOMPARE(pluginRowStatus(fixture, "settingsPlugin_ok"), QStringLiteral("Turned off"));
}

// Checks that Use plugins off loads no plugin but keeps the list and data deletion.
void DesktopTests::usePluginsOff()
{
    QTemporaryDir data;
    QDir(data.path()).mkpath("ok");
    Fixture fixture(false, false, false, true, false, false,
                    pluginFolders(pluginStatusFixtures, data.path()));
    openPluginBook(fixture);
    QVERIFY(openPluginSettings(fixture, "settingsUsePlugins"));
    QVERIFY(fixture.press("settingsUsePlugins"));
    QVERIFY(fixture.press("settingsClose"));
    QTRY_COMPARE(storage::readJson(fixture.paths.preferences()).value("plugins_enabled"),
                 QJsonValue(false));
    reopenPluginBook(fixture);
    auto *page = static_cast<ReadingPage *>(fixture.widget("readingPage"));
    QVERIFY(fixture.selectWord(page, fixture.wordPoint()));
    QTRY_VERIFY(dictionaryShown(fixture));
    QTest::qWait(50);
    QVERIFY(!pluginMarkerShown(fixture));
    QVERIFY(fixture.dismissDictionary());
    QVERIFY(openPluginSettings(fixture, "settingsPlugin_ok"));
    QCOMPARE(pluginRowStatus(fixture, "settingsPlugin_ok"), QStringLiteral("Turned off"));
    QVERIFY(fixture.press("settingsPlugin_ok"));
    QTRY_VERIFY(fixture.visible("settingsPluginDetails"));
    QVERIFY(fixture.press("settingsPluginDeleteData"));
    QTRY_VERIFY(fixture.visible("settingsPluginDataConfirmation"));
    QVERIFY(fixture.press("settingsConfirmDeletePluginData"));
    QTRY_VERIFY(!QDir(data.path() + "/ok").exists());
}

// Checks that deleting saved data asks first, and Cancel keeps it.
void DesktopTests::pluginDeleteData()
{
    QTemporaryDir data;
    QDir(data.path()).mkpath("ok");
    Fixture fixture(false, false, false, true, false, false,
                    pluginFolders(pluginStatusFixtures, data.path()));
    openPluginBook(fixture);
    QVERIFY(openPluginSettings(fixture, "settingsPlugin_ok"));
    QVERIFY(fixture.press("settingsPlugin_ok"));
    QTRY_VERIFY(fixture.visible("settingsPluginDetails"));
    QVERIFY(fixture.press("settingsPluginDeleteData"));
    QTRY_VERIFY(fixture.visible("settingsPluginDataConfirmation"));
    QVERIFY(fixture.press("settingsKeepPluginData"));
    QTRY_VERIFY(!fixture.visible("settingsPluginDataConfirmation"));
    QVERIFY(QDir(data.path() + "/ok").exists());
    QVERIFY(fixture.press("settingsPluginDeleteData"));
    QTRY_VERIFY(fixture.visible("settingsPluginDataConfirmation"));
    QVERIFY(fixture.press("settingsConfirmDeletePluginData"));
    QTRY_VERIFY(!QDir(data.path() + "/ok").exists());
}

// Checks that saved data without a plugin folder has a row that offers only deletion.
void DesktopTests::pluginDataOnlyRow()
{
    QTemporaryDir data;
    QDir(data.path()).mkpath("ghost");
    Fixture fixture(false, false, false, true, false, false,
                    pluginFolders(pluginStatusFixtures, data.path()));
    openPluginBook(fixture);
    QVERIFY(openPluginSettings(fixture, "settingsPlugin_ghost"));
    QVERIFY(fixture.press("settingsPlugin_ghost"));
    QTRY_VERIFY(fixture.visible("settingsPluginDetails"));
    QVERIFY(!fixture.visible("settingsPluginEnabled"));
    QVERIFY(fixture.visible("settingsPluginDeleteData"));
    QVERIFY(fixture.press("settingsPluginDeleteData"));
    QVERIFY(fixture.press("settingsConfirmDeletePluginData"));
    QTRY_VERIFY(!QDir(data.path() + "/ghost").exists());
    QTRY_VERIFY(!fixture.widget("settingsPlugin_ghost"));
}

// Checks that an empty plugin folder explains how to install a plugin.
void DesktopTests::pluginSectionEmpty()
{
    QTemporaryDir plugins, data;
    Fixture fixture(false, false, false, true, false, false,
                    pluginFolders(plugins.path(), data.path()));
    openPluginBook(fixture);
    QVERIFY(openPluginSettings(fixture, "settingsPluginsInstallHint"));
    auto *hint = qobject_cast<QLabel *>(fixture.widget("settingsPluginsInstallHint"));
    QVERIFY(hint && hint->text().contains("the test plugin folder"));
}

// Checks that a host without a plugin folder has no Plugins section.
void DesktopTests::pluginSectionHidden()
{
    Fixture fixture(false, false, false, true, false, false, pluginServices({}));
    openPluginBook(fixture);
    QVERIFY(fixture.press("readingPage"));
    QVERIFY(fixture.press("readingMenuSettings"));
    QVERIFY(fixture.press("settingsSystem"));
    QVERIFY(!fixture.widget("settingsSystemPluginsHeading"));
    QVERIFY(!fixture.widget("settingsUsePlugins"));
}

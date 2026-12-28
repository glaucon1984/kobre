#include "firmware_states.h"
#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QUrl>
#include <QUuid>
#include <QVariant>

namespace kobalt::pocketbook {
QHash<QString, FirmwareState> readFirmwareStates(const QString &database, const QString &profile,
                                                 bool *ok)
{
    QHash<QString, FirmwareState> states;
    if (ok)
        *ok = false;
    if (!QFileInfo(database).isFile())
        return states;
    // A connection of this call's own: the reader's bridge and the firmware keep theirs.
    const auto name = QStringLiteral("kobalt-shelf-") + QUuid::createUuid().toString();
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(
                QString::fromLatin1(QUrl::fromLocalFile(database).toEncoded() + "?mode=ro"));
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_URI;QSQLITE_BUSY_TIMEOUT=750"));
        if (db.open()) {
            QSqlQuery query(db);
            query.setForwardOnly(true);
            // One file of a book is enough to find it; a book the firmware lists twice (the
            // same file in two folders) gives each path the same state.
            if (query.prepare(QStringLiteral(
                        "SELECT d.name,f.filename,s.opentime,s.cpage,s.npage,s.completed "
                        "FROM books_settings s JOIN profiles p ON p.id=s.profileid "
                        "JOIN files f ON f.book_id=s.bookid "
                        "JOIN folders d ON d.id=f.folder_id AND d.storageid=f.storageid "
                        "WHERE p.name=? AND s.opentime>0"))) {
                query.addBindValue(profile);
                if (query.exec()) {
                    while (query.next()) {
                        const auto key =
                                QDir(query.value(0).toString()).filePath(query.value(1).toString());
                        if (key != QDir::cleanPath(key) || !QDir::isAbsolutePath(key))
                            continue;
                        FirmwareState state;
                        state.opened = query.value(2).toLongLong() * 1000;
                        const int pages = query.value(4).toInt();
                        // cpage counts from zero, and is null until a reader wrote it.
                        if (pages > 0 && !query.value(3).isNull())
                            state.percent = qBound(
                                    0, int((qint64(query.value(3).toInt()) + 1) * 100 / pages),
                                    100);
                        state.finished = query.value(5).toInt() != 0;
                        const auto known = states.constFind(key);
                        if (known == states.constEnd() || known->opened < state.opened)
                            states.insert(key, state);
                    }
                    if (ok)
                        *ok = true;
                }
            }
            query.finish();
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(name);
    return states;
}

bool takesFirmwareState(const library::Book &book, const FirmwareState &state)
{
    return !book.key.isEmpty() && !book.hidden && book.mark == library::Book::Mark::None
            && state.opened > book.opened;
}
} // namespace kobalt::pocketbook

#include "home_entry.h"
#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>

namespace kobalt::pocketbook::update {
namespace {
// A name the two files can hold as it is: one line, nothing JSON would escape.
bool plain(const QString &name)
{
    if (name.trimmed().isEmpty() || name.size() > 40)
        return false;
    for (const auto character : name)
        if (character.unicode() < 0x20 || character == QLatin1Char('"')
            || character == QLatin1Char('\\'))
            return false;
    return true;
}

bool rewrite(const QString &path, QByteArray (*named)(const QByteArray &, const QString &),
             const QString &name)
{
    QFile file(path);
    // Both files are a few kilobytes on the device.
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024)
        return false;
    const auto changed = named(file.readAll(), name);
    file.close();
    if (changed.isEmpty())
        return false;
    QSaveFile save(path);
    return save.open(QIODevice::WriteOnly) && save.write(changed) == changed.size()
            && save.commit();
}
} // namespace

QByteArray namedLanguageFile(const QByteArray &text, const QString &name)
{
    if (!plain(name))
        return {};
    const QByteArray key("@kobalt=");
    int start = 0;
    while (start < text.size()) {
        int end = text.indexOf('\n', start);
        if (end < 0)
            end = text.size();
        if (text.mid(start, key.size()) == key) {
            int stop = end;
            if (stop > start && text.at(stop - 1) == '\r')
                --stop;
            const auto wanted = key + name.toUtf8();
            if (text.mid(start, stop - start) == wanted)
                return {};
            return text.left(start) + wanted + text.mid(stop);
        }
        start = end + 1;
    }
    return {};
}

QByteArray namedHomeView(const QByteArray &json, const QString &name)
{
    if (!plain(name))
        return {};
    const auto text = QString::fromUtf8(json);
    // The block is flat: a path, the title and two icons.
    static const QRegularExpression title(QStringLiteral(
            R"rx(("U_kobalt"\s*:\s*\{[^{}]*?"title"\s*:\s*")((?:[^"\\]|\\.)*)("))rx"));
    const auto match = title.match(text);
    if (!match.hasMatch() || match.captured(2) == name)
        return {};
    return (text.left(match.capturedStart(2)) + name + text.mid(match.capturedEnd(2))).toUtf8();
}

bool nameHomeEntry(const QString &root, const QString &name)
{
    const bool language =
            rewrite(root + QStringLiteral("/system/language/en.txt"), namedLanguageFile, name);
    const bool view =
            rewrite(root + QStringLiteral("/system/config/desktop/view.json"), namedHomeView, name);
    return language || view;
}
} // namespace kobalt::pocketbook::update

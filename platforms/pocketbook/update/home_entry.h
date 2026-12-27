#pragma once
#include <QByteArray>
#include <QString>

// The firmware names the app on its home screen from two of its own files: the "@kobalt" line
// of system/language/en.txt and the title of the "U_kobalt" block of
// system/config/desktop/view.json. Only the USB installers wrote them. An update from inside
// the reader can bring another name (cmake/app-name.cmake), so the reader keeps both in step
// with the name it shows. An entry that an installer never made is left alone.
namespace kobalt::pocketbook::update {
// The file's text with the name put in, or empty when there is nothing to change: the entry is
// missing, already right, or the name cannot be written there.
QByteArray namedLanguageFile(const QByteArray &text, const QString &name);
QByteArray namedHomeView(const QByteArray &json, const QString &name);
// Brings both files under `root`, the storage's mount point, in step. True when one was written.
bool nameHomeEntry(const QString &root, const QString &name);
} // namespace kobalt::pocketbook::update

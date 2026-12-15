#pragma once
#include <QString>
#include <QList>
#include <QPixmap>
struct Game { QString title, path; QPixmap cover; };
// Pindai folder game; cover = <nama>.jpg/.png di samping file game.
QList<Game> scanLibrary(const QStringList& dirs);

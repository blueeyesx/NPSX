#include "library.h"
#include <QDir>
#include <QFileInfo>
#include <QPainter>
static QPixmap placeholder(const QString& t) {
    QPixmap p(256, 256); p.fill(QColor(30, 60, 90));
    QPainter g(&p); g.setPen(Qt::white); g.setFont(QFont("Nokia Sans S60", 18, QFont::Bold));
    g.drawText(QRect(10, 10, 236, 236), Qt::AlignCenter | Qt::TextWordWrap, t); return p;
}
QList<Game> scanLibrary(const QStringList& dirs) {
    QList<Game> out; QStringList f; f << "*.cue" << "*.iso" << "*.img" << "*.chd" << "*.pbp" << "*.bin";
    foreach (const QString& d, dirs) {
        QDir dir(d); if (!dir.exists()) continue;
        QStringList cues = dir.entryList(QStringList("*.cue"), QDir::Files);
        foreach (const QString& n, dir.entryList(f, QDir::Files, QDir::Name)) {
            QFileInfo fi(dir.filePath(n)); QString base = fi.completeBaseName();
            // lewati .bin yang sudah dirujuk .cue bernama sama
            if (fi.suffix().toLower() == "bin" && cues.contains(base + ".cue")) continue;
            Game g; g.title = base; g.path = fi.absoluteFilePath();
            QPixmap c; const char* ext[] = {".jpg", ".png", ".jpeg"};
            for (int i = 0; i < 3 && c.isNull(); i++) c.load(dir.filePath(base + ext[i]));
            g.cover = c.isNull() ? placeholder(base) : c.scaled(256, 256, Qt::KeepAspectRatio, Qt::FastTransformation);
            out << g;
        }
    }
    return out;
}

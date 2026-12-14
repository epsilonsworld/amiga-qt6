// EPM (epsilonsworld): QFileSystemWatcher engine for AmigaOS 4 using DOS notification
#ifndef QFILESYSTEMWATCHER_AMIGA_P_H
#define QFILESYSTEMWATCHER_AMIGA_P_H

#include "qfilesystemwatcher_p.h"

#include <QtCore/qhash.h>
#include <QtCore/qtimer.h>

struct MsgPort;
struct NotifyRequest;

QT_BEGIN_NAMESPACE

class QAmigaFileSystemWatcherEngine : public QFileSystemWatcherEngine
{
    Q_OBJECT
public:
    static QAmigaFileSystemWatcherEngine *create(QObject *parent);
    ~QAmigaFileSystemWatcherEngine();

    QStringList addPaths(const QStringList &paths, QStringList *files, QStringList *directories) override;
    QStringList removePaths(const QStringList &paths, QStringList *files, QStringList *directories) override;

private:
    QAmigaFileSystemWatcherEngine(QObject *parent, struct MsgPort *port);
    void poll();
    void stop(struct NotifyRequest *nr);

    struct Watch { struct NotifyRequest *nr; bool isDir; QByteArray amigaName; };
    struct MsgPort *m_port;
    QHash<QString, Watch> m_watches;   // Qt path -> request
    QTimer m_timer;
};

QT_END_NAMESPACE

#endif

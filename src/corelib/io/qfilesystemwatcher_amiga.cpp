// EPM (epsilonsworld): QFileSystemWatcher engine for AmigaOS 4 using DOS notification.
// The file system sends a message when a watched file or drawer changes; the message port is
// checked by a timer (4 times a second), so no extra thread or signal bit is needed.

#include "qfilesystemwatcher_amiga_p.h"

#include <QtCore/qfileinfo.h>

#include <proto/exec.h>
#include <proto/dos.h>
#include <dos/notify.h>

QT_BEGIN_NAMESPACE

static QByteArray toAmigaPath(const QString &qtPath)
{
    // Qt (with Unix paths on) uses "/Work/Photos"; AmigaDOS wants "Work:Photos"
    QString p = QFileInfo(qtPath).absoluteFilePath();
    if (p.startsWith(QLatin1Char('/'))) {
        const int slash = p.indexOf(QLatin1Char('/'), 1);
        p = slash < 0 ? QString(p.mid(1) + QLatin1Char(':'))
                      : QString(p.mid(1, slash - 1) + QLatin1Char(':') + p.mid(slash + 1));
    }
    return p.toLocal8Bit();
}

QAmigaFileSystemWatcherEngine *QAmigaFileSystemWatcherEngine::create(QObject *parent)
{
    struct MsgPort *port = (struct MsgPort *)IExec->AllocSysObjectTags(ASOT_PORT, TAG_END);
    if (!port)
        return nullptr;
    return new QAmigaFileSystemWatcherEngine(parent, port);
}

QAmigaFileSystemWatcherEngine::QAmigaFileSystemWatcherEngine(QObject *parent, struct MsgPort *port)
    : QFileSystemWatcherEngine(parent), m_port(port)
{
    m_timer.setInterval(250);
    connect(&m_timer, &QTimer::timeout, this, &QAmigaFileSystemWatcherEngine::poll);
}

QAmigaFileSystemWatcherEngine::~QAmigaFileSystemWatcherEngine()
{
    for (const Watch &w : std::as_const(m_watches))
        stop(w.nr);
    m_watches.clear();
    while (struct Message *m = IExec->GetMsg(m_port))
        IExec->ReplyMsg(m);
    IExec->FreeSysObject(ASOT_PORT, m_port);
}

void QAmigaFileSystemWatcherEngine::stop(struct NotifyRequest *nr)
{
    IDOS->EndNotify(nr);          // also takes back any messages still on the port for it
    IDOS->FreeDosObject(DOS_NOTIFYREQUEST, nr);
}

QStringList QAmigaFileSystemWatcherEngine::addPaths(const QStringList &paths, QStringList *files,
                                                    QStringList *directories)
{
    QStringList failed;
    for (const QString &path : paths) {
        if (m_watches.contains(path)) {
            continue;
        }
        const QFileInfo fi(path);
        if (!fi.exists()) {
            failed << path;
            continue;
        }
        Watch w;
        w.isDir = fi.isDir();
        w.amigaName = toAmigaPath(path);
        w.nr = (struct NotifyRequest *)IDOS->AllocDosObjectTags(DOS_NOTIFYREQUEST,
                    ADO_NotifyName, w.amigaName.constData(),
                    ADO_NotifyMethod, NRF_SEND_MESSAGE,
                    ADO_NotifyPort, m_port,
                    TAG_END);
        if (!w.nr || !IDOS->StartNotify(w.nr)) {
            if (w.nr)
                IDOS->FreeDosObject(DOS_NOTIFYREQUEST, w.nr);
            failed << path;
            continue;
        }
        m_watches.insert(path, w);
        (w.isDir ? directories : files)->append(path);
    }
    if (!m_watches.isEmpty() && !m_timer.isActive())
        m_timer.start();
    return failed;
}

QStringList QAmigaFileSystemWatcherEngine::removePaths(const QStringList &paths, QStringList *files,
                                                       QStringList *directories)
{
    QStringList unknown;
    for (const QString &path : paths) {
        auto it = m_watches.find(path);
        if (it == m_watches.end()) {
            unknown << path;
            continue;
        }
        stop(it->nr);
        (it->isDir ? directories : files)->removeAll(path);
        m_watches.erase(it);
    }
    if (m_watches.isEmpty())
        m_timer.stop();
    return unknown;
}

void QAmigaFileSystemWatcherEngine::poll()
{
    QList<struct NotifyRequest *> changed;
    while (struct NotifyMessage *msg = (struct NotifyMessage *)IExec->GetMsg(m_port)) {
        if (!changed.contains(msg->nm_NReq))
            changed << msg->nm_NReq;
        IExec->ReplyMsg((struct Message *)msg);
    }
    for (struct NotifyRequest *nr : std::as_const(changed)) {
        for (auto it = m_watches.cbegin(); it != m_watches.cend(); ++it) {
            if (it->nr != nr)
                continue;
            const QString path = it.key();
            const bool isDir = it->isDir;
            const bool removed = !QFileInfo::exists(path);
            if (isDir)
                emit directoryChanged(path, removed);
            else
                emit fileChanged(path, removed);
            break;   // signals may change m_watches: don't keep iterating
        }
    }
}

QT_END_NAMESPACE

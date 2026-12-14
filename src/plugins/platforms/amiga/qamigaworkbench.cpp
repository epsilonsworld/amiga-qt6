// EPM: Workbench integration for the Qt amiga platform plugin (see qamigaworkbench.h)

#include "qamigaworkbench.h"
#include "qamigawindow.h"

#include <QtCore/qfileinfo.h>
#include <QtCore/qfile.h>
#include <QtCore/qmimedata.h>
#include <QtCore/qpointer.h>
#include <QtGui/qdrag.h>
#include <QtGui/qguiapplication.h>
#include <QtGui/qwindow.h>
#include <qpa/qwindowsysteminterface.h>
#include <qpa/qplatformwindow.h>

#include <cstdio>
#include <cstdlib>

#define BOOL short
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <interfaces/wb.h>
#include <workbench/workbench.h>
#include <workbench/startup.h>

QT_BEGIN_NAMESPACE

static struct Library *s_wbBase = nullptr;
static struct WorkbenchIFace *s_IWB = nullptr;
static struct MsgPort *s_appPort = nullptr;
static bool s_triedOpen = false;
static QMimeData *s_dropData = nullptr;
static QList<void *> s_appWindows;

static bool epmDebug()
{
    static int d = -1;
    if (d < 0)
        d = getenv("EPM_DRAGDBG") ? 1 : 0;
    return d;
}

static bool openWorkbench()
{
    if (s_IWB)
        return true;
    if (s_triedOpen)
        return false;
    s_triedOpen = true;
    s_wbBase = IExec->OpenLibrary("workbench.library", 50);
    if (!s_wbBase)
        return false;
    s_IWB = (struct WorkbenchIFace *)IExec->GetInterface(s_wbBase, "main", 1, nullptr);
    if (!s_IWB) {
        IExec->CloseLibrary(s_wbBase);
        s_wbBase = nullptr;
        return false;
    }
    return true;
}

QString QAmigaWorkbench::amigaToQtPath(const QString &amigaPath)
{
    const int colon = amigaPath.indexOf(QLatin1Char(':'));
    if (colon < 0 || amigaPath.startsWith(QLatin1Char('/')))
        return amigaPath;
    QString rest = amigaPath.mid(colon + 1);
    while (rest.endsWith(QLatin1Char('/')))
        rest.chop(1);
    return QLatin1Char('/') + amigaPath.left(colon) + (rest.isEmpty() ? QString() : QLatin1Char('/') + rest);
}

QString QAmigaWorkbench::qtToAmigaPath(const QString &qtPath)
{
    if (!qtPath.startsWith(QLatin1Char('/')))
        return qtPath;
    const int slash = qtPath.indexOf(QLatin1Char('/'), 1);
    return slash < 0 ? qtPath.mid(1) + QLatin1Char(':')
                     : qtPath.mid(1, slash - 1) + QLatin1Char(':') + qtPath.mid(slash + 1);
}

struct MsgPort *QAmigaWorkbench::appPort()
{
    if (!s_appPort && openWorkbench())
        s_appPort = (struct MsgPort *)IExec->AllocSysObjectTags(ASOT_PORT, TAG_END);
    return s_appPort;
}

void *QAmigaWorkbench::addAppWindow(QAmigaWindow *qwin, struct Window *win)
{
    if (!win || !appPort())
        return nullptr;
    void *aw = s_IWB->AddAppWindowA(0, (ULONG)qwin, win, s_appPort, nullptr);
    if (aw)
        s_appWindows << aw;
    return aw;
}

void QAmigaWorkbench::removeAppWindow(void *appWindow)
{
    if (appWindow && s_IWB && s_appWindows.removeOne(appWindow))
        s_IWB->RemoveAppWindow((struct AppWindow *)appWindow);
}

struct PendingDrop {
    QPointer<QWindow> window;
    QPoint pos;
    QList<QUrl> urls;
};

void QAmigaWorkbench::processAppMessages(const QList<QAmigaWindow *> &windows)
{
    if (!s_appPort)
        return;

    // Collect first and reply to Workbench straight away; the drops are delivered afterwards,
    // because a program may open a dialog (a nested event loop) while handling one.
    QList<PendingDrop> drops;
    while (struct AppMessage *am = (struct AppMessage *)IExec->GetMsg(s_appPort)) {
        QAmigaWindow *target = nullptr;
        for (QAmigaWindow *w : windows) {
            if ((ULONG)w == am->am_UserData) {
                target = w;
                break;
            }
        }
        if (target && target->intuitionWindow() && am->am_Type == AMTYPE_APPWINDOW && am->am_NumArgs > 0) {
            PendingDrop d;
            d.window = target->window();
            struct Window *iw = target->intuitionWindow();
            d.pos = QPoint(am->am_MouseX - iw->BorderLeft, am->am_MouseY - iw->BorderTop);
            char buf[1024];
            for (LONG i = 0; i < am->am_NumArgs; i++) {
                struct WBArg *a = &am->am_ArgList[i];
                if (!a->wa_Lock || !IDOS->NameFromLock(a->wa_Lock, buf, sizeof(buf)))
                    continue;
                if (a->wa_Name && a->wa_Name[0])
                    IDOS->AddPart(buf, a->wa_Name, sizeof(buf));
                d.urls << QUrl::fromLocalFile(amigaToQtPath(QString::fromLatin1(buf)));
            }
            if (epmDebug()) {
                fprintf(stderr, "AppWindow drop: %d object(s) at %d,%d (raw %d,%d)\n", int(d.urls.size()),
                        d.pos.x(), d.pos.y(), am->am_MouseX, am->am_MouseY);
                for (const QUrl &u : d.urls)
                    fprintf(stderr, "  %s\n", u.toLocalFile().toLatin1().constData());
            }
            if (!d.urls.isEmpty())
                drops << d;
        }
        IExec->ReplyMsg((struct Message *)am);
    }

    for (const PendingDrop &d : drops) {
        if (!d.window)
            continue;
        delete s_dropData;
        s_dropData = new QMimeData;
        s_dropData->setUrls(d.urls);
        const Qt::DropActions actions = Qt::CopyAction | Qt::MoveAction;
        const QPlatformDragQtResponse r = QWindowSystemInterface::handleDrag(d.window, s_dropData, d.pos,
                                                                            actions, Qt::LeftButton, Qt::NoModifier);
        if (r.isAccepted()) {
            QWindowSystemInterface::handleDrop(d.window, s_dropData, d.pos, actions, Qt::LeftButton, Qt::NoModifier);
        } else {
            QWindowSystemInterface::handleDrag(d.window, nullptr, QPoint(), Qt::IgnoreAction, { }, { });
            if (epmDebug())
                fprintf(stderr, "AppWindow drop not accepted by the program\n");
        }
    }
}

void QAmigaWorkbench::cleanup()
{
    while (!s_appWindows.isEmpty())
        removeAppWindow(s_appWindows.first());
    if (s_appPort) {
        while (struct Message *m = IExec->GetMsg(s_appPort))
            IExec->ReplyMsg(m);
        IExec->FreeSysObject(ASOT_PORT, s_appPort);
        s_appPort = nullptr;
    }
    delete s_dropData;
    s_dropData = nullptr;
    if (s_IWB) {
        IExec->DropInterface((struct Interface *)s_IWB);
        s_IWB = nullptr;
    }
    if (s_wbBase) {
        IExec->CloseLibrary(s_wbBase);
        s_wbBase = nullptr;
    }
}

QString QAmigaWorkbench::drawerAt(const QPoint &screenPos)
{
    if (!openWorkbench())
        return QString();
    char drawer[1024] = "";
    char full[1024] = "";
    ULONG type = 0;
    const ULONG what = s_IWB->WhichWorkbenchObject(nullptr, screenPos.x(), screenPos.y(),
                                                   WBOBJA_Type, &type,
                                                   WBOBJA_DrawerPath, drawer, WBOBJA_DrawerPathSize, sizeof(drawer),
                                                   WBOBJA_FullPath, full, WBOBJA_FullPathSize, sizeof(full),
                                                   TAG_DONE);
    QString result;
    if (what == WBO_ICON && (type == WBDISK || type == WBDRAWER))
        result = QString::fromLatin1(full);          // onto a drawer or disk icon: into it
    else if (what == WBO_ICON || what == WBO_DRAWER)
        result = QString::fromLatin1(drawer);        // into the drawer window under the pointer
    return result;
}

int QAmigaWorkbench::copyFilesTo(const QList<QUrl> &urls, const QString &amigaDrawer)
{
    const QString destDir = amigaToQtPath(amigaDrawer);
    BPTR dirLock = IDOS->Lock(amigaDrawer.toLatin1().constData(), SHARED_LOCK);
    int copied = 0;
    for (const QUrl &u : urls) {
        if (!u.isLocalFile())
            continue;
        const QFileInfo src(u.toLocalFile());
        if (!src.isFile())
            continue;                               // folders are not copied
        if (src.absolutePath() == QFileInfo(destDir).absoluteFilePath())
            continue;                               // already there
        QString name = src.fileName();
        QString dest = destDir + QLatin1Char('/') + name;
        for (int n = 1; QFileInfo::exists(dest) && n < 1000; n++) {
            name = src.completeBaseName() + QStringLiteral("_copy_%1").arg(n)
                   + (src.suffix().isEmpty() ? QString() : QLatin1Char('.') + src.suffix());
            dest = destDir + QLatin1Char('/') + name;
        }
        const bool ok = QFile::copy(src.absoluteFilePath(), dest);
        if (epmDebug())
            fprintf(stderr, "copy %s -> %s : %s\n", src.absoluteFilePath().toLatin1().constData(),
                    dest.toLatin1().constData(), ok ? "ok" : "failed");
        if (ok) {
            copied++;
            if (dirLock && s_IWB)
                s_IWB->UpdateWorkbench(name.toLatin1().constData(), dirLock, UPDATEWB_ObjectAdded);
        }
    }
    if (dirLock)
        IDOS->UnLock(dirLock);
    return copied;
}

// ---------------------------------------------------------------------------------------------

QWindow *QAmigaWbDrag::qtWindowAt(const QPoint &pos)
{
    const QWindowList list = QGuiApplication::topLevelWindows();
    for (int i = list.count() - 1; i >= 0; --i) {
        QWindow *w = list.at(i);
        if (w->isVisible() && w->handle() && w->geometry().contains(pos)
            && !(w->flags() & Qt::WindowTransparentForInput))
            return w;
    }
    return nullptr;
}

void QAmigaWbDrag::startDrag()
{
    // Keep the picture beside the pointer, not under it, so the window under the pointer
    // (a Workbench drawer, for instance) is the one that is found.
    if (drag())
        drag()->setHotSpot(QPoint(-12, -12));
    m_wbTarget.clear();
    QSimpleDrag::startDrag();
}

void QAmigaWbDrag::move(const QPoint &globalPos, Qt::MouseButtons b, Qt::KeyboardModifiers mods)
{
    // Workbench only answers for the topmost window under the pointer, so a drawer found
    // here is really what the user sees there.
    const QString wb = QAmigaWorkbench::drawerAt(globalPos);
    if (wb.isEmpty()) {
        if (!m_wbTarget.isEmpty() && epmDebug())
            fprintf(stderr, "drag left Workbench drawer\n");
        m_wbTarget.clear();
        QSimpleDrag::move(globalPos, b, mods);
        return;
    }

    moveShapedPixmapWindow(globalPos);
    if (m_windowUnderCursor) {
        QWindowSystemInterface::handleDrag(m_windowUnderCursor, nullptr, QPoint(), Qt::IgnoreAction, { }, { });
        m_windowUnderCursor = nullptr;
    }
    if (wb != m_wbTarget && epmDebug())
        fprintf(stderr, "drag over Workbench drawer %s\n", wb.toLatin1().constData());
    m_wbTarget = wb;
    const bool anyFiles = drag() && drag()->mimeData() && drag()->mimeData()->hasUrls();
    setCanDrop(anyFiles);
    updateCursor(anyFiles ? Qt::CopyAction : Qt::IgnoreAction);
}

void QAmigaWbDrag::drop(const QPoint &globalPos, Qt::MouseButtons b, Qt::KeyboardModifiers mods)
{
    if (m_wbTarget.isEmpty() || qtWindowAt(globalPos) && QAmigaWorkbench::drawerAt(globalPos).isEmpty()) {
        m_wbTarget.clear();
        QSimpleDrag::drop(globalPos, b, mods);
        return;
    }
    QBasicDrag::drop(globalPos, b, mods);   // hides the picture, restores the pointer
    const QString target = m_wbTarget;
    m_wbTarget.clear();
    const int n = QAmigaWorkbench::copyFilesTo(drag()->mimeData()->urls(), target);
    if (epmDebug())
        fprintf(stderr, "dropped on Workbench drawer %s: %d file(s) copied\n", target.toLatin1().constData(), n);
    setExecutedDropAction(n > 0 ? Qt::CopyAction : Qt::IgnoreAction);
}

QT_END_NAMESPACE

// EPM: Workbench integration for the Qt amiga platform plugin
//  - AppWindows: icons dropped from Workbench into Qt windows become Qt drops (file urls)
//  - QAmigaWbDrag: Qt drags dropped on Workbench drawer windows or drawer/disk icons copy the files there
#ifndef QAMIGAWORKBENCH_H
#define QAMIGAWORKBENCH_H

#include <QtCore/qstring.h>
#include <QtCore/qlist.h>
#include <QtCore/qurl.h>
#include <QtGui/private/qsimpledrag_p.h>

struct Window;
struct MsgPort;

QT_BEGIN_NAMESPACE

class QAmigaWindow;

namespace QAmigaWorkbench {
    // "Work:Photos/a.jpg" <-> "/Work/Photos/a.jpg" (the Unix-style paths Qt and clib4 use)
    QString amigaToQtPath(const QString &amigaPath);
    QString qtToAmigaPath(const QString &qtPath);

    struct MsgPort *appPort();          // created on first use; nullptr without workbench.library
    void *addAppWindow(QAmigaWindow *qwin, struct Window *win);
    void removeAppWindow(void *appWindow);
    void processAppMessages(const QList<QAmigaWindow *> &windows);
    void cleanup();

    // Workbench drawer under a screen position: returns its AmigaDOS path, or empty
    QString drawerAt(const QPoint &screenPos);
    // Copies local files (not folders) into an AmigaDOS drawer; returns how many were copied
    int copyFilesTo(const QList<QUrl> &urls, const QString &amigaDrawer);
}

class QAmigaWbDrag : public QSimpleDrag
{
public:
    QAmigaWbDrag() = default;

protected:
    void startDrag() override;
    void move(const QPoint &globalPos, Qt::MouseButtons b, Qt::KeyboardModifiers mods) override;
    void drop(const QPoint &globalPos, Qt::MouseButtons b, Qt::KeyboardModifiers mods) override;

private:
    static QWindow *qtWindowAt(const QPoint &pos);
    QString m_wbTarget;
};

QT_END_NAMESPACE

#endif

/****************************************************************************
**
** Copyright (C) 2016 The Qt Company Ltd.
** Contact: https://www.qt.io/licensing/
**
** This file is part of the plugins of the Qt Toolkit.
**
** $QT_BEGIN_LICENSE:LGPL$
** Commercial License Usage
** Licensees holding valid commercial Qt licenses may use this file in
** accordance with the commercial license agreement provided with the
** Software or, alternatively, in accordance with the terms contained in
** a written agreement between you and The Qt Company. For licensing terms
** and conditions see https://www.qt.io/terms-conditions. For further
** information use the contact form at https://www.qt.io/contact-us.
**
** GNU Lesser General Public License Usage
** Alternatively, this file may be used under the terms of the GNU Lesser
** General Public License version 3 as published by the Free Software
** Foundation and appearing in the file LICENSE.LGPL3 included in the
** packaging of this file. Please review the following information to
** ensure the GNU Lesser General Public License version 3 requirements
** will be met: https://www.gnu.org/licenses/lgpl-3.0.html.
**
** GNU General Public License Usage
** Alternatively, this file may be used under the terms of the GNU
** General Public License version 2.0 or (at your option) the GNU General
** Public license version 3 or any later version approved by the KDE Free
** Qt Foundation. The licenses are as published by the Free Software
** Foundation and appearing in the file LICENSE.GPL2 and LICENSE.GPL3
** included in the packaging of this file. Please review the following
** information to ensure the GNU General Public License requirements will
** be met: https://www.gnu.org/licenses/gpl-2.0.html and
** https://www.gnu.org/licenses/gpl-3.0.html.
**
** $QT_END_LICENSE$
**
****************************************************************************/

#include "qamigacommon.h"
#include "qamigaintegration.h"
#include "qamigawindow.h"
#include "qamigaglcontext.h"

#include <QtGui/private/qpixmap_raster_p.h>
#include <QtGui/private/qguiapplication_p.h>

#include <qpa/qplatformcursor.h>
#include <qpa/qplatformwindow.h>

#include <proto/graphics.h>
#include <proto/intuition.h>

QT_BEGIN_NAMESPACE

QPlatformWindow *QAmigaScreen::windowContainingCursor = nullptr;


QList<QPlatformScreen *> QAmigaScreen::virtualSiblings() const
{
    return m_integration->screens();
}

class QAmigaCursor : public QPlatformCursor
{
public:
    QAmigaCursor() : m_pos(10, 10) {
        pos();
    }

    QPoint pos() const override { struct Screen *pubScreen = IIntuition->LockPubScreen(0);
                                    QPoint mousePos(pubScreen->MouseX, pubScreen->MouseY);
                                    IIntuition->UnlockPubScreen(0, pubScreen);
                                    return mousePos;   // EPM: was m_pos (always 10,10), so menus opened at QCursor::pos() went to the top-left corner
                                 }
                                    
    void setPos(const QPoint &pos) override
    {
        m_pos = pos;
        const QWindowList wl = QGuiApplication::topLevelWindows();
        QWindow *containing = nullptr;
        for (QWindow *w : wl) {
            if (w->type() != Qt::Desktop && w->isExposed() && w->geometry().contains(pos)) {
                containing = w;
                break;
            }
        }

        QPoint local = pos;
        if (containing)
            local -= containing->position();

        QWindow *previous = QAmigaScreen::windowContainingCursor ? QAmigaScreen::windowContainingCursor->window() : nullptr;

        if (containing != previous)
            QWindowSystemInterface::handleEnterLeaveEvent(containing, previous, local, pos);

        QWindowSystemInterface::handleMouseEvent(containing, local, pos, QGuiApplication::mouseButtons(), Qt::NoButton,
                                                 QEvent::MouseMove, QGuiApplication::keyboardModifiers(), Qt::MouseEventSynthesizedByQt);

        QAmigaScreen::windowContainingCursor = containing ? containing->handle() : nullptr;
    }
#ifndef QT_NO_CURSOR
    void changeCursor(QCursor *windowCursor, QWindow *window) override
    {
        // EPM: Qt's wait/busy shapes become the Intuition busy pointer, so a long copy or
        // load shows the program is working; any other shape is the normal pointer.
        if (!window || !window->handle())
            return;
        struct Window *iw = static_cast<QAmigaWindow *>(window->handle())->intuitionWindow();
        if (!iw)
            return;
        const Qt::CursorShape shape = windowCursor ? windowCursor->shape() : Qt::ArrowCursor;
        if (shape == Qt::WaitCursor || shape == Qt::BusyCursor)
            IIntuition->SetWindowPointer(iw, WA_BusyPointer, TRUE, TAG_DONE);
        else
            IIntuition->SetWindowPointer(iw, TAG_DONE);
    }
#endif
private:
    QPoint m_pos;
};

QAmigaScreen::QAmigaScreen(const QAmigaIntegration *integration)
    : m_geometry(0, 0, 1920, 1080)
    , m_cursor(new QAmigaCursor)
    , m_integration(integration)
{
    // EPM: use the real Workbench screen size instead of a fixed 1920x1080, so windows
    // are placed and sized inside the visible screen. The area below the screen title bar
    // is reported as the available geometry.
    if (struct Screen *scr = IIntuition->LockPubScreen(NULL)) {
        m_geometry = QRect(0, 0, scr->Width, scr->Height);
        const int bar = scr->BarHeight + 1;
        m_availableGeometry = QRect(0, bar, scr->Width, scr->Height - bar);
        IIntuition->UnlockPubScreen(NULL, scr);
    } else {
        m_availableGeometry = m_geometry;
    }

}

QPixmap QAmigaScreen::grabWindow(WId id, int x, int y, int width, int height) const
{
    QRect rect(x, y, width, height);

    QAmigaWindow *window = QAmigaWindow::windowForWinId(id);
    if (!window || window->window()->type() == Qt::Desktop) {
        const QWindowList wl = QGuiApplication::topLevelWindows();
        QWindow *containing = nullptr;
        for (QWindow *w : wl) {
            if (w->type() != Qt::Desktop && w->isExposed() && w->geometry().contains(rect)) {
                containing = w;
                break;
            }
        }

        if (!containing)
            return QPixmap();

        id = containing->winId();
        rect = rect.translated(-containing->geometry().topLeft());
    }

    QAmigaBackingStore *store = QAmigaBackingStore::backingStoreForWinId(id);
    if (store)
        return store->grabWindow(id, rect);
    return QPixmap();
}

QAmigaBackingStore::QAmigaBackingStore(QWindow *window)
    : QPlatformBackingStore(window)
{
}

QAmigaBackingStore::~QAmigaBackingStore()
{
    clearHash();
}

// EPM: a window with OpenGL widgets (RasterGLSurface) is composed through GL: the GL widgets
// are drawn first and the backing store is blended over them, with transparent holes where
// they show through. That needs an alpha channel. With the screen's RGB32 the holes came out
// opaque black, so the GL picture viewer stayed black.
static QImage::Format epmStoreFormat(QWindow *window)
{
    if (window && window->surfaceType() == QSurface::RasterGLSurface)
        return QImage::Format_ARGB32_Premultiplied;
    return QGuiApplication::primaryScreen()->handle()->format();
}

QPaintDevice *QAmigaBackingStore::paintDevice()
{
    const QImage::Format format = epmStoreFormat(window());
    if (!m_image.isNull() && m_image.format() != format) {   // the window became a GL window
        m_image = QImage(m_image.size(), format);
        m_image.fill(Qt::transparent);
    }
    return &m_image;
}

void QAmigaBackingStore::flush(QWindow *window, const QRegion &region, const QPoint &offset)
{
    Q_UNUSED(region);
    if (epm_gltrace_on())
        epm_gltrace("flush %dx%d image %dx%d format %d", window->width(), window->height(),
                    m_image.width(), m_image.height(), (int)m_image.format());

    if (m_image.size().isEmpty())
        return;

    QSize imageSize = m_image.size();

    QRegion clipped = QRect(0, 0, window->width(), window->height());
    clipped &= QRect(0, 0, imageSize.width(), imageSize.height()).translated(-offset);

    QRect bounds = clipped.boundingRect().translated(offset);

    if (bounds.isNull())
        return;

    WId id = window->winId();

    m_windowAreaHash[id] = bounds;
    m_backingStoreForWinIdHash[id] = this;


#ifdef __amigaos4__
    QAmigaWindow *amigaWindow = dynamic_cast<QAmigaWindow *>(window->handle());
    if(!amigaWindow) {
        qFatal("Not an Amiga window!\n");
        return;
    }

    struct Window *iWin = amigaWindow->intuitionWindow();
    IGraphics->WritePixelArray(m_image.bits(),
        0, 0,
        4*m_image.width(), PIXF_A8R8G8B8,
        iWin->RPort,
        iWin->BorderLeft, iWin->BorderTop,
        // m_image.width(), m_image.height());
        bounds.width(), bounds.height());
#endif
}

void QAmigaBackingStore::resize(const QSize &size, const QRegion &)
{
    const QImage::Format format = epmStoreFormat(window());
    if (m_image.size() != size || m_image.format() != format) {
        m_image = QImage(size, format);
        if (format == QImage::Format_ARGB32_Premultiplied)
            m_image.fill(Qt::transparent);
    }
    clearHash();
}

extern void qt_scrollRectInImage(QImage &img, const QRect &rect, const QPoint &offset);

bool QAmigaBackingStore::scroll(const QRegion &area, int dx, int dy)
{
    if (m_image.isNull())
        return false;

    for (const QRect &rect : area)
        qt_scrollRectInImage(m_image, rect, QPoint(dx, dy));

    return true;
}

QPixmap QAmigaBackingStore::grabWindow(WId window, const QRect &rect) const
{
    QRect area = m_windowAreaHash.value(window, QRect());
    if (area.isNull())
        return QPixmap();

    QRect adjusted = rect;
    if (adjusted.width() <= 0)
        adjusted.setWidth(area.width());
    if (adjusted.height() <= 0)
        adjusted.setHeight(area.height());

    adjusted = adjusted.translated(area.topLeft()) & area;

    if (adjusted.isEmpty())
        return QPixmap();

    return QPixmap::fromImage(m_image.copy(adjusted));
}

QAmigaBackingStore *QAmigaBackingStore::backingStoreForWinId(WId id)
{
    return m_backingStoreForWinIdHash.value(id, 0);
}

void QAmigaBackingStore::clearHash()
{
    for (auto it = m_windowAreaHash.cbegin(), end = m_windowAreaHash.cend(); it != end; ++it) {
        const auto it2 = qAsConst(m_backingStoreForWinIdHash).find(it.key());
        if (it2.value() == this)
            m_backingStoreForWinIdHash.erase(it2);
    }
    m_windowAreaHash.clear();
}

QHash<WId, QAmigaBackingStore *> QAmigaBackingStore::m_backingStoreForWinIdHash;

QAmigaPlatformNativeInterface::~QAmigaPlatformNativeInterface() = default;

QT_END_NAMESPACE

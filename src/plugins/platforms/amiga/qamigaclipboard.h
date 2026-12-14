// AmigaOS clipboard for Qt (epsilonsworld / EPM)
//  - text goes to and from the system clipboard (clipboard.device unit 0) as IFF FTXT/CHRS
//  - pictures go as IFF ILBM (written 24-bit; read: 1-8 planes with CMAP, EHB, HAM6/HAM8, 24/32-bit)
//  - copied files that are pictures are put on the clipboard as the picture; other files as
//    their AmigaDOS paths (text). The full Qt data (file lists etc.) stays inside the program.
#ifndef QAMIGACLIPBOARD_H
#define QAMIGACLIPBOARD_H

#include <qpa/qplatformclipboard.h>
#include <QtCore/qmimedata.h>
#include <QtCore/qbytearray.h>
#include <QtGui/qimage.h>

QT_BEGIN_NAMESPACE

class QAmigaClipboard : public QPlatformClipboard
{
public:
    QAmigaClipboard();
    ~QAmigaClipboard() override;

    QMimeData *mimeData(QClipboard::Mode mode = QClipboard::Clipboard) override;
    void setMimeData(QMimeData *data, QClipboard::Mode mode = QClipboard::Clipboard) override;
    bool supportsMode(QClipboard::Mode mode) const override { return mode == QClipboard::Clipboard; }
    bool ownsMode(QClipboard::Mode mode) const override;

    // What the system clipboard holds: text, a picture, or neither (returns false)
    struct SystemClip {
        QByteArray text;
        QImage image;
        QByteArray signature;   // to recognise what we wrote ourselves
        bool isImage = false;
    };
    // full=false only reads enough to make the signature (cheap check for large pictures)
    static bool readSystem(SystemClip *clip, bool full = true);
    static bool writeSystemText(const QByteArray &text);
    static bool writeSystemImage(const QImage &image, QByteArray *signature);

private:
    QMimeData *m_ownData = nullptr;     // what this program last copied
    QMimeData *m_systemData = nullptr;  // data read from the system clipboard
    QByteArray m_lastWritten;           // signature of what we put on the system clipboard
    QByteArray m_systemSignature;       // signature of m_systemData
};

QT_END_NAMESPACE

#endif

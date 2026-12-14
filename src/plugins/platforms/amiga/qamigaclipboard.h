// AmigaOS clipboard for Qt (epsilonsworld): text goes to and from the system clipboard
// (clipboard.device unit 0, IFF FTXT/CHRS); everything else (file lists, images) stays in Qt's
// own in-application clipboard.
#ifndef QAMIGACLIPBOARD_H
#define QAMIGACLIPBOARD_H

#include <qpa/qplatformclipboard.h>
#include <QtCore/qmimedata.h>
#include <QtCore/qbytearray.h>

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

private:
    bool readSystemText(QByteArray *text) const;
    bool writeSystemText(const QByteArray &text) const;

    QMimeData *m_ownData = nullptr;     // what this program last copied
    QMimeData *m_systemData = nullptr;  // text read from the system clipboard
    QByteArray m_lastWritten;           // text we put on the system clipboard
};

QT_END_NAMESPACE

#endif

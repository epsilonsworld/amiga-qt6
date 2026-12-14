// AmigaOS clipboard for Qt (epsilonsworld). See qamigaclipboard.h.
#include "qamigaclipboard.h"

#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>
#include <QtCore/qurl.h>

#include <proto/exec.h>
#include <proto/iffparse.h>
#include <libraries/iffparse.h>

QT_BEGIN_NAMESPACE

#define EPM_ID_FTXT MAKE_ID('F','T','X','T')
#define EPM_ID_CHRS MAKE_ID('C','H','R','S')

namespace {
// iffparse.library is opened for each clipboard access and closed again: copy and paste
// are rare, and this keeps the plugin free of global library state.
struct IffParse {
    struct Library *base = nullptr;
    struct IFFParseIFace *iface = nullptr;
    IffParse() {
        base = IExec->OpenLibrary("iffparse.library", 50);
        if (base)
            iface = (struct IFFParseIFace *)IExec->GetInterface(base, "main", 1, nullptr);
    }
    ~IffParse() {
        if (iface) IExec->DropInterface((struct Interface *)iface);
        if (base) IExec->CloseLibrary(base);
    }
};
}

QAmigaClipboard::QAmigaClipboard() = default;

QAmigaClipboard::~QAmigaClipboard()
{
    delete m_ownData;
    delete m_systemData;
}

bool QAmigaClipboard::readSystemText(QByteArray *text) const
{
    IffParse lib;
    if (!lib.iface)
        return false;
    struct IFFParseIFace *IIFFParse = lib.iface;
    struct IFFHandle *iff = IIFFParse->AllocIFF();
    if (!iff)
        return false;
    bool ok = false;
    struct ClipboardHandle *clip = IIFFParse->OpenClipboard(PRIMARY_CLIP);
    if (clip) {
        iff->iff_Stream = (ULONG)clip;
        IIFFParse->InitIFFasClip(iff);
        if (IIFFParse->OpenIFF(iff, IFFF_READ) == 0) {
            if (IIFFParse->StopChunk(iff, EPM_ID_FTXT, EPM_ID_CHRS) == 0) {
                // An FTXT may hold several CHRS chunks; join them.
                while (IIFFParse->ParseIFF(iff, IFFPARSE_SCAN) == 0) {
                    struct ContextNode *cn = IIFFParse->CurrentChunk(iff);
                    if (!cn || cn->cn_Size <= 0)
                        continue;
                    QByteArray chunk(int(cn->cn_Size), Qt::Uninitialized);
                    LONG got = IIFFParse->ReadChunkBytes(iff, chunk.data(), cn->cn_Size);
                    if (got > 0) {
                        chunk.truncate(int(got));
                        text->append(chunk);
                        ok = true;
                    }
                }
            }
            IIFFParse->CloseIFF(iff);
        }
        IIFFParse->CloseClipboard(clip);
    }
    IIFFParse->FreeIFF(iff);
    return ok;
}

bool QAmigaClipboard::writeSystemText(const QByteArray &text) const
{
    IffParse lib;
    if (!lib.iface)
        return false;
    struct IFFParseIFace *IIFFParse = lib.iface;
    struct IFFHandle *iff = IIFFParse->AllocIFF();
    if (!iff)
        return false;
    bool ok = false;
    struct ClipboardHandle *clip = IIFFParse->OpenClipboard(PRIMARY_CLIP);
    if (clip) {
        iff->iff_Stream = (ULONG)clip;
        IIFFParse->InitIFFasClip(iff);
        if (IIFFParse->OpenIFF(iff, IFFF_WRITE) == 0) {
            if (IIFFParse->PushChunk(iff, EPM_ID_FTXT, ID_FORM, IFFSIZE_UNKNOWN) == 0) {
                if (IIFFParse->PushChunk(iff, 0, EPM_ID_CHRS, IFFSIZE_UNKNOWN) == 0) {
                    ok = IIFFParse->WriteChunkBytes(iff, (APTR)text.constData(), text.size()) == text.size();
                    IIFFParse->PopChunk(iff);
                }
                IIFFParse->PopChunk(iff);
            }
            IIFFParse->CloseIFF(iff);
        }
        IIFFParse->CloseClipboard(clip);
    }
    IIFFParse->FreeIFF(iff);
    return ok;
}

QMimeData *QAmigaClipboard::mimeData(QClipboard::Mode mode)
{
    if (mode != QClipboard::Clipboard)
        return nullptr;

    QByteArray sys;
    const bool haveSys = readSystemText(&sys);

    // Our own copy is still current if the system clipboard holds what we put there
    // (or nothing we can read): keep file lists, images etc. that only Qt understands.
    if (m_ownData && (!haveSys || sys == m_lastWritten))
        return m_ownData;

    if (!haveSys)
        return m_ownData;   // may be null: nothing on the clipboard

    // Text copied by another program.
    delete m_systemData;
    m_systemData = new QMimeData;
    m_systemData->setText(QString::fromLatin1(sys));   // Amiga FTXT is ISO-8859-1
    return m_systemData;
}

void QAmigaClipboard::setMimeData(QMimeData *data, QClipboard::Mode mode)
{
    if (mode != QClipboard::Clipboard)
        return;
    if (data == m_ownData)
        return;
    delete m_ownData;
    m_ownData = data;
    m_lastWritten.clear();

    QByteArray text;
    if (data) {
        // Urls first: in Qt 6 hasText() is also true for url lists (as file:// text)
        if (data->hasUrls()) {
            // File copies: give other programs the paths, one per line, in AmigaDOS form.
            QStringList paths;
            for (const QUrl &u : data->urls()) {
                if (!u.isLocalFile())
                    continue;
                QString p = u.toLocalFile();            // "/Work/Photos/a.jpg" (Unix-style paths)
                if (p.startsWith(QLatin1Char('/'))) {   // -> "Work:Photos/a.jpg"
                    const int slash = p.indexOf(QLatin1Char('/'), 1);
                    p = slash < 0 ? p.mid(1) + QLatin1Char(':')
                                  : p.mid(1, slash - 1) + QLatin1Char(':') + p.mid(slash + 1);
                }
                paths << p;
            }
            text = paths.join(QLatin1Char('\n')).toLatin1();
        }
        if (text.isEmpty() && data->hasText())
            text = data->text().toLatin1();
    }
    if (!text.isEmpty() && writeSystemText(text))
        m_lastWritten = text;

    emitChanged(mode);
}

bool QAmigaClipboard::ownsMode(QClipboard::Mode mode) const
{
    if (mode != QClipboard::Clipboard || !m_ownData)
        return false;
    if (m_lastWritten.isEmpty())
        return true;
    QByteArray sys;
    return !readSystemText(&sys) || sys == m_lastWritten;
}

QT_END_NAMESPACE

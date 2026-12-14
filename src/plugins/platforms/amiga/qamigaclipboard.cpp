// AmigaOS clipboard for Qt (epsilonsworld). See qamigaclipboard.h.
#include "qamigaclipboard.h"

#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>
#include <QtCore/qurl.h>
#include <QtGui/qimage.h>

#include <cstring>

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

static QByteArray signatureOf(const char *kind, const QSize &size, const QByteArray &firstBytes)
{
    return QByteArray(kind) + QByteArray::number(size.width()) + 'x' + QByteArray::number(size.height())
           + ':' + QByteArray::number(qChecksum(QByteArrayView(firstBytes.left(4096))));
}

static inline quint16 be16(const uchar *p) { return quint16((p[0] << 8) | p[1]); }

// ByteRun1 (PackBits) decoder for one row; returns false on bad data
static bool unpackRow(const uchar *&src, const uchar *end, uchar *dst, int bytes)
{
    while (bytes > 0) {
        if (src >= end)
            return false;
        const signed char n = (signed char)*src++;
        if (n >= 0) {
            int count = n + 1;
            if (count > bytes || src + count > end)
                return false;
            memcpy(dst, src, count);
            src += count; dst += count; bytes -= count;
        } else if (n != -128) {
            int count = -n + 1;
            if (count > bytes || src >= end)
                return false;
            memset(dst, *src++, count);
            dst += count; bytes -= count;
        }
    }
    return true;
}

static QImage decodeIlbm(const QByteArray &bmhd, const QByteArray &cmap, quint32 camg, const QByteArray &body)
{
    if (bmhd.size() < 20)
        return QImage();
    const uchar *b = (const uchar *)bmhd.constData();
    const int w = be16(b), h = be16(b + 2);
    const int nPlanes = b[8], masking = b[9], compression = b[10];
    if (w <= 0 || h <= 0 || nPlanes < 1 || (nPlanes > 8 && nPlanes != 24 && nPlanes != 32) || compression > 1)
        return QImage();
    const int rowBytes = ((w + 15) >> 4) << 1;
    const int bodyPlanes = nPlanes + (masking == 1 ? 1 : 0);

    QList<QRgb> pal;
    for (int i = 0; i + 2 < cmap.size(); i += 3)
        pal << qRgb(uchar(cmap[i]), uchar(cmap[i + 1]), uchar(cmap[i + 2]));
    const bool ham = (camg & 0x800) && (nPlanes == 6 || nPlanes == 8);
    const bool ehb = (camg & 0x80) && nPlanes == 6;
    if (ehb) {
        const int base = int(qMin<qsizetype>(pal.size(), 32));
        for (int i = 0; i < base; i++)
            pal << qRgb(qRed(pal[i]) / 2, qGreen(pal[i]) / 2, qBlue(pal[i]) / 2);
    }

    QImage img(w, h, nPlanes == 32 ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    if (img.isNull())
        return QImage();
    QByteArray rowBuf(rowBytes * bodyPlanes, 0);
    const uchar *src = (const uchar *)body.constData();
    const uchar *end = src + body.size();
    for (int y = 0; y < h; y++) {
        uchar *row = (uchar *)rowBuf.data();
        for (int p = 0; p < bodyPlanes; p++) {
            if (compression == 1) {
                if (!unpackRow(src, end, row + p * rowBytes, rowBytes))
                    return img;   // keep what was decoded
            } else {
                if (src + rowBytes > end)
                    return img;
                memcpy(row + p * rowBytes, src, rowBytes);
                src += rowBytes;
            }
        }
        QRgb *out = (QRgb *)img.scanLine(y);
        QRgb hamColor = pal.isEmpty() ? qRgb(0, 0, 0) : pal[0];
        for (int x = 0; x < w; x++) {
            const int byte = x >> 3, bit = 7 - (x & 7);
            quint32 v = 0;
            for (int p = 0; p < nPlanes; p++)
                v |= quint32((row[p * rowBytes + byte] >> bit) & 1) << p;
            if (nPlanes == 24) {
                out[x] = qRgb(v & 0xff, (v >> 8) & 0xff, (v >> 16) & 0xff);
            } else if (nPlanes == 32) {
                out[x] = qRgba(v & 0xff, (v >> 8) & 0xff, (v >> 16) & 0xff, (v >> 24) & 0xff);
            } else if (ham) {
                const int dataBits = nPlanes - 2;
                const quint32 ctl = v >> dataBits, val = v & ((1u << dataBits) - 1);
                const int c8 = dataBits == 4 ? int(val * 17) : int((val << 2) | (val >> 4));
                if (ctl == 0)
                    hamColor = int(val) < pal.size() ? pal[int(val)] : qRgb(0, 0, 0);
                else if (ctl == 1)
                    hamColor = qRgb(qRed(hamColor), qGreen(hamColor), c8);
                else if (ctl == 2)
                    hamColor = qRgb(c8, qGreen(hamColor), qBlue(hamColor));
                else
                    hamColor = qRgb(qRed(hamColor), c8, qBlue(hamColor));
                out[x] = hamColor;
            } else {
                out[x] = int(v) < pal.size() ? pal[int(v)] : qRgb(v * 255 / ((1 << nPlanes) - 1), v * 255 / ((1 << nPlanes) - 1), v * 255 / ((1 << nPlanes) - 1));
            }
        }
    }
    return img;
}

#define EPM_ID_ILBM MAKE_ID('I','L','B','M')
#define EPM_ID_BMHD MAKE_ID('B','M','H','D')
#define EPM_ID_CMAP MAKE_ID('C','M','A','P')
#define EPM_ID_CAMG MAKE_ID('C','A','M','G')
#define EPM_ID_BODY MAKE_ID('B','O','D','Y')

bool QAmigaClipboard::readSystem(SystemClip *out, bool full)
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
            IIFFParse->StopChunk(iff, EPM_ID_FTXT, EPM_ID_CHRS);
            IIFFParse->PropChunk(iff, EPM_ID_ILBM, EPM_ID_BMHD);
            IIFFParse->PropChunk(iff, EPM_ID_ILBM, EPM_ID_CMAP);
            IIFFParse->PropChunk(iff, EPM_ID_ILBM, EPM_ID_CAMG);
            IIFFParse->StopChunk(iff, EPM_ID_ILBM, EPM_ID_BODY);
            while (IIFFParse->ParseIFF(iff, IFFPARSE_SCAN) == 0) {
                struct ContextNode *cn = IIFFParse->CurrentChunk(iff);
                if (!cn || cn->cn_Size <= 0)
                    continue;
                const bool isBody = cn->cn_Type == EPM_ID_ILBM && cn->cn_ID == EPM_ID_BODY;
                const LONG want = (isBody && !full) ? qMin<LONG>(cn->cn_Size, 4096) : cn->cn_Size;
                QByteArray chunk(int(want), Qt::Uninitialized);
                const LONG got = IIFFParse->ReadChunkBytes(iff, chunk.data(), want);
                if (got <= 0)
                    continue;
                chunk.truncate(int(got));
                if (cn->cn_Type == EPM_ID_FTXT) {      // an FTXT may hold several CHRS chunks
                    out->text.append(chunk);
                    ok = true;
                } else if (cn->cn_Type == EPM_ID_ILBM && cn->cn_ID == EPM_ID_BODY) {
                    QByteArray bmhd, cmap;
                    quint32 camg = 0;
                    if (struct StoredProperty *sp = IIFFParse->FindProp(iff, EPM_ID_ILBM, EPM_ID_BMHD))
                        bmhd = QByteArray((const char *)sp->sp_Data, int(sp->sp_Size));
                    if (struct StoredProperty *sp = IIFFParse->FindProp(iff, EPM_ID_ILBM, EPM_ID_CMAP))
                        cmap = QByteArray((const char *)sp->sp_Data, int(sp->sp_Size));
                    if (struct StoredProperty *sp = IIFFParse->FindProp(iff, EPM_ID_ILBM, EPM_ID_CAMG))
                        if (sp->sp_Size >= 4)
                            camg = *(const quint32 *)sp->sp_Data;   // big-endian CPU
                    if (bmhd.size() >= 20) {
                        const QSize size(be16((const uchar *)bmhd.constData()), be16((const uchar *)bmhd.constData() + 2));
                        out->signature = signatureOf("I", size, chunk);
                        if (full)
                            out->image = decodeIlbm(bmhd, cmap, camg, chunk);
                        out->isImage = true;
                        ok = true;
                    }
                    break;   // first picture only
                }
            }
            IIFFParse->CloseIFF(iff);
        }
        IIFFParse->CloseClipboard(clip);
    }
    IIFFParse->FreeIFF(iff);
    if (ok && !out->isImage)
        out->signature = "T:" + out->text;
    return ok;
}

bool QAmigaClipboard::writeSystemText(const QByteArray &text)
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

// A 24-bit ILBM (uncompressed): what datatypes-based programs and paint programs read
bool QAmigaClipboard::writeSystemImage(const QImage &source, QByteArray *signature)
{
    if (source.isNull() || source.width() > 65535 || source.height() > 65535)
        return false;
    const QImage img = source.convertToFormat(QImage::Format_RGB32);
    const int w = img.width(), h = img.height();
    const int rowBytes = ((w + 15) >> 4) << 1;

    IffParse lib;
    if (!lib.iface)
        return false;
    struct IFFParseIFace *IIFFParse = lib.iface;
    struct IFFHandle *iff = IIFFParse->AllocIFF();
    if (!iff)
        return false;
    bool ok = false;
    QByteArray first;   // the first bytes of BODY, for the signature
    struct ClipboardHandle *clip = IIFFParse->OpenClipboard(PRIMARY_CLIP);
    if (clip) {
        iff->iff_Stream = (ULONG)clip;
        IIFFParse->InitIFFasClip(iff);
        if (IIFFParse->OpenIFF(iff, IFFF_WRITE) == 0) {
            if (IIFFParse->PushChunk(iff, EPM_ID_ILBM, ID_FORM, IFFSIZE_UNKNOWN) == 0) {
                uchar bmhd[20] = {};
                bmhd[0] = uchar(w >> 8); bmhd[1] = uchar(w);
                bmhd[2] = uchar(h >> 8); bmhd[3] = uchar(h);
                bmhd[8] = 24;                       // planes
                bmhd[14] = 1; bmhd[15] = 1;         // aspect 1:1
                bmhd[16] = uchar(w >> 8); bmhd[17] = uchar(w);
                bmhd[18] = uchar(h >> 8); bmhd[19] = uchar(h);
                ok = IIFFParse->PushChunk(iff, 0, EPM_ID_BMHD, sizeof(bmhd)) == 0
                     && IIFFParse->WriteChunkBytes(iff, bmhd, sizeof(bmhd)) == sizeof(bmhd)
                     && IIFFParse->PopChunk(iff) == 0;
                if (ok && IIFFParse->PushChunk(iff, 0, EPM_ID_BODY, LONG(rowBytes) * 24 * h) == 0) {
                    QByteArray row(rowBytes * 24, 0);
                    for (int y = 0; y < h && ok; y++) {
                        row.fill(0);
                        uchar *r = (uchar *)row.data();
                        const QRgb *px = (const QRgb *)img.constScanLine(y);
                        for (int x = 0; x < w; x++) {
                            const quint32 v = quint32(qRed(px[x])) | (quint32(qGreen(px[x])) << 8) | (quint32(qBlue(px[x])) << 16);
                            const int byte = x >> 3;
                            const uchar mask = uchar(0x80 >> (x & 7));
                            for (int p = 0; p < 24; p++)
                                if (v & (1u << p))
                                    r[p * rowBytes + byte] |= mask;
                        }
                        ok = IIFFParse->WriteChunkBytes(iff, r, row.size()) == row.size();
                        if (first.size() < 4096)
                            first.append(row.left(4096 - first.size()));
                    }
                    IIFFParse->PopChunk(iff);
                } else {
                    ok = false;
                }
                IIFFParse->PopChunk(iff);
            }
            IIFFParse->CloseIFF(iff);
        }
        IIFFParse->CloseClipboard(clip);
    }
    IIFFParse->FreeIFF(iff);
    if (ok && signature)
        *signature = signatureOf("I", img.size(), first);
    return ok;
}

QMimeData *QAmigaClipboard::mimeData(QClipboard::Mode mode)
{
    if (mode != QClipboard::Clipboard)
        return nullptr;

    SystemClip sys;
    bool haveSys = readSystem(&sys, false);

    // Our own copy is still current if the system clipboard holds what we put there
    // (or nothing we can read): keep file lists etc. that only Qt understands.
    if (m_ownData && (!haveSys || sys.signature == m_lastWritten))
        return m_ownData;

    if (!haveSys)
        return m_ownData;   // may be null: nothing on the clipboard

    // Copied by another program: now read it all (once).
    if (m_systemData && sys.signature == m_systemSignature)
        return m_systemData;
    m_systemSignature = sys.signature;
    if (sys.isImage) {
        sys = SystemClip();
        haveSys = readSystem(&sys, true);
    }
    delete m_systemData;
    m_systemData = new QMimeData;
    if (!sys.image.isNull())
        m_systemData->setImageData(sys.image);
    else
        m_systemData->setText(QString::fromLatin1(sys.text));   // Amiga FTXT is ISO-8859-1
    return m_systemData;
}

static QString toAmigaPath(QString p)
{
    if (p.startsWith(QLatin1Char('/'))) {   // "/Work/Photos/a.jpg" -> "Work:Photos/a.jpg"
        const int slash = p.indexOf(QLatin1Char('/'), 1);
        p = slash < 0 ? p.mid(1) + QLatin1Char(':') : p.mid(1, slash - 1) + QLatin1Char(':') + p.mid(slash + 1);
    }
    return p;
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

    if (data) {
        QImage image;
        QByteArray text;
        if (data->hasImage()) {
            image = qvariant_cast<QImage>(data->imageData());
        } else if (data->hasUrls()) {   // (in Qt 6 hasText() is also true for url lists)
            // Copied files: a picture goes on the clipboard as the picture itself (the first
            // one, if several were copied); other files as their AmigaDOS paths.
            QStringList paths;
            for (const QUrl &u : data->urls()) {
                if (!u.isLocalFile())
                    continue;
                if (image.isNull())
                    image.load(u.toLocalFile());
                paths << toAmigaPath(u.toLocalFile());
            }
            if (image.isNull())
                text = paths.join(QLatin1Char('\n')).toLatin1();
        }
        if (image.isNull() && text.isEmpty() && data->hasText())
            text = data->text().toLatin1();

        QByteArray sig;
        if (!image.isNull() && writeSystemImage(image, &sig))
            m_lastWritten = sig;
        else if (!text.isEmpty() && writeSystemText(text))
            m_lastWritten = "T:" + text;
    }

    emitChanged(mode);
}

bool QAmigaClipboard::ownsMode(QClipboard::Mode mode) const
{
    if (mode != QClipboard::Clipboard || !m_ownData)
        return false;
    if (m_lastWritten.isEmpty())
        return true;
    SystemClip sys;
    return !readSystem(&sys, false) || sys.signature == m_lastWritten;
}

QT_END_NAMESPACE

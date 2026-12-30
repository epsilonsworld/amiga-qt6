/****************************************************************************
**
** Copyright (C) 2016 The Qt Company Ltd.
** Contact: https://www.qt.io/licensing/
**
** This file is part of the QtCore module of the Qt Toolkit.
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

#include "qplatformdefs.h"
#include "qfilesystemiterator_p.h"

#include <private/qstringconverter_p.h>

#ifndef QT_NO_FILESYSTEMITERATOR

#include <memory>

#include <stdlib.h>
#include <errno.h>

#if defined(__amigaos4__)
#include <proto/dos.h>
#include <string.h>
#include <sys/stat.h>
#endif

QT_BEGIN_NAMESPACE

static bool checkNameDecodable(const char *d_name, qsizetype len)
{
    // This function is called in a loop from advance() below, but the loop is
    // usually run only once.

    return QUtf8::isValidUtf8(QByteArrayView(d_name, len)).isValidUtf8;
}

QFileSystemIterator::QFileSystemIterator(const QFileSystemEntry &entry, QDir::Filters filters,
                                         const QStringList &nameFilters, QDirIterator::IteratorFlags flags)
    : nativePath(entry.nativeFilePath())
    , dir(nullptr)
    , dirEntry(nullptr)
    , lastError(0)
{
    Q_UNUSED(filters);
    Q_UNUSED(nameFilters);
    Q_UNUSED(flags);

#if defined(__amigaos4__)
    // For Amiga paths ("Volume:dir") and, with clib4's Unix paths, "/Volume/dir".
    // Anything else ("/", relative paths, "." or ".." parts) keeps readdir().
    QByteArray amigaPath;
    const bool volumePath = nativePath.contains(':');
    if (volumePath) {
        amigaPath = nativePath;
    } else if (nativePath.startsWith('/') && nativePath.size() > 1) {
        QByteArray p = nativePath.mid(1);
        while (p.endsWith('/'))
            p.chop(1);
        const QList<QByteArray> parts = p.split('/');
        bool ok = !parts.isEmpty();
        for (const QByteArray &part : parts)
            if (part.isEmpty() || part == "." || part == "..")
                ok = false;
        if (ok) {
            amigaPath = parts.first() + ':';
            for (int i = 1; i < parts.size(); ++i)
                amigaPath += (i > 1 ? "/" : "") + parts.at(i);
        }
    }
    if (!amigaPath.isEmpty()) {
        QT_STATBUF st;
        BPTR lock = IDOS->Lock(amigaPath.constData(), SHARED_LOCK);
        if (lock && QT_STAT(nativePath.constData(), &st) == 0) {
            struct ExamineData *dirData = IDOS->ExamineObjectTags(EX_LockInput, lock, TAG_END);
            // stat() and Lock() must name the same drawer (with Amiga paths, a leading
            // "/" means the parent drawer, so "/Volume/dir" is only safe with Unix paths).
            // A filesystem with no object IDs (CDs, FAT) reports 0, and clib4 2.6 stat()
            // then makes up an inode number from the path, so the two cannot be compared:
            // "Volume:dir" names the drawer without doubt; "/Volume/dir" falls back to readdir().
            const bool noObjectId = dirData && dirData->ObjectID == 0;
            if (dirData && ((noObjectId && !volumePath)
                    || (!noObjectId && (unsigned long)st.st_ino != (unsigned long)dirData->ObjectID))) {
                IDOS->FreeDosObject(DOS_EXAMINEDATA, dirData);
                dirData = nullptr;
            }
            if (dirData) {
                // stat() turns the local DateStamp into UTC; take the same offset from
                // this drawer's own date so every entry matches what stat() would give.
                const long long raw = (long long)dirData->Date.ds_Days * 86400
                        + dirData->Date.ds_Minute * 60 + dirData->Date.ds_Tick / TICKS_PER_SECOND;
                amigaTimeOffset = (long long)st.st_mtime - raw;
                amigaDev = (long long)st.st_dev;
                IDOS->FreeDosObject(DOS_EXAMINEDATA, dirData);
                amigaContext = IDOS->ObtainDirContextTags(EX_LockInput, lock,
                        EX_DataFields, EXF_NAME | EXF_TYPE | EXF_SIZE | EXF_DATE | EXF_PROTECTION
                                | EXF_OWNER, TAG_END);
            }
        }
        if (amigaContext) {
            amigaLock = (unsigned long)lock;
            if (!nativePath.endsWith('/') && !nativePath.endsWith(':'))
                nativePath.append('/');
            return;
        }
        if (lock)
            IDOS->UnLock(lock);
    }
#endif
    if ((dir = QT_OPENDIR(nativePath.constData())) == nullptr) {
        lastError = errno;
    } else {
#if defined(__amigaos4__)
        // "SYS:" + "/C" would be the drawer above SYS: in an Amiga path
        if (!nativePath.endsWith('/') && !nativePath.endsWith(':'))
#else
        if (!nativePath.endsWith('/'))
#endif
            nativePath.append('/');
    }
}

QFileSystemIterator::~QFileSystemIterator()
{
#if defined(__amigaos4__)
    if (amigaContext)
        IDOS->ReleaseDirContext(amigaContext);
    if (amigaLock)
        IDOS->UnLock((BPTR)amigaLock);
#endif
    if (dir)
        QT_CLOSEDIR(dir);
}

bool QFileSystemIterator::advance(QFileSystemEntry &fileEntry, QFileSystemMetaData &metaData)
{
#if defined(__amigaos4__)
    if (amigaContext) {
        for (;;) {
            struct ExamineData *e = IDOS->ExamineDir(amigaContext);
            if (!e) {
                const int32 err = IDOS->IoErr();
                lastError = (err == ERROR_NO_MORE_ENTRIES) ? 0 : EIO;
                return false;
            }
            const qsizetype len = strlen(e->Name);
            if (!checkNameDecodable(e->Name, len))
                continue;
            fileEntry = QFileSystemEntry(nativePath + QByteArray(e->Name, len),
                                         QFileSystemEntry::FromNativePath());
            metaData = QFileSystemMetaData();
            if (EXD_IS_LINK(e))
                return true;   // links: let QFileInfo stat() them as before
            // The same conversion as clib4's stat() (__convert_file_info_to_stat).
            QT_STATBUF st;
            memset(&st, 0, sizeof(st));
            const ULONG f = e->Protection;
            mode_t mode = EXD_IS_DIRECTORY(e) ? S_IFDIR : EXD_IS_PIPE(e) ? S_IFIFO
                        : EXD_IS_SOCKET(e) ? S_IFSOCK : S_IFREG;
            if (!(f & EXDF_NO_READ)) mode |= S_IRUSR;
            if (!(f & EXDF_NO_WRITE) && !(f & EXDF_NO_DELETE)) mode |= S_IWUSR;
            if (!(f & EXDF_NO_EXECUTE)) mode |= S_IXUSR;
            if (f & EXDF_GRP_READ) mode |= S_IRGRP;
            if ((f & EXDF_GRP_WRITE) && (f & EXDF_GRP_DELETE)) mode |= S_IWGRP;
            if (f & EXDF_GRP_EXECUTE) mode |= S_IXGRP;
            if (f & EXDF_OTR_READ) mode |= S_IROTH;
            if ((f & EXDF_OTR_WRITE) && (f & EXDF_OTR_DELETE)) mode |= S_IWOTH;
            if (f & EXDF_OTR_EXECUTE) mode |= S_IXOTH;
            const time_t mtime = (time_t)(amigaTimeOffset + (long long)e->Date.ds_Days * 86400
                    + e->Date.ds_Minute * 60 + e->Date.ds_Tick / TICKS_PER_SECOND);
            st.st_mode = mode;
            if (EXD_IS_DIRECTORY(e)) {
                st.st_nlink = 2;
            } else {
                st.st_nlink = 1;
                st.st_size = e->FileSize;
            }
            st.st_ino = e->ObjectID;
            st.st_dev = (dev_t)amigaDev;
            st.st_mtime = mtime;
            st.st_atime = mtime;
            st.st_ctime = mtime;
            st.st_uid = e->OwnerUID;
            st.st_gid = e->OwnerGID;
            st.st_blksize = 512;
            st.st_blocks = (st.st_size + 511) / 512;
            metaData.fillFromStatBuf(st);
            metaData.knownFlagsMask |= QFileSystemMetaData::PosixStatFlags
                    | QFileSystemMetaData::ExistsAttribute | QFileSystemMetaData::LinkType;
            metaData.entryFlags |= QFileSystemMetaData::ExistsAttribute;
            return true;
        }
    }
#endif
    if (!dir)
        return false;

    for (;;) {
        dirEntry = QT_READDIR(dir);

        if (dirEntry) {
            qsizetype len = strlen(dirEntry->d_name);
            if (checkNameDecodable(dirEntry->d_name, len)) {
                fileEntry = QFileSystemEntry(nativePath + QByteArray(dirEntry->d_name, len), QFileSystemEntry::FromNativePath());
                metaData.fillFromDirEnt(*dirEntry);
                return true;
            }
        } else {
            break;
        }
    }

    lastError = errno;
    return false;
}

QT_END_NAMESPACE

#endif // QT_NO_FILESYSTEMITERATOR

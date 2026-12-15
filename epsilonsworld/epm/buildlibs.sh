#!/bin/bash
# EPM: builds libwebp 1.3.2, libtiff 4.6.0, libde265 1.0.15 and libheif 1.17.6 (with libheif-1.17.6-epm.patch)
# for clib4 and installs them into SDK/local/clib4. Usage: buildlibs.sh classic|spe
# Paths are those of the build machine used for EPM; edit AMIGA_CROSS, TC and the source folder (/home/claude/fmt) to suit.
# buildlibs.sh <classic|spe> : static libwebp, libtiff, libde265, libheif into SDK/local/clib4
set -e
V=$1
if [ "$V" = spe ]; then export AMIGA_CROSS=/home/claude/spe/root; TC=/home/claude/amiga-qt6/epsilonsworld/qt-amiga-toolchain-spe.cmake; else export AMIGA_CROSS=/home/claude/amigalabs/adtools/native-build/root-cross; TC=/home/claude/amiga-qt6/epsilonsworld/qt-amiga-toolchain.cmake; fi
P=$AMIGA_CROSS/ppc-amigaos/SDK/local/clib4
CM=/home/claude/cmk/bin/cmake; [ -x $CM ] || CM=cmake
export PATH=$AMIGA_CROSS/bin:$PATH
B=/home/claude/fmt/build-$V; mkdir -p $B
common="-G Ninja -DCMAKE_TOOLCHAIN_FILE=$TC -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$P -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=OFF"
lib() { n=$1; shift; mkdir -p $B/$n; cd $B/$n; $CM /home/claude/fmt/$n $common "$@" > cfg.log 2>&1 || { tail -30 cfg.log; exit 1; }; ninja > build.log 2>&1 || { grep -E "error|Error" build.log | head -20; exit 1; }; ninja install > inst.log 2>&1; echo "$n ok"; }
lib libwebp -DWEBP_BUILD_ANIM_UTILS=OFF -DWEBP_BUILD_CWEBP=OFF -DWEBP_BUILD_DWEBP=OFF -DWEBP_BUILD_GIF2WEBP=OFF -DWEBP_BUILD_IMG2WEBP=OFF -DWEBP_BUILD_VWEBP=OFF -DWEBP_BUILD_WEBPINFO=OFF -DWEBP_BUILD_WEBPMUX=OFF -DWEBP_BUILD_EXTRAS=OFF -DWEBP_USE_THREAD=OFF -DWEBP_ENABLE_SIMD=OFF
lib libtiff -Dtiff-tools=OFF -Dtiff-tests=OFF -Dtiff-contrib=OFF -Dtiff-docs=OFF -Djbig=OFF -Djpeg=OFF -Dlerc=OFF -Dlzma=OFF -Dzstd=OFF -Dwebp=OFF -Dlibdeflate=OFF -Dzlib=ON -Dcxx=OFF -DZLIB_INCLUDE_DIR=$P/include -DZLIB_LIBRARY=$P/lib/libz.a
lib libde265 -DENABLE_SDL=OFF -DENABLE_DECODER=OFF -DENABLE_ENCODER=OFF -DDISABLE_SSE=ON
# libde265 copies overlapping memory with memcpy; clib4's memcpy doesn't allow that (pictures came out
# garbled on AmigaOS). Use memmove instead, in both libraries.
ppc-amigaos-objcopy --redefine-sym memcpy=memmove $P/lib/libde265.a
lib libheif -DWITH_LIBDE265=ON -DWITH_X265=OFF -DWITH_AOM_DECODER=OFF -DWITH_AOM_ENCODER=OFF -DWITH_DAV1D=OFF -DWITH_RAV1E=OFF -DWITH_SvtEnc=OFF -DWITH_JPEG_DECODER=OFF -DWITH_JPEG_ENCODER=OFF -DWITH_OpenJPEG_DECODER=OFF -DWITH_OpenJPEG_ENCODER=OFF -DWITH_EXAMPLES=OFF -DWITH_GDK_PIXBUF=OFF -DWITH_FFMPEG_DECODER=OFF -DBUILD_TESTING=OFF -DENABLE_PLUGIN_LOADING=OFF -DWITH_UNCOMPRESSED_CODEC=OFF -DLIBDE265_INCLUDE_DIR=$P/include -DLIBDE265_LIBRARY=$P/lib/libde265.a -DWITH_LIBSHARPYUV=OFF
ppc-amigaos-objcopy --redefine-sym memcpy=memmove $P/lib/libheif.a

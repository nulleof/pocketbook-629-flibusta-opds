#!/usr/bin/env bash
set -euo pipefail
# Use a private, statically linked TLS stack. Firmware curl/NSS can reject PEM files.
sdk=$(realpath "${SDK:-../sdk/SDK-B288}")
prefix=$PWD/build/https
work=$PWD/build/deps
mkdir -p "$prefix" "$work/toolchain"
cd "$work"
for tool in gcc ar nm ranlib strip ld as; do
    printf '#!/bin/sh\nexport LD_LIBRARY_PATH="%s/usr/lib"\nexec "%s/usr/bin/arm-linux-%s" "$@"\n' "$sdk" "$sdk" "$tool" > "toolchain/arm-linux-$tool"
    chmod +x "toolchain/arm-linux-$tool"
done
export PATH="$work/toolchain:$PATH"
fetch() {
    if ! test -f "$1"; then curl -fLsS --retry 2 "$2" -o "$1.part"; mv "$1.part" "$1"; fi
    echo "$3  $1" | sha256sum -c -
}
fetch openssl.tar.gz https://github.com/openssl/openssl/releases/download/openssl-3.5.10/openssl-3.5.10.tar.gz 809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03
fetch curl.tar.xz https://curl.se/download/curl-8.24.0.tar.xz fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174
jobs=${JOBS:-8}
tar xzf openssl.tar.gz
(
    cd openssl-3.5.10
    ./Configure linux-armv4 --cross-compile-prefix=arm-linux- --prefix="$prefix" --libdir=lib \
        no-shared no-module no-dso no-tests no-apps no-docs no-asm no-legacy -Os
    make -j"$jobs" build_libs
    make install_dev
    cp LICENSE.txt "$prefix/openssl-license.txt"
)
tar xf curl.tar.xz
(
    cd curl-8.24.0
    CC=arm-linux-gcc AR=arm-linux-ar RANLIB=arm-linux-ranlib CFLAGS=-Os PKG_CONFIG=/bin/false \
    ./configure --host=arm-linux-gnueabi --prefix="$prefix" --with-openssl="$prefix" \
        --disable-shared --enable-static --disable-docs --disable-manual --disable-ldap \
        --disable-ldaps --enable-http --disable-ftp --disable-file --disable-gopher \
        --disable-imap --disable-pop3 --disable-smtp --disable-telnet --disable-tftp \
        --disable-rtsp --disable-dict --disable-mqtt --disable-smb --without-libpsl \
        --without-libidn2 --without-nghttp2 --without-libssh2 --without-zstd --without-brotli \
        --without-ca-bundle --without-ca-path --with-zlib
    make -C lib -j"$jobs"
    make -C lib install
    cp -R include/curl "$prefix/include/"
    cp COPYING "$prefix/curl-license.txt"
)
touch "$prefix/.ready"

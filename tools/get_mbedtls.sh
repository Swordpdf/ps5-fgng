#!/usr/bin/env bash
# get_mbedtls.sh - Mbed TLS for the loader's HTTPS (loader/send_tls.c), into third_party/mbedtls-3.6.7
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/get_mbedtls.sh [the archive, when it is already there]
#
# The official release, checked by its checksum. Then: make loader MBEDTLS_DIR=$PWD/third_party/mbedtls-3.6.7 (the default)
set -euo pipefail
name=mbedtls-3.6.7
sum=a7e8bcbec0e6f761b4af24f25677626b35f762f68eef79c08677a363212d11f6
cd "$(dirname "$0")/.."
mkdir -p third_party
archive=${1:-third_party/$name.tar.bz2}
[ -f "$archive" ] || curl -fsSL --retry 3 -o "$archive" "https://github.com/Mbed-TLS/mbedtls/releases/download/$name/$name.tar.bz2"
echo "$sum  $archive" | sha256sum -c --quiet -
tar -xjf "$archive" -C third_party
echo "third_party/$name is ready"

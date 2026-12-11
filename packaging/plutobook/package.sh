#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 SEN Labs e.U.
#
# Builds PlutoBook and makes the packages plutobook and plutobook_devel (run on Haiku). HaikuPorts has no recipe for it.
#   WORK=<folder> REVISION=<n> ./package.sh        the packages are left in $WORK
set -e

VERSION=0.21.0
COMMIT=a84dba6b92466a5aaae00ab375753333e8503d4d		# the tag v0.21.0
REVISION=${REVISION:-1}
HERE=$(cd "$(dirname "$0")" && pwd)
WORK=${WORK:-/Develop/scratch/plutobook-pkg}
SRC=$WORK/src
LICENSE_NAME="Mozilla Public License v2.0"

mkdir -p "$WORK"
[ -d "$SRC" ] || git clone -q --depth 1 --branch v$VERSION https://github.com/plutoprint/plutobook.git "$SRC"
found=$(git -C "$SRC" rev-parse HEAD)
if [ "$found" != "$COMMIT" ]; then
	echo "the source is at $found, not at $COMMIT (v$VERSION)" >&2
	exit 1
fi
make -C "$SRC" -f "$HERE/Makefile" -j4 VERSION=$VERSION

# the library
stage=$WORK/stage
rm -rf "$stage"
docs=$stage/documentation/packages/plutobook
mkdir -p "$stage/lib" "$stage/data/licenses" "$docs"
cp "$SRC/libplutobook.so.$VERSION" "$stage/lib/"
strip "$stage/lib/libplutobook.so.$VERSION"
ln -s libplutobook.so.$VERSION "$stage/lib/libplutobook.so.0"
cp "$SRC/LICENSE" "$stage/data/licenses/$LICENSE_NAME"
cp "$SRC/LICENSE" "$SRC/README.md" "$docs/"
sed -e "s|@VERSION@|$VERSION|g" -e "s|@REVISION@|$REVISION|g" "$HERE/PackageInfo.in" > "$stage/.PackageInfo"
package create -C "$stage" "$WORK/plutobook-$VERSION-$REVISION-x86_64.hpkg" >/dev/null

# what is needed to build against it
stage=$WORK/stage-devel
rm -rf "$stage"
mkdir -p "$stage/develop/headers/plutobook" "$stage/develop/lib/pkgconfig" "$stage/data/licenses"
cp "$SRC/LICENSE" "$stage/data/licenses/$LICENSE_NAME"
cp "$SRC/include/plutobook.h" "$SRC/include/plutobook.hpp" "$stage/develop/headers/plutobook/"
ln -s ../../lib/libplutobook.so.0 "$stage/develop/lib/libplutobook.so"
cat > "$stage/develop/lib/pkgconfig/plutobook.pc" <<PC
prefix=/boot/system
includedir=\${prefix}/develop/headers
libdir=\${prefix}/develop/lib

Name: PlutoBook
Description: Paged HTML rendering library
Version: $VERSION
Cflags: -I\${includedir}/plutobook
Libs: -L\${libdir} -lplutobook
PC
sed -e "s|@VERSION@|$VERSION|g" -e "s|@REVISION@|$REVISION|g" "$HERE/PackageInfo.devel.in" > "$stage/.PackageInfo"
package create -C "$stage" "$WORK/plutobook_devel-$VERSION-$REVISION-x86_64.hpkg" >/dev/null

ls "$WORK"/*.hpkg

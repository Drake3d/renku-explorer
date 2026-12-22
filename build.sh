#!/bin/sh
# SPDX-License-Identifier: MIT
#
# Cross-compiles RenkuOS Tansu for RenkuOS x86_64 from a host with a
# RenkuOS build tree. Set RENKU_SOURCE to the tree (default: ../Source).
#
#   ./build.sh            builds objects/RenkuOSTansu and its catalogs in
#                         objects/catalogs
#   ./build.sh package    also packages it: objects/renkuos_tansu-*.hpkg
#   ./build.sh catkeys    updates locales/RenkuOSTansu/en.catkeys from the
#                         sources
#   ./build.sh clean
#
# Adapted from the build script of Dock (github.com/Drake3d/renku-dock).

set -e

cd "$(dirname "$0")"
SOURCE=${RENKU_SOURCE:-$(cd ../Source && pwd)}
GEN=$SOURCE/generated.x86_64
PKG=$GEN/objects/haiku/x86_64/packaging/packages_build/regular
DEVELOP=$PKG/hpkg_-haiku_devel.hpkg/contents/develop
HEADERS=$DEVELOP/headers
TOOLS=$GEN/cross-tools-x86_64/bin
HOST_TOOLS=$(ls -d "$GEN"/objects/*/*/release/tools | grep -v /haiku/ | head -1)
CXX=$TOOLS/x86_64-unknown-haiku-g++
OUT=objects

SOURCES="TansuApp TansuWindow FileView FileOperations PathBar \
	PreviewView Settings Sidebar TabBar ToolButton Utils"

case "$1" in
	clean)
		rm -rf "$OUT"
		exit 0
		;;
	""|package|catkeys)
		;;
	*)
		echo "usage: $0 [clean | package | catkeys]" >&2
		exit 1
		;;
esac

mkdir -p "$OUT/lib"

# The devel package's library links point into an installed system, so
# gather the real libraries in one place for the linker.
for lib in "$PKG"/hpkg_-haiku.hpkg/contents/lib/*.so \
		"$GEN"/build_packages/gcc_syslibs-*/lib/libstdc++.so* \
		"$GEN"/build_packages/gcc_syslibs-*/lib/libgcc_s.so*; do
	ln -sf "$lib" "$OUT/lib/"
done

INCLUDES="-Isrc -I$HEADERS"
for dir in os os/app os/interface os/kernel os/locale os/storage os/support \
		os/translation os/add-ons/tracker os/add-ons/graphics os/drivers; do
	INCLUDES="$INCLUDES -I$HEADERS/$dir"
done
INCLUDES="$INCLUDES -idirafter $HEADERS/posix -idirafter $HEADERS/glibc \
	-idirafter $HEADERS/bsd"

CXXFLAGS="-O2 -Wall -Wno-multichar -std=gnu++17 -fPIC"

# compile <source>: compiles src/<source>.cpp once, prints its object
compile()
{
	object="$OUT/$(basename $1).o"
	if [ ! -e "$object" ] || [ "src/$1.cpp" -nt "$object" ] \
			|| [ -n "$(find src -name '*.h' -newer "$object" | head -1)" ]; then
		echo "CXX src/$1.cpp" >&2
		$CXX $CXXFLAGS $INCLUDES -c "src/$1.cpp" -o "$object"
	fi
	echo "$object"
}

if [ "$1" = catkeys ]; then
	pre="$OUT/RenkuOSTansu.pre"
	: > "$pre"
	for source in $SOURCES; do
		$CXX $CXXFLAGS $INCLUDES -E -DB_COLLECTING_CATKEYS "src/$source.cpp" \
			>> "$pre"
	done
	mkdir -p locales/RenkuOSTansu
	echo "CATKEYS locales/RenkuOSTansu/en.catkeys"
	"$HOST_TOOLS/locale/collectcatkeys" -w -s x-vnd.RenkuOS-Tansu \
		-o locales/RenkuOSTansu/en.catkeys "$pre"
	rm -f "$pre"
	exit 0
fi

objects=""
for source in $SOURCES; do
	objects="$objects $(compile $source)"
done

echo "LINK RenkuOSTansu"
$CXX -o "$OUT/RenkuOSTansu" -nostdlib -Wl,--no-undefined -L"$OUT/lib" \
	-L"$DEVELOP/lib" \
	"$DEVELOP/lib/crti.o" "$($CXX -print-file-name=crtbeginS.o)" \
	"$DEVELOP/lib/start_dyn.o" "$DEVELOP/lib/init_term_dyn.o" \
	$objects -lbe -ltranslation -llocalestub -lstdc++ -lgcc_s -lroot \
	"$($CXX -print-file-name=crtendS.o)" "$DEVELOP/lib/crtn.o"

echo "RC resources/RenkuOSTansu.rdef"
"$HOST_TOOLS/rc/rc" -o "$OUT/RenkuOSTansu.rsrc" resources/RenkuOSTansu.rdef
"$HOST_TOOLS/xres" -o "$OUT/RenkuOSTansu" "$OUT/RenkuOSTansu.rsrc"
"$HOST_TOOLS/mimeset" -f --mimedb "$GEN/objects/common/data/mime_db/mime_db" \
	"$OUT/RenkuOSTansu"

rm -rf "$OUT/catalogs"
mkdir -p "$OUT/catalogs/x-vnd.RenkuOS-Tansu"
for keys in locales/RenkuOSTansu/*.catkeys; do
	[ -e "$keys" ] || continue
	language=$(basename "$keys" .catkeys)
	echo "CATALOG x-vnd.RenkuOS-Tansu/$language.catalog"
	"$HOST_TOOLS/locale/linkcatkeys" -l "$language" -s x-vnd.RenkuOS-Tansu \
		-o "$OUT/catalogs/x-vnd.RenkuOS-Tansu/$language.catalog" "$keys"
done

echo "Built $OUT/RenkuOSTansu"

[ "$1" = package ] || exit 0

# The package, laid out as it's installed: RenkuOS Tansu in apps, linked into
# Deskbar's Applications menu, and its catalogs.
read VERSION REVISION < packaging/VERSION
STAGE="$OUT/package"
rm -rf "$STAGE"
mkdir -p "$STAGE/apps" "$STAGE/data/deskbar/menu/Applications"
cp -p "$OUT/RenkuOSTansu" "$STAGE/apps/RenkuOS Tansu"
ln -s "../../../../apps/RenkuOS Tansu" \
	"$STAGE/data/deskbar/menu/Applications/RenkuOS Tansu"
mkdir -p "$STAGE/data/locale"
cp -R "$OUT/catalogs" "$STAGE/data/locale/catalogs"
sed -e "s/@VERSION@/$VERSION/g" -e "s/@REVISION@/$REVISION/g" \
	packaging/renkuos_tansu.PackageInfo > "$STAGE/.PackageInfo"

PACKAGE="$OUT/renkuos_tansu-$VERSION-$REVISION-x86_64.hpkg"
rm -f "$PACKAGE"
echo "PACKAGE $(basename "$PACKAGE")"
"$HOST_TOOLS/package/package" create -C "$STAGE" "$PACKAGE"
echo "Built $PACKAGE"

#!/bin/sh
# SPDX-License-Identifier: MIT
#
# Installs RenkuOS Tansu for the current user on RenkuOS: the app in
# ~/config/non-packaged/apps, listed in Deskbar's Applications menu, and its
# catalogs from the catkeys in locales/.
#
# Builds with the makefile-engine first unless given a prebuilt binary:
#   ./install.sh [RenkuOSTansu]

set -e
cd "$(dirname "$0")"

if [ $# -eq 1 ]; then
	FILES=$1
else
	make
	FILES=$(ls -d objects.*-release/RenkuOSTansu | head -1)
fi

NONPACKAGED=$(finddir B_USER_NONPACKAGED_DIRECTORY)
CATALOGS=$NONPACKAGED/data/locale/catalogs/x-vnd.RenkuOS-Tansu

mkdir -p "$NONPACKAGED/apps" "$NONPACKAGED/data/deskbar/menu/Applications" \
	"$CATALOGS"
copyattr -d "$FILES" "$NONPACKAGED/apps/RenkuOS Tansu"
ln -sf "$NONPACKAGED/apps/RenkuOS Tansu" \
	"$NONPACKAGED/data/deskbar/menu/Applications/RenkuOS Tansu"

for keys in locales/RenkuOSTansu/*.catkeys; do
	language=$(basename "$keys" .catkeys)
	linkcatkeys -l "$language" -s x-vnd.RenkuOS-Tansu \
		-o "$CATALOGS/$language.catalog" "$keys"
done

echo "Installed RenkuOS Tansu in $NONPACKAGED/apps"

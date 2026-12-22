#!/bin/sh
# SPDX-License-Identifier: MIT
#
# Installs Tansu for the current user on RenkuOS: the app in
# ~/config/non-packaged/apps, listed in Deskbar's Applications menu, and its
# catalogs from the catkeys in locales/.
#
# Builds with the makefile-engine first unless given a prebuilt binary:
#   ./install.sh [Tansu]

set -e
cd "$(dirname "$0")"

if [ $# -eq 1 ]; then
	FILES=$1
else
	make
	FILES=$(ls -d objects.*-release/Tansu | head -1)
fi

NONPACKAGED=$(finddir B_USER_NONPACKAGED_DIRECTORY)
CATALOGS=$NONPACKAGED/data/locale/catalogs/x-vnd.RenkuOS-Tansu

mkdir -p "$NONPACKAGED/apps" "$NONPACKAGED/data/deskbar/menu/Applications" \
	"$CATALOGS"
copyattr -d "$FILES" "$NONPACKAGED/apps/Tansu"
ln -sf "$NONPACKAGED/apps/Tansu" \
	"$NONPACKAGED/data/deskbar/menu/Applications/Tansu"

for keys in locales/Tansu/*.catkeys; do
	language=$(basename "$keys" .catkeys)
	linkcatkeys -l "$language" -s x-vnd.RenkuOS-Tansu \
		-o "$CATALOGS/$language.catalog" "$keys"
done

echo "Installed Tansu in $NONPACKAGED/apps"

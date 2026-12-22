#!/bin/sh
# SPDX-License-Identifier: MIT
#
# Installs Renku Tansu for the current user on RenkuOS: the app in
# ~/config/non-packaged/apps, listed in Deskbar's Applications menu, and its
# catalogs from the catkeys in locales/.
#
# Builds with the makefile-engine first unless given a prebuilt binary:
#   ./install.sh [RenkuTansu]

set -e
cd "$(dirname "$0")"

if [ $# -eq 1 ]; then
	FILES=$1
else
	make
	FILES=$(ls -d objects.*-release/RenkuTansu | head -1)
fi

NONPACKAGED=$(finddir B_USER_NONPACKAGED_DIRECTORY)
CATALOGS=$NONPACKAGED/data/locale/catalogs/x-vnd.Renku-Tansu

mkdir -p "$NONPACKAGED/apps" "$NONPACKAGED/data/deskbar/menu/Applications" \
	"$CATALOGS"
copyattr -d "$FILES" "$NONPACKAGED/apps/Renku Tansu"
ln -sf "$NONPACKAGED/apps/Renku Tansu" \
	"$NONPACKAGED/data/deskbar/menu/Applications/Renku Tansu"

for keys in locales/RenkuTansu/*.catkeys; do
	language=$(basename "$keys" .catkeys)
	linkcatkeys -l "$language" -s x-vnd.Renku-Tansu \
		-o "$CATALOGS/$language.catalog" "$keys"
done

echo "Installed Renku Tansu in $NONPACKAGED/apps"

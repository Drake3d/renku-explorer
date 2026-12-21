#!/bin/sh
# SPDX-License-Identifier: MIT
#
# Installs Renku Kura for the current user on RenkuOS: the app in
# ~/config/non-packaged/apps, listed in Deskbar's Applications menu, and its
# catalogs from the catkeys in locales/.
#
# Builds with the makefile-engine first unless given a prebuilt binary:
#   ./install.sh [RenkuKura]

set -e
cd "$(dirname "$0")"

if [ $# -eq 1 ]; then
	FILES=$1
else
	make
	FILES=$(ls -d objects.*-release/RenkuKura | head -1)
fi

NONPACKAGED=$(finddir B_USER_NONPACKAGED_DIRECTORY)
CATALOGS=$NONPACKAGED/data/locale/catalogs/x-vnd.Renku-Kura

mkdir -p "$NONPACKAGED/apps" "$NONPACKAGED/data/deskbar/menu/Applications" \
	"$CATALOGS"
copyattr -d "$FILES" "$NONPACKAGED/apps/Renku Kura"
ln -sf "$NONPACKAGED/apps/Renku Kura" \
	"$NONPACKAGED/data/deskbar/menu/Applications/Renku Kura"

for keys in locales/RenkuKura/*.catkeys; do
	language=$(basename "$keys" .catkeys)
	linkcatkeys -l "$language" -s x-vnd.Renku-Kura \
		-o "$CATALOGS/$language.catalog" "$keys"
done

echo "Installed Renku Kura in $NONPACKAGED/apps"

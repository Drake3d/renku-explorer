#!/bin/sh
# SPDX-License-Identifier: MIT
#
# Installs Renku Explorer for the current user on RenkuOS: the app in
# ~/config/non-packaged/apps, listed in Deskbar's Applications menu, and its
# catalogs from the catkeys in locales/.
#
# Builds with the makefile-engine first unless given a prebuilt binary:
#   ./install.sh [RenkuExplorer]

set -e
cd "$(dirname "$0")"

if [ $# -eq 1 ]; then
	FILES=$1
else
	make
	FILES=$(ls -d objects.*-release/RenkuExplorer | head -1)
fi

NONPACKAGED=$(finddir B_USER_NONPACKAGED_DIRECTORY)
CATALOGS=$NONPACKAGED/data/locale/catalogs/x-vnd.Renku-Explorer

mkdir -p "$NONPACKAGED/apps" "$NONPACKAGED/data/deskbar/menu/Applications" \
	"$CATALOGS"
copyattr -d "$FILES" "$NONPACKAGED/apps/Renku Explorer"
ln -sf "$NONPACKAGED/apps/Renku Explorer" \
	"$NONPACKAGED/data/deskbar/menu/Applications/Renku Explorer"

for keys in locales/RenkuExplorer/*.catkeys; do
	language=$(basename "$keys" .catkeys)
	linkcatkeys -l "$language" -s x-vnd.Renku-Explorer \
		-o "$CATALOGS/$language.catalog" "$keys"
done

echo "Installed Renku Explorer in $NONPACKAGED/apps"

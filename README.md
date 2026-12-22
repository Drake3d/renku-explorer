# RenkuOS Tansu

*Tansu* (箪笥) is Japanese for a chest of drawers. It was called Renku Explorer
up to 0.1.0 alpha 2, Renku Kura up to alpha 4 and Renku Tansu up to alpha 6,
and it keeps the settings from those names.

A modern file explorer for RenkuOS: one window with a sidebar, tabs,
breadcrumbs, search, icon and list views, and a preview of the selected file.
It runs alongside Tracker, which keeps the desktop.

![RenkuOS Tansu showing a folder of pictures, with a preview of the selected one](docs/screenshots/pictures-preview.png)

- **Sidebar**: Home, Desktop, Applications, your favorite folders, the Trash
  and every mounted volume. Drop folders below the items to add them to the
  favorites; right-click one to remove it. Right-click a volume to unmount it,
  or the Trash to empty it. Drop files on an item to move them there.
- **Breadcrumbs**: click a folder in the path to go there, or drop files on
  it. Click the empty part of the bar, or press Command-L, to type a path;
  `~` means your home folder.
- **Tabs**: Command-T opens one, Command-W closes it, and middle-clicking a
  folder opens it in a new tab. The tab bar shows only when there's more than
  one tab.
- **Search**: typing in the search field filters the current folder as you
  type (Command-F).
- **Icons and list**: switch with the toolbar or Command-1 and Command-2. The
  list sorts by name, date modified, size or kind; click a column title, and
  again to reverse it. Folders always come first, and names sort the way
  people read them ("File 9" before "File 10").
- **Preview**: the selected file's icon, or a thumbnail for pictures, with
  its kind, size, dates and location, and the start of text files
  (Command-I shows or hides it).
- **File operations**: cut, copy and paste (Command-X, C, V), rename in place
  (F2), new folder (Shift-Command-N), move to Trash (Delete), and in the Trash
  restore and delete permanently. Drag files to move them within a volume or
  copy them across volumes; hold Option to always copy. Copying and moving run
  in the background and never overwrite: a name that's taken gets " copy"
  added. Trashed items remember where they came from, so Tracker can restore
  them too.

The view, the sort order, the window's size and position and the favorites are
kept in `~/config/settings/RenkuOS Tansu`.

## Screenshots

| Icon view | Tabs and text preview | Search |
|---|---|---|
| ![The Applications folder in the icon view](docs/screenshots/icon-view.png) | ![Two tabs, with a text file's start shown in the preview](docs/screenshots/tabs-text-preview.png) | ![Typing "media" filters the folder to two apps](docs/screenshots/search.png) |

## Installing

Download the `.hpkg` from the
[latest release](https://github.com/Drake3d/renkuos-tansu/releases), then in
Terminal:

```sh
pkgman install -H renkuos_tansu-*.hpkg
```

`-H` installs it for your user, in `~/config/packages`, and replaces Renku
Tansu, Renku Kura or Renku Explorer if you had an alpha of any of them. RenkuOS Tansu then appears in Deskbar's
Applications menu. To remove it: `pkgman uninstall -H renkuos_tansu`.

## Building

On RenkuOS, with the makefile-engine:

```sh
make
./install.sh
```

On another host with a RenkuOS build tree (set `RENKU_SOURCE`, default
`../Source`), `./build.sh` cross-compiles `objects/RenkuOSTansu`, `./build.sh package`
also makes `objects/renkuos_tansu-*.hpkg`, and `./build.sh catkeys` updates
`locales/RenkuOSTansu/en.catkeys`. `./test-in-vm.sh` builds it, installs it in the
RenkuOS VM to open at login, and starts the VM.

The icon is drawn in code by `resources/icons/make_icon.py`.

## License

MIT; see `LICENSE`. `build.sh` and `resources/icons/hvif.py` come from Dock
(github.com/Drake3d/renku-dock), by the same authors under the same license.

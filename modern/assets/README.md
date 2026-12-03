# Assets

Files the modern ViewTouch builds into the program (as Qt resources):

- `fonts/` – DejaVu Sans and Sans Bold (https://dejavu-fonts.github.io), under the free DejaVu / Bitstream Vera font license, which allows embedding and redistribution.
- `textures/` – the classic ViewTouch button textures (XPM), from ViewTouch itself (GPL, see LICENSE).
- `images/burger.png` – a sample menu picture, from ViewTouch itself.
- `icons/` – the screens' icons, from Lucide (https://lucide.dev), under the ISC license (`icons/LICENSE`). `python3 tools/icons.py` turns them into `ui/qml/IconPaths.js` (drawn by `Icon.qml`) and `layout/icon_names.hh` (the page editor's choices); to add one, copy its SVG from the `lucide-static` package into `icons/` and run it.

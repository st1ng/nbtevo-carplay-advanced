---
name: hmi-menu
description: Add, change, move or remove rows of the "CarPlay Advanced Settings" iDrive menu (checkboxes, submenus, radio groups, action buttons, labels). Use whenever plugin/CarPlayMenu.xml, src/texts.py or the menu handlers in src/cpm.cpp (g_options, kSens, appOnInit, toggle, applyAtStart) change.
---

# The CarPlay Advanced Settings menu

The menu has three halves that must agree, and nothing at build time checks them for you. A mismatch shows up in the car as a dead
row, a checkbox that never ticks, or an empty label:

| Half | File | Holds |
|---|---|---|
| RHMI description | `plugin/CarPlayMenu.xml` (committed as is, not generated) | actions, models, hmiStates (pages) and their components |
| Texts | `src/texts.py` -> `plugin/CarPlayMenu_ALL_Texts.zip` (by `build.sh`) | `textId -> English`, the same text in every HMI language |
| Images | `src/menu_icon.png` -> `plugin/CarPlayMenu_ALL_Images.zip` (`IMAGES` in `texts.py`, `tools/menu_icon.py` draws it) | `imageId -> png`; the entry row's icon is `imageIdModel` 153 (`imageId` 56001) on the `entryButton`'s `imageModel` |
| Behaviour | `src/cpm.cpp` | handlers (`addHandler(actionId)`), models (`updateModel(modelId, bool)`), switch files |

Always finish with:

```bash
python3 .claude/skills/hmi-menu/check_menu.py     # prints the tree, the ids in use and the first free one; exit 1 on a mismatch
./build.sh && python3 -m unittest discover -s tests
```

## How the XML works

- `pluginApp applicationType="Custom" insertStateID="20" insertAfterFocusID="8195"`: the entry row goes into the Media/Radio list
  (`ST_Ent_Selection`, state 20) right after "Now playing in Apple CarPlay" (focus 8195). `entryButton` (id 1, model 10) has the
  `combinedAction` 2 = `raAction` 3 (no handler needed) + `hmiAction` 4 -> the plugin's first page, hmiState 20.
- **Every id is unique across the whole app**: actions, models, hmiStates and components (and the entry button) share one
  number space. `check_menu.py` prints the ids in use and the first free one. Never reuse or renumber an existing id: the ids of
  options are also in `cpm.cpp`.
- Actions: `raAction` (a callback to the plugin: `addHandler`), `hmiAction target="<state>"` (opens a page; no code),
  `combinedAction`.
- Models: `textIdModel textId="<n>"` (a label from `texts.py`), `raBoolModel` (a tick the plugin sets with `updateModel`).
- Components, inside `<hmiState><components>`, in display order:

| Component | `action` | `model` | `textModel` | Use |
|---|---|---|---|---|
| `checkbox` | raAction | raBoolModel | textIdModel (the label) | an on/off option |
| `radiobutton` | raAction | raBoolModel | textIdModel | one of a group; the plugin ticks one and clears the others itself |
| `button` | hmiAction (submenu) or raAction (command) | textIdModel (the label) | - | a submenu or a command like "Restart to apply" |

  Keep `text=""` on components (the label comes from the model). An `hmiState` has `text` and `textModel` for its title.
- BACK returns to the parent page by itself; there is no back wiring.
- Events: `<events>` holds HMI-side actions the plugin fires with `g_app->triggerEvent(id)` (a `kEvt...` constant in cpm.cpp).
  `<focusEvent id="152" targetModel="151"/>` with `<raIntModel id="151" modelType="NativeStateID" value="3"/>` sends the HMI to
  native state 3 (the home screen); "Restart CarPlay" fires it (issue #51). Events and their models count in the id space.

## Editing as JSON, and the web page (`tools/menu_json.py`)

```bash
python3 tools/menu_json.py to-json -o menu.json          # XML + texts.py (+ notes from cpm.cpp) -> JSON
python3 tools/menu_json.py html [menu.json]              # out/menu.html: preview like the head unit, page tree, editor, "Download JSON"
python3 tools/menu_json.py from-json menu.json --texts   # -> plugin/CarPlayMenu.xml, TEXTS of src/texts.py
python3 tools/menu_images.py                             # redraws the row icons and preview pictures (src/menu_images/, Pillow)
```

Rows and pages without ids (added in the page or by hand) get the first free ids; a row without `textId` gets the next free text
(an existing text with the same label is shared). `"description"` on a checkbox, radio button or button is the text on the right
of the screen while the row has the focus (tilting right opens it as a full page): from-json writes it as a preview page (one
label: not selectable, 560 x 620 at 0,0, `DESCRIPTION_PROPS`) and a
`raPreviewModel`, to-json folds it back. `"picture": <imageId>` next to a description puts that picture under the text
(`PICTURE_TEXT_PROPS`: 560 x 210, three lines of about 30 characters in the preview, whole words, so under about 65 characters
in English; `PICTURE_PROPS`: a 549 x 272 picture in a 549 x 190 box at 0,220).
`"icon": <imageId>` on a button is its row icon (`iconModel` the imageIdModel). Every imageId must be in `IMAGES` (`texts.py`),
`check_menu.py` says when not.
There is one menu for both installs (since 1.6.0; the HUD-only install had its own XML, cut by build.sh): the rows a car cannot
use are hidden at runtime, not left out of the XML (see "Rows the car cannot use" below).
Other components and attributes are kept as they are (`otherModels`, `otherActions`,
`"raw"` rows). The XML comes back in a canonical order (actions and models in menu order, the tree comment redrawn). It does not
write `cpm.cpp`: run `check_menu.py` after it for the handlers a new row still needs. `tests/test_menu_json.py`.

## More than checkboxes (HmiMain3D strings, BMW's plugin XMLs, NBT-AAD; seen in IDEmu MINI 1703 on 2026-12-10, not yet on the car)

| Feature | XML | Notes |
|---|---|---|
| Text or picture on the right for the focused row | `previewModel="P"` on a `checkbox`/`radiobutton`/`button`/`entryButton`; `<raPreviewModel id="P" modelType="StatePreview" previewState="S"/>`; state S holds a `label` (text), an `image` (properties 9/10/20/21), or both | Works on checkboxes, radio buttons, buttons and the entry row: the preview shows the page's title (grey caps) and content, with a `>` arrow; tilting right opens the page itself. A label without size and position (9/10/20/21) is one cut line; with 560 x 620 at 0,0 it wraps (8 lines fit). The preview draws the page at about 0.615 from its left edge (a 549 wide picture is 338 px there); an image keeps its aspect inside its box. The full page draws it 1:1 from y 58, so on the MINI's 480 lines a 549 x 484 picture runs off the bottom: text on top in a 210 high box (three lines; 100 showed only the first line in the preview, 160 two, and words wrap whole so a 63 character text can take three) + the picture in a 190 high box at y 220 fits both (IDEmu 2026-12-11). Pictures need `ImageDBFile` in the manifest: without it they and the row icons are silently missing. The entry row without a previewModel previews the plugin's first page by itself. `ContentPreview` showed nothing (probably needs data from the plugin). A `\n` in a text ends the line there |
| Row icon | `imageModel="M"` on `button` / `entryButton` (`<imageIdModel id="M" imageId="..."/>`, the png in `IMAGES`) | 63 x 54 RGBA, white glyph on transparent, about 40 px of glyph (factory icons and NBT-AAD's). BMW's XMLs never put one on a checkbox. Seen on the entry row and a button, next to the factory icons |
| Separator line | `<separator id=".."/>` | no action, no model; drawn as the list's own divider |
| Text row | `<label id=".." model="M">` with `textIdModel` (fixed) or `raDataModel modelType="Richtext"` (set by the plugin) | property 2 = false: not selectable, drawn in blue |
| Properties | `<properties><property id="N" value=".."/></properties>` in a component or state | 1 ENABLED (false = greyed out, seen), 2 SELECTABLE, 3 VISIBLE, 9 WIDTH, 10 HEIGHT, 20 POSITION_X, 21 POSITION_Y, 24 table type (state, 3), 55 UUID (entry: lets a favourite key store it) |
| Two-column page | `<layoutGroups><layoutGroup name="List" width="700"/></layoutGroups>` in the state, then a label/image placed at x 720 | seen: list on the left, the label wraps in its 520 x 360 box at 720,96 |
| Focus callback | `selectAction="A"` (an raAction) on a button | runs when the row gets the focus: update a label's model there |
| Also parsed | `list` + `raListModel`, `gauge` + `raGaugeModel`, `input`, `popupHmiState` + `popupEvent`, `toolbarHmiState`, `statusbarEvent`, `notificationEvent` | popups may need a certificate ("RHMI popup not allowed") |

## Layout rules (the 2026-12-10 / 12-11 clean-up)

- Root: the main switch (Full-screen CarPlay), then the directions group (Turn arrows >, HUD and cluster map (beta) >), then the
  set-up group (Car and HUD type, iDrive controller), then the two restarts; separators between the groups. A feature's own
  on/off row goes at the top of its page, not on the root; its settings under it, greyed while it is off (`rowsEnable` in
  cpm.cpp: `arrowGate`, `mapGate`). Icons only on buttons (one drawing style, `tools/menu_images.py`).
- A feature with several exclusive places is one opt-in checkbox plus radio buttons under a header, not several checkboxes
  (the map page: "Use map or turn card" + Show: Map in HUD / Map in cluster / Turn card in HUD). While the opt-in is off the
  rows it governs are greyed: `PluginApp::setProperty(component, 1, Parcel(bool))` (`mapGate` in cpm.cpp; property 1 = ENABLED).
  Greyed rows still take the focus and show their description, so say in the opt-in's description that they are greyed.
- Labels say what the row is, without "CarPlay" (the whole menu is CarPlay) and without "Enable" on checkboxes.
- Every option has a description: what it does for the driver, then "Applies after a restart." when it does (rows that work in a HUD-only
  install apply there at the next CarPlay connection, so the text does not name "Restart to apply"). Plain ASCII, short: at most about 175 characters,
  65 with a picture.
- Rows the car cannot use (one menu for both installs, 1.6.0): `rowsForCar` in cpm.cpp hides them once at start with
  `rowsShow` (`setProperty(component, 3, Parcel(bool))`, property 3 = VISIBLE; IDEmu 2026-12-11: the list closes up and the focus
  skips them). The tables: `kRowsFs` (full screen: a known build with the layout), `kRowsPatch` (the knob and touch rows the HMI
  patches need), `kRowsPad` (Touchpad: patched build, or iDrive 6 in a HUD-only install), `kRowsCtl` (iDrive controller > when
  its page is empty). Separators are not merged by the HMI: hide the one that would end up first, last or doubled with its rows.
  A new row that needs the HMI patches goes into `kRowsPatch`; `check_menu.py` checks every id in these tables (and in the
  `k...Gated` ones) is a component. Check a change in IDEmu both ways: with and without `hud_only` in the plugin folder.
- Header labels (property 2 = false, blue) group a long page (the map page: "Show", "Map settings").
- Translations (2026-12-11): `src/menu_texts/<lang>.json` for de, es, fr, it, nl, pt, ru, zh_hans, zh_hant (`texts.py` `FILE_OF`
  maps the HMI's languages to them; en-UK / en-US are `TEXTS`). A new or changed English text needs its id in every file, then the
  English copied into `src/menu_texts/source.json`: `tests/test_menu_texts.py` lists the ids to redo, and checks the lengths
  (labels 30, picture texts 65, descriptions 175; Chinese 15 / 30 / 85) and that CarPlay, iPhone, HUD, MOST, 6WA / 6WB stay.
  English stays plain ASCII; the translations are UTF-8.
- Pictures are diagrams in the head unit's colours: white lights up, grey outlines, CarPlay blue route, orange effect colour.

## How the plugin side works (`src/cpm.cpp`)

- `struct Option { file, action, model, label, on }` and `enum { OPT_FS, ..., OPT_N }` + `Option g_options[OPT_N]`: one row per
  checkbox. `file` is the switch file in `/var/opt/hmi/data/rw/carplaymenu` (present = on; it survives updates and restarts),
  `label` is only for the log.
- `appOnInit` (the replaced vtable slot 22) registers `addHandler(g_options[i].action, stubs[i])` for every option, `kSens[k].action`
  for the radio buttons and `kActRestart` (9), calls the base `onInit`, then `updateModel` for every option model and the radio
  models. **`stubs[]` is in `OPT_` enum order**: a new option needs its stub at the same index.
- Each stub is `bool onX(void *, const bmw::Parcel &) { return toggle(OPT_X); }`. `toggle(i)` flips the switch file and the model
  (`setOpt`), returns at once in safe mode (it only saves), and otherwise applies what can apply at once and logs `<label> -> ON|OFF`,
  adding `(applies after restart)` when it cannot.
- `applyAtStart()` (when the HMI loads the plugin) applies everything that needs a start: HMI patches, hooks, process wrappers,
  links, `carplay.ini` copies. It is skipped in safe mode.
- Radio groups: `struct Level { action, model, value, label }` + `const Level kSens[3]`; `setSens(k)` writes the value file
  (`touchpad_mm`) and calls `updateModel` on all of the group's models (the HMI does not untick the others for a plugin).
  "Turn arrows: Effect colour" (radio buttons on the page since 2026-12-11) is the same with `struct Colour { action, model, index, label, pad }` + `kColours[3]` and
  `setColour(k)` (`hud_colour`).
- Options that need something at boot (a path-manager link before the HMI or Connectivity starts) also need `plugin/boot.sh` to
  read their switch file.
- `loadOptions()` reads the files at start; `menu_v2` shows how an older menu's switches are converted once.

## Recipes

Pick new ids from `check_menu.py`'s "free from N up"; a new text id is the next free key in `texts.py`'s `TEXTS`.

**A new checkbox option**
1. XML: `<raAction id="A"/>` in `<actions>`; `<raBoolModel id="M"/>` and `<textIdModel id="L" textId="T"><synonyms/></textIdModel>`
   in `<models>`; `<checkbox action="A" id="C" model="M" text="" textModel="L"/>` in the page's `<components>` at its place.
2. `texts.py`: `T: 'Label'` (keep the rows grouped in menu order, as the comments there do).
3. `cpm.cpp`: `OPT_NEW` before `OPT_N`; `{ "switch_file", A, M, "Label", false }` at the same index in `g_options`; a stub
   `onNew` and the same index in `appOnInit`'s `stubs[]`; what it does in `applyAtStart()` and in `toggle()` (at once or after
   restart). If it needs a link at boot, the switch in `plugin/boot.sh`.
4. Document the row (AGENTS.md: menu table and "Files on the head unit").

**A new submenu (page)**
1. XML: a new `<hmiState id="S" text="Title" textModel="L"><components>...</components></hmiState>`; in the parent page a
   `<button action="H" id="C" model="L" text=""/>` with `<hmiAction id="H" target="S"/>` in `<actions>`; the title's
   `textIdModel` L.
2. `texts.py`: the title. No code: hmiActions need no handler.

**A radio group** (as Touchpad sensitivity)
1. XML: a page with one `radiobutton` per value (each its own raAction, raBoolModel, textIdModel).
2. `cpm.cpp`: a `Level` table, one stub per value calling a `setX(k)` like `setSens`, register them in `appOnInit`, and tick the
   current one there (`sensLevel` shows a hand-written value as the nearest level).

**A command button** (as Restart to apply): XML `button` with an `raAction` and a `textIdModel`; `cpm.cpp` a constant like
`kActRestart`, a stub, `addHandler` in `appOnInit`. `check_menu.py` expects command actions as `kAct...` constants or the tables;
extend its regexes if you add another kind.

**Rename a label**: only `texts.py` (and the `label` in `g_options` for the log). **Move a row**: move its component element (and
the parent's button for a page); ids stay. **Remove an option**: remove the component, its action and models, the text, the
`OPT_` entry, row, stub and code; keep its switch file name out of reuse (an old file may still be on a car).

## Rules and pitfalls

- Never renumber existing ids or rename existing switch files: cars that update keep their files, and the ids are in two places.
- Handlers run on the HMI's thread: no blocking work in a stub (network, MOST, long file I/O go to threads, as `hud.h` does).
- Behaviour that patches HMI code belongs in `applyAtStart()` behind `g_build` (unknown build = menu only), and must check every
  word (`patchWords`).
- The HMI reads the XML and texts when it starts: menu changes need a restart. On iDrive 6 the HMI instantiates the plugin only
  with A4A / A4A_REMOTE_APPS / REMOTE_HMI / TOUCH_COMMAND coded.
- Texts: plain ASCII is safest; every language gets the English text (`LANGS` in `texts.py`).
- The emulator project (MINIHU) has its own copy of the menu (`src/carplaymenu`, `idemu/plugins/CarPlayMenu`); the copies are not
  synced automatically.

## Checking in the car

Install (`sh carplay-advanced.sh install`), restart, open Media/Radio -> CarPlay Advanced Settings, and walk every page. The plugin
log `/dev/shmem/carplaymenu.log` shows `CarPlayMenu: onInit, handlers registered` at start and `CarPlayMenu: <label> -> ON` for
every tick; a row that logs nothing has an action without a handler (`check_menu.py` would have said so).

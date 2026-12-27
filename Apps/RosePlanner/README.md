# RosePlanner

A native Tactility calendar built around a full-screen, ortholinear 7 × 6 board.

| Month view | Week view | Day view |
|---|---|---|
| ![Month view on the Tab5](docs/month-dark.png) | ![Week view on the Tab5](docs/week-dark.png) | ![Day view on the Tab5](docs/day-dark.png) |

All three screenshots are from the Tab5 with the sample scaffold content. The
three-dot toolbar button opens the view menu (Month view / Week view / Day
view); the check mark shows the active view.

**Status: Stage B.2 — multiple calendars and sync scaffolding.** The month
board, four-hour week board, two-column Day view and Calendars panel are live on
the Tab5. Toolbar navigation, the Month/Week/Day switch, day selection, today
rollover, Notes as a separate item, in-place editing and the rule-based quick-add
field all work, and every change is saved to the local database in the app's
user data directory. The database is now schema version 2: items belong to
calendars, calendars can be local or remote (under an account), and every item
carries sync metadata plus tombstones for deleted synced items. A pure,
host-tested sync planner describes how a CalDAV client will merge remote
collections; the HTTP/DAV transport and account setup UI are the next step.
A fresh install starts with an empty **Personal** calendar; sample content is
not inserted automatically.

## Design

- **Fixed 7 × 6 board.** Every cell has the same width and height. Leading and
  trailing days from the neighbouring months fill the board with dimmed content,
  so navigating between months never reflows the grid.
- **Monday-first.** Weekday order is `Mon Tue Wed Thu Fri Sat Sun`.
- **Weekends by tone.** Both cell tones are derived from the theme's window
  surface, so the board follows the user's theme tint. Saturday and Sunday keep
  that hue family with a different lightness and saturation: lighter and quieter
  in dark mode, deeper and quieter in light mode. The weekend header chips share
  that surface. Event and task colours are not altered on weekends.
- **Events** are solid bars in their palette colour, with near-black or white
  text chosen for contrast.
- **Tasks** use the same colour as a quiet tinted background with a short left
  stripe, a status ring and the theme's ink colour. Completed tasks are dimmed
  and their ring is filled.
- **Notes** are a third item kind, separate from events and tasks. They are
  untimed, have no palette colour, and draw as a neutral ink-tinted bar with a
  muted stripe.
- **Today** is a filled primary-colour pill on the day number. The **selected
  day** has a primary-colour cell outline. Empty days stay quiet.
- **Tap a day to open it.** Tapping any day cell in Month view or Week view
  selects that date and switches straight to Day view. The overflow menu (or
  Today / previous / next from Day view) leads back to the other views.
- **Month overflow.** A day that fits shows all its items as titled bars (up to
  three; two on the Tab5 at default appearance, where a cell measures about
  168 × 97 px). Once a day holds more items than fit, the whole cell switches to
  squares instead of a `+N` count: every item in that day is drawn as a small
  square, with no titled bars. Squares start at the **top-left, right next to
  the day number**, and wrap onto extra rows if a day is very busy: solid for
  events, tinted with a coloured border for tasks (dimmer when done) and neutral
  outlined for notes. Tapping the day opens Day view with the full list.

### Week view

The toolbar's three-dot overflow menu offers **Month view**, **Week view** and
**Day view**, with a check mark on the active choice. Week view reuses the exact
same 7 × 6 geometry and cell size as month view, so the board never changes
shape:

- Columns are Monday to Sunday; the header shows the date (`Mon 21` … `Sun 27`).
- Rows are six four-hour blocks: `00-04`, `04-08`, `08-12`, `12-16`, `16-20`,
  `20-24`.
- Each box lists the items that start in its block, in time order. A block that
  fits shows all its items as titled bars. Once a block holds more items than
  fit as bars, the whole cell switches to squares (all items, no bars), starting
  at the **top-left next to the four-hour slot label** and wrapping onto extra
  rows if needed — the same all-or-nothing square treatment as Month view. The
  sample week (21-27 December 2026) has at most two items per block, so all of
  them show as bars.
- Untimed/all-day items (including notes) fall into the first box (`00-04`) for
  now.
- Today's column header is filled with the primary colour; the selected day's
  column is outlined. Weekend columns keep their tonal treatment.
- Tapping a cell selects that day and opens it straight in Day view.
- Previous/next move one week at a time; Today returns to the current week.

### Day view

Day view splits the content area into two columns:

- **Left — Day / Night hours.** Twelve panels cover the day two hours at a time:
  `00-02`, `02-04`, … `22-24`. Panels in the night band (`00-06` and `18-24`)
  use a deeper, quieter tone derived from the weekday surface; the day band
  (`06-18`) uses the normal cell tone. A legend in the column header spells out
  both bands. On today's date the panel containing the current time gets a
  primary-colour outline. Each panel lists the events and tasks starting in its
  two hours as up to two coloured chips (solid for events, tinted with a dot for
  tasks) plus `+N` when more are hidden.
- **Right — details, Notes and editing.** The **quick-add** field sits at the
  top with a compact plus-only **+** submit button. Below it are the day's
  `Details` heading and the list, which keeps **Scheduled** events and tasks in
  time order and shows **Notes** in their own section underneath, with an editor
  icon, title and the first line of the note text. Untimed events and tasks read
  `Anytime`. Tapping any row opens the in-place editor. A full-width **+ Add**
  button fixed at the bottom of Day view opens the editor for a new item.

The editor replaces the list on the right while it is open:

- Header actions: **Save**, **Cancel**, and **Delete** (existing items only).
- Title field and type chips for **Event**, **Task** and **Note**.
- For events and tasks: a 30-minute time stepper (`- 09:00 +`) and the eight
  palette swatches. Tasks also get a **Completed** toggle.
- A multi-line **Details** field, or **Note text** for notes (notes are not
  scheduled, so they have no time or colour controls).
- Switching type or colour, stepping the time or toggling Completed keeps
  whatever has been typed in the title and notes fields.

Previous/next move one day at a time and Today returns to today. Leaving Day
view or navigating cancels an open editor. Day view is also where a tap on a day
cell in Month or Week view lands; edits and new items are saved to the local
database and shared with the month and week views immediately.

The toolbar's top-left **close** button is only shown in Month and Week views.
In Day view and on the Calendars panel that button becomes a **back arrow**,
returning to the Month or Week view you came from instead of closing the app.

### Quick add

The quick-add field at the top of Day view turns one natural-language phrase
into the same item draft the editor uses. The parser (`main/Source/QuickAdd.*`)
is plain rule-based C++ with no LVGL or network dependencies, so it runs
instantly on-device and is covered by the host tests.

| Phrase | Result |
|---|---|
| `Lunch with Sam Friday 1pm` | Event “Lunch with Sam” on the next Friday at 13:00 |
| `pay rent tomorrow` | Task “Pay rent” tomorrow, untimed (leading action verb) |
| `note: party checklist` | Note “Party checklist” on the selected day, listed under Notes |
| `Dentist Thu 8am !teal` | Event “Dentist” next Thursday at 08:00 in the Teal swatch |
| `Dinner tonight` | Event “Dinner” today at 20:00 |
| `Standup at 14` / `Standup 14:30` | Event at 14:00 / 14:30 |
| `Call mom next friday` | Task next Friday (a week after the coming Friday), untimed |
| `Trip 26 Dec 2027` / `Trip 2027-12-26` / `Trip 26/12/2027` | Event on that date |
| `Yoga this Friday at 07:30` / `Lunch at noon` | Event with that time |

Rules, in short:

- **Prefixes** (case-insensitive): `note:`, `task:`, `todo:` or `event:` set the
  kind explicitly and are removed from the title. Without a prefix, a leading
  action verb (`pay`, `buy`, `call`, `send`, `email`, `fix`, `clean`, `order`,
  `renew`, `submit`, `return`, `water`, `remind`, `finish`, `print`, `reply`,
  `cancel`, `reserve`, `prepare`, `tidy`, `wash`, `charge`, `schedule`) makes a
  Task; everything else is an Event.
- **Times**: `8am`, `8:30 pm`, `20:30`, `at 14`, `noon`, `midnight`, `morning`
  (09:00), `afternoon` (14:00), `evening` (19:00), `tonight` (today 20:00). A
  concrete time beats a vague word, so `Morning run 7am` keeps “Morning run” and
  uses 07:00.
- **Dates**: `today`, `tomorrow`/`tmr`, weekday names (`fri`, `friday`, …),
  `this friday`, `next friday` (adds a week), `26 Dec`, `Dec 26`,
  `26 December 2027`, `2026-12-26`, `26/12`, `26/12/2027`. Relative dates
  resolve against today; `26 Dec` without a year uses the current year. Invalid
  dates stay in the title.
- **Colours**: trailing `!blue`, `!teal`, `!green`, `!amber`, `!orange`,
  `!rose`, `!violet`, `!slate` (plus `!red`, `!yellow`, `!purple`, `!gray`,
  `!cyan` aliases). Notes ignore colours.
- Events and tasks without a time are untimed (`Anytime`); notes are always
  untimed. With no date in the phrase the item lands on the day currently shown
  in Day view. If the phrase names a different day, the app follows it there so
  the new item is visible immediately.

The title and navigation live in the native Tactility toolbar, so the board
itself uses the entire content area. The standard side status strip remains.

## Storage

RosePlanner keeps its data in a single UTF-8 text database in the app's user
data directory (resolved with `app_paths_get_user_data_directory`, which
survives OS upgrades):

```
planner.db        the database (versioned, line-based format)
planner.db.tmp    temporary file while a save is in progress
planner.db.bak    an unreadable database moved aside for recovery
```

On the Tab5 the root is `/sdcard/tactility/appdata/com.oneill.roseplanner/`.

- **Load and first run.** The database is loaded once when the window is
  created. If `planner.db` does not exist yet, the app creates an empty database
  containing only the default `Personal` calendar and saves it (`seeded: 1`), so
  a fresh install is ready for real use. Sample items are never inserted
  automatically; every month, week and Day view reads only stored items, and a
  day with no stored items is simply empty.
- **Saving.** Editor Save/Delete and quick add update the in-memory item cache
  and immediately write the whole database. Each item carries a stable numeric
  `id` from `next_id`, plus `created` and `modified` timestamps, so later sync
  can address items reliably. Writes go to `planner.db.tmp`, are flushed, and
  only then replace `planner.db`, so a full disk or power loss cannot leave a
  half-written database. A failed write is logged and the app keeps working in
  memory.
- **Recovery.** A file that cannot be read, is larger than 512 KiB, or has no
  supported version header is renamed to `planner.db.bak` rather than being
  overwritten; the app then starts a fresh empty database. If the filesystem
  itself is unavailable, the app falls back to a session-only empty planner.
- **Format (schema version 2).** One record per line, easy to inspect or copy
  off the device:

  ```text
  version: 2
  seeded: 1
  next_id: 12
  next_account_id: 1
  next_calendar_id: 2
  calendar: 1|0|Personal|0|1|0||||0
  item: 2026-12-26|3|event|5|0|510|1798329600|1798329600|1|||0|0|0|Lunch with Sam|Notes line 1\nLine 2
  ```

  - `calendar: id|accountId|name|color|visible|readOnly|remoteUrl|syncToken|ctag|lastSync`
    — `accountId` is `0` for a local calendar; remote fields are empty for local
    calendars and are the scaffolding for CalDAV collections.
  - `item: date|id|kind|color|done|start|created|modified|calendarId|uid|etag|syncedModified|remoteModified|dirty|title|notes`
    — `uid`/`etag` are empty for local or not-yet-uploaded items; `dirty` marks
    local changes waiting for upload.
  - `account: id|name|serverUrl|username` — accounts exist for remote calendars;
    passwords are never written to `planner.db` (they belong in Preferences).
  - `deleted: date|calendarId|uid|etag` — tombstones for locally deleted synced
    items, waiting for the remote DELETE.
  - `kind` is `event`, `task` or `note`; `start` is minutes since midnight or
    `-1` for untimed items. In text fields, `\`, `|`, newline and carriage
    return are escaped as `\\`, `\p`, `\n`, `\r`, so notes may span any number
    of lines.
  - **Migration.** Version 1 files are upgraded in memory when read: a default
    local “Personal” calendar is created, every item moves into it with empty
    sync metadata, and the next save writes version 2. Version 2 files are
    upgraded the same way; malformed record lines are skipped; unknown top-level
    lines are kept verbatim so a newer version's fields survive a rewrite.
  - **Integrity.** Missing, zero or duplicate item ids are repaired with fresh
    ids without renumbering valid items; orphaned calendar references point at
    Personal; `next_*` counters are raised above every stored id.

## Calendars and sync scaffolding

![Calendars panel on the Tab5](docs/calendars-dark.png)

The toolbar's overflow menu now ends with **Calendars**, a panel that manages
the collections items belong to:

- Every calendar shows its colour swatch, name, origin (`Local calendar` or an
  account name with read-only / CalDAV tags), item count and a **Hide**/**Show**
  button. Hidden calendars disappear from Month, Week and Day view immediately
  (the board simply shows the remaining calendars).
- **+ Add** creates a new visible local calendar (`Calendar 2`, `Calendar 3`, …
  with cycling palette colours). Empty non-default local calendars get a
  **Delete** button; Personal cannot be deleted and non-empty calendars must be
  emptied first.
- New items from the editor or quick add go to the **first visible calendar**.
  Each stored item therefore has a `calendarId`; existing items keep theirs.
- The database already understands accounts and remote (CalDAV) calendars
  (`accountId != 0`, collection URL, sync token, CTag, last sync time,
  read-only flag) so a sync client can add collections without another schema
  change.

`main/Source/PlannerSync.*` is the transport-independent half of sync, with no
network code, covered by host tests:

- `PlannerRemoteItem` is what a CalDAV client produces for one collection
  (`dateKey`, `uid`, `etag`, `modified`, parsed item fields).
- `planCalendarSync(calendarId, local, tombstones, remote, now, readOnly, nextId)`
  returns a `PlannerSyncPlan`:
  - new local items (no `uid`) become **uploads** (`rp-<calendar>-<id>` UID, empty
    base ETag → `If-None-Match: *`);
  - clean items follow remote changes (ETag comparison) and keep their local id;
  - dirty items with no remote change upload on top of the current ETag;
  - dirty items colliding with a remote change count as a conflict; the newer
    `modified` wins (a tie goes to the remote), and a remote win clears `dirty`;
  - a remote deletion drops a clean item, but a dirty item modified after its
    last sync is uploaded again (resurrected with `If-None-Match: *`);
  - tombstones become remote deletes, or stay pending on read-only calendars;
  - unknown remote items are inserted as clean local items with fresh ids;
  - read-only calendars never upload or delete, they only follow the remote.
- `collectCalendarItems()` flattens one calendar's stored items and
  `applySyncPlan()` writes a plan's resulting local items and pending tombstones
  back into the database without touching other calendars.

Deleting a synced item in Day view records a tombstone instead of forgetting its
`uid`. Saving an edit to an item with a `uid`, or adding an item in a remote
calendar, marks it `dirty`. Wiring `PlannerSync` to a real CalDAV/CardDAV client
(discovery, account setup with credentials in Preferences, background sync task,
recurrence expansion) is the next stage; CardDAV contacts will be a separate
service that only feeds attendees and derived birthday entries.

## Code map

| File | Responsibility |
|---|---|
| `main/Source/RosePlannerApp.cpp` | Window widgets, toolbar, month/week board, Day view, Calendars panel, in-place editor, quick-add submission, storage wiring |
| `main/Source/RosePlannerApp.h` | Shared context: view, selected date, database, store, editor state |
| `main/Source/BoardMath.*` | Pure 7 × 6 geometry, bar-fit calculation, four-hour week slots and two-hour Day panels |
| `main/Source/Date.*` | Pure local-date helpers, Monday-first grid start, week/day titles, local time helpers |
| `main/Source/Palette.*` | Palette, readable ink, theme-derived weekday/weekend/night surfaces |
| `main/Source/ColorMath.*` | Pure HSL/Lab-style contrast and tone-shift helpers |
| `main/Source/DemoData.*` | Deterministic sample month fixture used by host tests and documentation screenshots; not seeded into the app |
| `main/Source/QuickAdd.*` | Pure rule-based natural-language parser for the quick-add field |
| `main/Source/PlannerData.*` | Pure database model (accounts, calendars, items, tombstones), versioned format, v1→v2 migration, parser and sample-data seeding helper for tests |
| `main/Source/PlannerStore.*` | User-data-directory database file: load, atomic save, corrupt-file preservation |
| `main/Source/PlannerSync.*` | Pure per-calendar sync planner (pull/push/conflict/delete rules) and plan application; no network I/O |
| `tests/board_test.cpp` | Host tests for dates, geometry, Day panels, week buckets, colours, sample ordering, quick add, storage/migration, sample-fixture seeding and the sync planner |

`DemoData` supplies the deterministic sample month (events, open tasks, notes,
completed tasks and overflow) used by the host tests and the documentation
screenshots; the app itself no longer seeds it, so a fresh install opens on an
empty Personal calendar ready for real items. The UI reads and edits the shared
database, which is backed by `PlannerStore`, so a change in Day view shows up
immediately in Month and Week view and survives closing the app. Calendars
filter those views by visibility.

## Build and run

Requires the Tactility build tooling and ESP-IDF v6.1 exported in the shell.

```sh
source ~/.espressif/v6.1/esp-idf/export.sh
./tt app build --path Apps/RosePlanner -a esp32p4
./tt app install Apps/RosePlanner/build/com.oneill.roseplanner.app --host tarden.local
./tt app run --path Apps/RosePlanner --host tarden.local
```

## Tests

The date, geometry, colour, sample-data, two-hour panel and quick-add parser
logic has no LVGL dependency and runs on the host:

```sh
Apps/RosePlanner/tests/run.sh
```

`tests/board_test.cpp` covers dates and titles, the 7 × 6 geometry, week slots,
the twelve two-hour Day panels and Day/Night bands, palette contrast and night
tone, sample ordering with Notes, the quick-add grammar (prefixes, verbs, times,
relative and explicit dates, colours and invalid input), storage (database
round trips with escaped multi-line text, accounts/calendars/tombstones, version
rejection, malformed-line tolerance, id repair, unknown-line preservation,
v1→v2 migration, calendar helpers and the sample-fixture seeding helper), and the sync planner
(new remote items, initial uploads, clean pulls, remote moves, dirty uploads,
conflicts both ways, read-only calendars, remote deletes and resurrections,
tombstones, duplicate/empty remote UIDs, and `applySyncPlan` across two
calendars).

### On-device UI test with Automatron

[Automatron](https://github.com/TactilityProject/TactilityApps/tree/main/Apps/Automatron)
is installed on the Tab5 as `tactility.automatron` for fast UI/UX checks. The
script in `tests/ui.auto` starts the app and checks:

1. the default month board and the three-dot menu with Month/Week/Day/Calendars
   choices;
2. Week view's seven copies of each four-hour label; tapping a week cell opens
   Day view for that day straight away, and Today returns to the current date;
3. Day view's “Day / Night” header, legend and twelve two-hour panels, plus its
   top quick-add row and bottom `+ Add` button;
4. quick add: `note: Test idea` submitted with the plus button lands in the
   Notes section, `Dentist 8am !teal` becomes a scheduled event at 08:00;
5. in-place editing: renaming a note with text, switching an event to a
   completed task, stepping its time, saving, then deleting both;
6. `+ Add` → Cancel discards a new draft;
7. persistence: a quick-added note is still there after stopping and restarting
   the app, and deleting it stays deleted after another restart;
8. Calendars panel: hiding Personal empties the Month board and showing it
   restores the items; a new local calendar (`Calendar 2`) is added, hidden,
   shown and deleted again, leaving Personal as the only calendar;
9. the toolbar's top-left button is a close button only in Month/Week; in Day
   view and on Calendars it is a back arrow returning to the Month/Week view
   you came from (verified from both Week and Month, and from Calendars);
10. a tap on a Month day cell switches straight to Day view for that date, and
   the back arrow returns to Month view without closing the app.

It does not depend on today's date and cleans up every item it creates. At the
start it taps the toolbar title, which also dismisses any idle launcher
screensaver overlay whose moving particles would otherwise keep `wait settle`
from settling.

```sh
python3 <path-to-Automatron>/automatron.py --host tarden.local --verbose Apps/RosePlanner/tests/ui.auto
```

Automatron is not bundled in this repository; use the copy from
[TactilityApps](https://github.com/TactilityProject/TactilityApps).

## Roadmap

1. **Stage A — scaffold (done).** Month board, four-hour week board, toolbar,
   sample content, tone system, Tab5 build.
2. **Stage A.2 — Day view and quick add (done).** Two-column Day view with
   twelve two-hour Day/Night panels, Notes as their own item kind and section,
   in-place add/edit/delete with task completion, and the rule-based quick-add
   field with host tests and Automatron coverage.
3. **Stage B — local persistence and scaffolding (done).** Versioned
   `planner.db` in the app's user data directory, atomic saves after every
   change, first-run sample seeding, corrupt-file preservation, stable item ids
   and timestamps, and a host-tested serializer/parser.
4. **Stage B.2 — multiple calendars and sync scaffolding (this change).**
   Schema v2 with accounts, calendars (local and remote placeholders), item sync
   metadata and tombstones; v1→v2 migration; the Calendars panel (show/hide, add
   and remove local calendars, visibility filtering in every view, first-visible
   calendar as the default for new items); and the pure, host-tested
   `PlannerSync` planner for per-collection merges.
5. **Stage C — CalDAV/CardDAV transport.** Account setup UI with credentials in
   Preferences, collection discovery, a background CalDAV sync task using
   `PlannerSync`, read-only remote events first (with recurrence expansion), then
   two-way events/tasks; CardDAV contacts and derived birthdays as a separate
   service afterwards.
6. **Later.** Watch-sized layout, optional Sunday start, reminders; optional
   voice input or cloud-assisted quick add on top of the on-device parser.

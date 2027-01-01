# RosePlanner

A native Tactility calendar built around a full-screen, ortholinear 7 × 6 board.

| Month view | Week view | Day view |
|---|---|---|
| ![Month view on the Tab5](docs/month-dark.png) | ![Week view on the Tab5](docs/week-dark.png) | ![Day view on the Tab5](docs/day-dark.png) |

All three screenshots are from the Tab5 with the sample scaffold content. The
three-dot toolbar button opens the view menu (Month view / Week view / Day
view); the check mark shows the active view.

**Status: Stage C — CalDAV sync and background reminders.** The month
board, four-hour week board, two-column Day view and Calendars panel are live on
the Tab5, with left/right swipe navigation, a Calendar picker for new items
and a Monthly/Weekly default-view option. Toolbar navigation, the Month/Week/Day switch, day selection, today
rollover, Notes as a separate item, in-place editing and the rule-based quick-add
field all work, and every change is saved to the local database in the app's
user data directory. The database is now schema version 3: items belong to
calendars, calendars can be local or remote (under an account), every item
carries sync metadata plus tombstones for deleted synced items, and timed events
can carry a reminder lead time. CalDAV accounts can be added from the Calendars
panel and synced in the background (REPORT, PUT and DELETE over HTTPS/HTTP via
Tactility's `http-module`), with a pure, host-tested sync planner merging remote
collections. Due event reminders are posted through Tactility's notification
service by a background package module, so they fire even while RosePlanner is
closed.
A fresh install starts with an empty **Personal** calendar; sample content is
not inserted automatically.

## Design

- **Square corners.** All app items use square corners (zero border radius):
  board cells, headers, item bars, buttons, text fields, chips, swatches, cards,
  menu items and dialogs.
- **Optional banded columns.** The `Banded columns` option shades alternate
  weekday columns on both the Month and Week boards (and their column headers),
  blending with the weekend tones so today and selected highlights still stand
  out. It is off by default.
- **Fixed 7 × 6 board.** Every cell has the same width and height. Leading and
  trailing days from the neighbouring months fill the board with dimmed content,
  so navigating between months never reflows the grid.
- **Monday-first.** Weekday order is `Mon Tue Wed Thu Fri Sat Sun`.
- **Weekends by tone.** Both cell tones are derived from the theme's window
  surface, so the board follows the user's theme tint. Saturday and Sunday keep
  that hue family with a different lightness and saturation: lighter and quieter
  in dark mode, deeper and quieter in light mode. The weekend header chips share
  that surface. Event and todo colours are not altered on weekends.
- **Events** are solid bars in their palette colour, with near-black or white
  text chosen for contrast.
- **Todos** use the same colour as a quiet tinted background with a short left
  stripe, a status ring and the theme's ink colour. Completed todos are dimmed
  and their ring is filled.
- **Notes** are a third item kind, separate from events and todos. They are
  untimed, have no palette colour, and draw as a neutral ink-tinted bar with a
  muted stripe.
- **Today** is a filled primary-colour marker on the day number. The **selected
  day** has a primary-colour cell outline. Empty days stay quiet.
- **Tap a day to open it.** Tapping any day cell in Month view or Week view
  selects that date and switches straight to Day view. The overflow menu (or
  Today / previous / next from Day view) leads back to the other views.
- **Swipe to navigate.** Swiping left or right on the Month board moves to the
  next or previous month; on the Week board it moves to the next or previous
  week, matching the toolbar's previous/next arrows.
- **Quick-add shortcut.** Month and Week views add a plus-glyph toolbar button
  that opens a **Quick add** dialog for the selected day without leaving the
  board. It uses the same natural-language parser as Day view, shows the
  selected date in its header, and places the item on the selected day unless
  the phrase names another day (in which case the board follows it). **Add**
  saves, **Cancel** or tapping outside closes it. **Holding a day cell** (long
  press, in Month or Week view) selects that date and opens the same quick-add
  dialog for it instead of opening Day view.
- **Month overflow.** A day that fits shows all its items as titled bars (up to
  three; two on the Tab5 at default appearance, where a cell measures about
  168 × 97 px). Once a day holds more items than fit, the whole cell switches to
  squares instead of a `+N` count: every item in that day is drawn as a small
  square, with no titled bars. Squares start at the **top-left, right next to
  the day number**, and wrap onto extra rows if a day is very busy: solid for
  events, tinted with a coloured border for todos (dimmer when done) and neutral
  outlined for notes. Tapping the day opens Day view with the full list.

### Week view

The toolbar's three-dot overflow menu offers **Month view**, **Week view**,
**Day view** and **Options**, with a check mark on the active choice. Calendar
management lives inside **Options**. Week view reuses the exact same 7 × 6
geometry and cell size as month view, so the board never changes shape:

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
- Today's current four-hour block is outlined in the primary colour and carries
  a primary `HH:00` badge in its top-right corner showing the current hour; it
  updates when the hour changes (even while the app stays open).
- Tapping a cell selects that day and opens it straight in Day view.
- Previous/next move one week at a time; Today returns to the current week.
  Swiping left or right on the Week board moves to the next or previous week.

### Day view

Day view splits the content area into two columns:

- **Left — Day / Night hours.** Twelve panels cover the day two hours at a time:
  `00-02`, `02-04`, … `22-24`. Panels whose midpoint falls in the day window
  use the normal cell tone; the rest use a deeper, quieter night tone derived
  from the weekday surface. The window defaults to `06:00`–`18:00` and can be
  changed in **Options**. The column header uses glyphs instead of words: a
  lightbulb (day) and moon (night), with the legend pairing the same glyphs
  with the configured day/night hour ranges (`06-18` / `18-06` by default) and
  tone swatches. On today's date the panel containing the current time gets a
  primary-colour outline. Each
  panel lists the events and todos starting in its two hours as up to two
  coloured chips (solid for events, tinted with a dot for todos) plus `+N` when
  more are hidden.
- **Right — details, Notes and editing.** The **quick-add** field sits at the
  top with a compact plus-only **+** submit button. Below it is the day's list
  heading, shown as a list glyph instead of the word “Details”, and the list
  keeps **Scheduled** events and todos in time order and shows **Notes** in their
  own section underneath, with an editor icon, title and the first line of the
  note text. Event rows take their palette colour as a solid background; todo
  rows use the same colour as a tinted background and border (dimmer when done);
  notes stay neutral. Untimed events and todos read `Anytime`. Tapping any row opens the
  in-place editor. A full-width **+ Add** button fixed at the bottom of Day
  view opens the editor for a new item.

The editor replaces the list on the right while it is open. Its panel matches
the selected item's background treatment like the Day list rows: solid selected
palette colour for events (with contrasting field labels), tinted for todos and
neutral for notes, updating live when the colour or type changes.

- Header actions: **Save**, **Cancel**, and **Delete** (existing items only).
- Title field and type chips for **Event**, **Todo** and **Note**.
- **Details padding.** The multiline Details field for Task and Event items has
  a small outer margin and extra inner padding; Note items keep their Note text
  field layout.
- **Calendar** row: when creating a new item, left/right arrow buttons cycle
  through every visible calendar (local or CalDAV), so an event, todo or note
  can be added straight to a synced calendar. Existing items show their own
  calendar; quick add still uses the first visible calendar unless changed here
  before saving.
- For events and todos: a 30-minute time stepper (`- 09:00 +`) and the eight
  palette swatches. Timed events also get a **Reminder** row (`Off`, `At start`,
  `5 min`, `15 min`, `30 min`, `1 hr`, `1 day`). Todos get a
  **Completed** toggle instead; notes have neither time nor colour controls.
- A multi-line **Details** field, or **Note text** for notes (notes are not
  scheduled, so they have no time or colour controls).
- Switching type or colour, stepping the time, picking a reminder or toggling
  Completed keeps whatever has been typed in the title and notes fields.
  Switching an event to Todo or Note clears its reminder.

Previous/next move one day at a time and Today returns to today. Leaving Day
view or navigating cancels an open editor. Day view is also where a tap on a day
cell in Month or Week view lands; edits and new items are saved to the local
database and shared with the month and week views immediately.

The toolbar's top-left **close** button is only shown in Month and Week views.
In Day view, Calendars and Options that button becomes a **back arrow**,
returning to the Month or Week view you came from instead of closing the app.

### Options

![Options view on the Tab5](docs/options-dark.png)

The overflow menu's **Options** view customizes when day and night begin and
holds the Calendars entry:

- **Day starts** and **Day ends** each have a one-hour stepper (`- 06:00 +`,
  `- 18:00 +`); the window defaults to `06:00`–`18:00`, stays aligned to whole
  hours, and always keeps at least one hour of daylight.
- A preview row uses the same day bulb/moon glyphs and tone swatches as the Day
  view legend, showing the day range (for example `06-18`) and the remaining
  night range (`18-06`) as they change.
- The Day view legend and panel shading follow the chosen times; the day panel
  band marks each two-hour panel by whether its midpoint falls inside the day
  window. The times are stored in the app's `settings.properties` and restored
  on launch. The back arrow returns to the Month or Week board you came from.
- Below the Calendars entry is a **Default view** card with **Monthly** and
  **Weekly** buttons. Monthly is the default; the chosen board is stored in
  `settings.properties` (`options_default_view`) and RosePlanner opens on that
  board at the next launch. Switching views from the toolbar or overflow menu
  during a session does not overwrite the default.
- The Options panel scrolls vertically to reach the board-display cards below
  the Default view section. **Banded columns** turns alternating column shading
  on or off for Month and Week view (`options_banded_columns`). **Week view
  title** replaces the Week title with the ISO week number and 3-letter month
  names, for example `Week 52: 21-27 Dec 2026` (`options_week_numbers`). Both
  are off by default and keep their toggle state while the Options panel is
  rebuilt.
- The **Daily summary** card sends one notification a day at a chosen time
  (`Notify at`, adjusted in 30-minute steps, default `08:00`) with the counts
  selected by the **Pending tasks**, **Events** and **Tasks due** chips. At
  least one chip stays selected. Pending tasks are incomplete todos on today's
  date, Events are today's events, and Tasks due are all todos due today
  (pending and completed), counting only visible calendars. The On/Off button,
  time and chip choices are stored in `settings.properties`
  (`daily_summary_enabled`, `daily_summary_time`, `daily_summary_pending`,
  `daily_summary_events`, `daily_summary_due`). The background module checks
  every five seconds and fires once per day within a five-minute window after
  the chosen time, for example `Today: 2 pending tasks, 1 event, 3 tasks due`.
- The **Vibration** row turns notification vibration On or Off when the device
  has a vibration motor; otherwise the button reads **Unavailable**. The
  choice is stored as `notify_vibrate` and applies to RosePlanner's event
  reminders and daily summary notifications. Tactility's global vibration
  settings still control whether the motor pulses.
- Below the Day/Night card is a **Calendars** entry (calendar glyph, the word
  Calendars, the calendar count and a right chevron). Tapping it opens the
  existing Calendars panel described below; the overflow menu no longer lists
  Calendars separately. From Calendars, the toolbar's back arrow returns to the
  last Month or Week board.

### Event reminders

![Event editor with selected-colour panel and reminder chips on the Tab5](docs/reminder-dark.png)

Timed events can notify you before they start. Open an event in the Day editor
and choose one of seven **Reminder** chips:

| Chip | Meaning |
|---|---|
| `Off` | No reminder (the default) |
| `At start` | Notify when the event begins |
| `5 min` / `15 min` / `30 min` | Notify that many minutes before the event |
| `1 hr` / `1 day` | Notify one hour or one day before the event |

- The selected reminder is saved with the event in `planner.db` (schema v3)
  and shown on its Day-view row, for example `08:00  Event · 15 min before` or
  `10:00  Event · At start`.
- A background package module (`roseplanner-reminder-module`) runs from boot
  whether or not RosePlanner is open. Every five seconds it reads `planner.db`
  and `settings.properties`, checks today's and tomorrow's visible events
  (tomorrow is included so a `1 day` reminder for an early event still fires
  tonight), and sends the optional daily summary at its chosen time. When an
  event's trigger time arrives, it posts a Tactility notification such as
  `Dentist starts in 15 min (09:00)` or `Dentist starts now (09:00)` under the
  `RosePlanner` title; tapping the notification opens RosePlanner. The same
  notification path carries the daily summary and the `notification.vibrate`
  flag from the Vibration option.
- Each occurrence/reminder combination fires once: fired keys are kept in
  `reminders.state` in the app data directory (pruned after 48 hours), so
  restarting the app or the device does not post the same reminder again. A due
  reminder still fires if the device boots, the module starts or the event is
  saved up to five minutes after its trigger time, so a late poll or launch
  does not miss it. Events in hidden calendars and reminders in the past do
  not notify.
- Reminders are also exported to CalDAV as a `DISPLAY` `VALARM` with a relative
  `TRIGGER` (for example `-PT15M`, `PT0S` for At start, `-P1D` for 1 day) and
  imported from the first `VALARM` of remote VEVENTs. Untimed/all-day events
  and todos do not carry reminders.
- Notifications are delivered by the module whether RosePlanner is open or
  closed. The package manifest lists the module as
  `module.0.binary=roseplanner-reminder-module`, so installing or updating the
  app installs the service too; restart the device after updating it, as with
  other Tactility package modules.

### Quick add

The quick-add field at the top of Day view turns one natural-language phrase
into the same item draft the editor uses. The parser (`roseplanner/main/Source/QuickAdd.*`)
is plain rule-based C++ with no LVGL or network dependencies, so it runs
instantly on-device and is covered by the host tests.

| Phrase | Result |
|---|---|
| `Lunch with Sam Friday 1pm` | Event “Lunch with Sam” on the next Friday at 13:00 |
| `pay rent tomorrow` | Todo “Pay rent” tomorrow, untimed (leading action verb) |
| `note: party checklist` | Note “Party checklist” on the selected day, listed under Notes |
| `Dentist Thu 8am !teal` | Event “Dentist” next Thursday at 08:00 in the Teal swatch |
| `Dinner tonight` | Event “Dinner” today at 20:00 |
| `Standup at 14` / `Standup 14:30` | Event at 14:00 / 14:30 |
| `Call mom next friday` | Todo next Friday (a week after the coming Friday), untimed |
| `Trip 26 Dec 2027` / `Trip 2027-12-26` / `Trip 26/12/2027` | Event on that date |
| `Yoga this Friday at 07:30` / `Lunch at noon` | Event with that time |

Rules, in short:

- **Prefixes** (case-insensitive): `note:`, `todo:` (`task:` is kept as an
  alias) or `event:` set the kind explicitly and are removed from the title.
  Without a prefix, a leading action verb (`pay`, `buy`, `call`, `send`,
  `email`, `fix`, `clean`, `order`, `renew`, `submit`, `return`, `water`,
  `remind`, `finish`, `print`, `reply`, `cancel`, `reserve`, `prepare`, `tidy`,
  `wash`, `charge`, `schedule`) makes a Todo; everything else is an Event.
- **Slash quick actions** (type `/` at the start of either quick-add field —
  Day view or the Quick add dialog — then submit with `+` / **Add**):
  `/event`, `/todo`, `/note` (short `/e`, `/t`, `/n`) add that kind, for
  example `/todo pay rent tomorrow`; `/today` jumps to today; `/month`,
  `/week`, `/day` switch views; `/calendars` opens Calendars; `/options` opens
  Options; `/sync` opens Calendars and starts a CalDAV sync pass. Commands are
  case-insensitive and a trailing colon is accepted (`/todo: pay rent`). The
  Quick add dialog shows this command list under its title.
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
- Events and todos without a time are untimed (`Anytime`); notes are always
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
reminders.state   reminder occurrences already notified by the background service
reminders.state.tmp  temporary file while that state is saved
```

On the Tab5 the root is `/sdcard/tactility/appdata/com.loelin.roseplanner/`.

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
- **Format (schema version 3).** One record per line, easy to inspect or copy
  off the device:

  ```text
  version: 3
  seeded: 1
  next_id: 12
  next_account_id: 1
  next_calendar_id: 2
  calendar: 1|0|Personal|0|1|0||||0
  item: 2026-12-26|3|event|5|0|510|1798329600|1798329600|1|||0|0|0|Lunch with Sam|Notes line 1\nLine 2|15
  ```

  - `calendar: id|accountId|name|color|visible|readOnly|remoteUrl|syncToken|ctag|lastSync`
    — `accountId` is `0` for a local calendar; remote fields are empty for local
    calendars and are the scaffolding for CalDAV collections.
  - `item: date|id|kind|color|done|start|created|modified|calendarId|uid|etag|syncedModified|remoteModified|dirty|title|notes|reminder`
    — `uid`/`etag` are empty for local or not-yet-uploaded items; `dirty` marks
    local changes waiting for upload. `reminder` is minutes before `start`
    (`-1` = off, `0` = at start, up to 7 days); it is `-1` for untimed events,
    todos and notes.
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
    sync metadata and no reminder, and the next save writes version 3. Version 2
    files keep their 16-field item records and gain `-1` (no reminder) on the
    next save. Malformed record lines are skipped; unknown top-level lines are
    kept verbatim so a newer version's fields survive a rewrite.
  - **Integrity.** Missing, zero or duplicate item ids are repaired with fresh
    ids without renumbering valid items; orphaned calendar references point at
    Personal; `next_*` counters are raised above every stored id.

## Calendars and sync scaffolding

Open **Options → Calendars** to manage the collections items belong to:

- The panel uses glyphs instead of words for its headers and actions: a
  calendar glyph with the calendar count, a plus glyph to add a local calendar,
  a cloud glyph for CalDAV account setup, and (when an account exists) a
  refresh glyph to sync.
- Every calendar row shows its colour swatch, a larger calendar name, origin
  (`Local calendar` or an account name with read-only / CalDAV tags), item
  count and glyph buttons:
  a check glyph when visible (tap to hide) or close glyph when hidden (tap to
  show), a pencil glyph to open the rename/colour editor, and a trash glyph on
  empty non-default local calendars (tap to delete; Personal cannot be deleted
  and non-empty calendars must be emptied first). Hidden calendars disappear
  from Month, Week and Day view immediately (the board simply shows the
  remaining calendars).
- **Rename and colour.** Tapping the pencil or the row's colour swatch opens the
  calendar editor: a one-line **Calendar name** field plus the eight palette
  swatches, with a check glyph to save and a close glyph to cancel. This works
  for local and remote calendars; names and colours are saved in `planner.db`
  and survive restarts and sync.
- **ICS subscription.** The CalDAV account form has an **ICS** provider for
  subscribing to a calendar through HTTPS. Enter the `.ics` feed URL (a
  `webcal://` link is converted to `https://`) and press **Subscribe**. RosePlanner
  fetches the feed, reads its `X-WR-CALNAME` when present and creates a
  read-only `ICS subscription` calendar. Each sync downloads the feed with HTTP
  GET and parses every `VEVENT`, `VTODO` and `VJOURNAL` component, including
  folded lines, `VALARM` reminders, all-day items and components without a UID
  (which get a stable content-hash UID). Comments and cancelled events are
  skipped; recurring components import once at `DTSTART`, like CalDAV. Feed
  items carry a synthetic content-hash ETag so edits to a subscribed calendar
  are picked up even when the feed has no timestamps.
- New items from the editor or quick add go to the **first visible calendar**.
  Each stored item therefore has a `calendarId`; existing items keep theirs.
- The cloud glyph opens CalDAV setup with a **Provider** choice (`Custom` or
  `PARDEN`), **Server URL**, **Username**, **Password** and **Calendars**. The
  URL field starts empty on every install (no credentials are baked in); enter
  e.g. `https://your-radicale-host`, then the collection names or paths,
  comma-separated (`personal, work` resolves to
  `<server>/<username>/personal/`, or enter paths like `/alice/work/` or full
  URLs). **Connect** checks each collection with a CalDAV REPORT before saving
  the account and creating its remote calendars. Re-opening the account form
  with the same server and username updates the password and calendar URLs. The
  provider is stored per account in `settings.properties`.
- **PARDEN preset (SSOT).** Choosing **PARDEN** fills the cloudflared PARDEN
  endpoint `https://sync.loelinverse.com/loelin` (the single source of truth),
  with placeholder username `PARDEN username`, placeholder password `PARDEN
  password`, and placeholder calendars `ingest-and-info, journal (paths,
  comma-separated)`. Enter the PARDEN username and password, plus the path for
  each PARDEN calendar (`journal`, `ingest-and-info`,
  `245514f0-0c15-8df9-7335-f58259d7a3ee`, `public-actions-and-adornments`) or
  full CalDAV URLs, comma-separated. Each field stays editable for other
  CalDAV servers. Use PARDEN as the remote server for calendars and items: it
  is the single source of truth for them.
- Remote calendars show the server host and `CalDAV` (or `read-only CalDAV`)
  and participate in hide/show filtering, rename/colour editing and new-item
  targeting like local calendars. The refresh glyph opens a modal **Sync
  status** dialog and runs a sync pass immediately if one is not already
  running; configured accounts also sync once when the app launches. The
  dialog (also available on the T-Watch Ultra) shows the live status in a
  scrollable text area, with **Sync now** (shows **Syncing...** while busy)
  and **Close**; tapping the scrim closes it. The status line under the
  Calendars header keeps reporting `Syncing…`, download/upload counts, or the
  first error.
- Like the Calendar app, RosePlanner also puts a refresh-glyph **sync main
  action** in the system page bar. It is available from every view and opens
  the same **Sync status** dialog, starting a sync pass when idle; with no
  remote calendars the dialog reports `No CalDAV calendars to sync`.
- Passwords are stored only in `settings.properties` in the app's user data
  directory, keyed per account; `planner.db` keeps only the account name, URL
  and username.

`roseplanner/main/Source/PlannerSync.*` is the transport-independent half of sync, with no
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
calendar, marks it `dirty`.

`PlannerIcs.*` and `PlannerCaldavParsing.*` are pure (host-tested) codecs:
VEVENT ↔ Event (including a timed event's `VALARM` reminder), VTODO ↔ Todo
(including completion state and timed/all-day dates), VJOURNAL ↔ Note,
`X-ROSEPLANNER-COLOR` for the swatch, and WebDAV multistatus parsing. `PlannerCaldav.*` is the background transport: it fetches
each collection with a REPORT `calendar-query`, hands the decoded resources to
`planCalendarSync()`, uploads with `If-Match`/`If-None-Match`, deletes
tombstoned resources, and returns updated local items and ETags for the app task
to apply. UTC and numeric-offset timestamps are converted to device local time;
floating/TZID times are treated as local wall-clock (the firmware has no IANA
time-zone database).

Known limits of this first CalDAV stage: calendar collections are entered
manually (PROPFIND discovery is not available through the exported HTTP
client), recurring resources (RRULE/RDATE) are imported once at their DTSTART
rather than expanded, event durations/end times are not modelled (a timed
event is uploaded with a one-hour DTEND), and CardDAV
contacts remain a separate future service.

## T-Watch Ultra

The same package targets the M5Stack Tab5 (`esp32p4`) and the LilyGO T-Watch
Ultra (`esp32s3`). The app keeps one shared database, sync and reminder stack;
only the UI switches to a compact layout when the available window is smaller
than 600 px.

- **App slot and safe margins.** The watch's 410 × 502 rounded AMOLED leaves a
  410 × 398–410 app slot between the system bars. Watch mode adds 14 px side
  clearance, keeps square corners and uses a 44 px custom toolbar.
- **Toolbar and view menu.** Back/close, a tappable title, quick add on board
  views and the overflow button fit the watch width. Tapping the title opens a
  centred sheet with Month, Week, Day, Calendars and Options.
- **Month and Week boards.** The fixed 7 × 6 grid stays: day numbers and up to
  four 7 px item squares per cell instead of text bars. Week cells show the
  two-digit start hour of each four-hour block; today's current block uses the
  primary outline and a primary-filled slot label instead of the wide `HH:00`
  badge. A bottom bar provides previous/Today/next for both boards.
- **Day.** A top row contains previous day, **Agenda** / **Hours** tabs and next
  day. Agenda has the same quick-add field, item list and `+ Add` action as the
  regular Day view. Hours arranges the twelve two-hour Day/Night panels in two
  columns.
- **Paged editor.** Event items have **Details / Options / Notes** pages; todos
  and notes have two pages. Details holds the title, type, calendar and time;
  Options holds reminder presets, colour, completion and details. Save and
  Cancel stay pinned above the pages. Text fields sit on fixed pages rather
  than inside a scrollable form.
- **Paged management.** Calendars shows two calendar cards per page with
  previous/next paging, and its account wizard is split into **Provider /
  Connection / Connect** pages. Options is split into **Display / Alerts /
  Calendars**. Every pager has explicit 44 px arrow buttons so no page depends
  on a gesture.
- **App-slot sizing.** Watch content panels are given an explicit height from
  the app slot instead of relying on flex-grow basis; rebuilding a taller page
  cannot resize the panel and trigger a size-change rebuild loop.
- **Sync status dialog.** The Calendars refresh glyph and the system-bar sync
  action open the same square-cornered **Sync status** sheet sized to the app
  slot, with the wrapped, scrollable status and half-width **Close** / **Sync
  now** buttons.

Watch management pages are text-heavy compared with the boards, so the editor
and account forms use the space directly instead of wrapping fields in a
scrolling area. For cached PARDEN data, keep in mind that the S3 has much less
internal RAM than the Tab5: launching via an active development session on top
of a large synced database can exhaust the SD-card DMA buffers. Normal launcher
starts have enough headroom, and launching the app first (or syncing from a
fresh settings/account skeleton) avoids the development-session overhead.

## Code map

| File | Responsibility |
|---|---|
| `roseplanner/main/Source/RosePlannerApp.cpp` | Window widgets, toolbar, month/week board, Day view, Calendars panel, Options view, in-place editor, quick-add submission, storage wiring |
| `roseplanner/main/Source/RosePlannerApp.h` | Shared context: view, selected date, database, store, editor state |
| `roseplanner/main/Source/BoardMath.*` | Pure 7 × 6 geometry, bar-fit calculation, four-hour week slots, two-hour Day panels and configurable day/night window checks |
| `roseplanner/main/Source/Date.*` | Pure local-date helpers, Monday-first grid start, week/day titles, local time helpers |
| `roseplanner/main/Source/Palette.*` | Palette, readable ink, theme-derived weekday/weekend/night surfaces |
| `roseplanner/main/Source/ColorMath.*` | Pure HSL/Lab-style contrast and tone-shift helpers |
| `roseplanner/main/Source/DemoData.*` | Deterministic sample month fixture used by host tests and documentation screenshots; not seeded into the app |
| `roseplanner/main/Source/QuickAdd.*` | Pure rule-based natural-language parser for the quick-add field |
| `roseplanner/main/Source/Reminder.*` | Pure reminder presets, due-time calculation with grace window, summaries and notification wording |
| `roseplanner/main/Source/PlannerData.*` | Pure database model (accounts, calendars, items, tombstones, reminders), versioned format, v1/v2→v3 migration, parser and sample-data seeding helper for tests |
| `roseplanner/main/Source/PlannerStore.*` | User-data-directory database file: load, atomic save, corrupt-file preservation |
| `roseplanner/main/Source/PlannerSync.*` | Pure per-calendar sync planner (pull/push/conflict/delete rules) and plan application; no network I/O |
| `roseplanner/main/Source/PlannerIcs.*` | Pure iCalendar codec: single resources and multi-component HTTPS .ics feeds (VEVENT/VTODO/VJOURNAL ↔ Event/Todo/Note, dates, completion, colour, VALARM reminder, content-hash ETags/UIDs, subscription URL normalization) |
| `roseplanner/main/Source/PlannerCaldavParsing.*` | Pure WebDAV/CalDAV XML parsing for REPORT multistatus and PROPFIND discovery replies |
| `roseplanner/main/Source/PlannerCaldav.*` | Background CalDAV transport over `http-module`: REPORT fetch, PUT uploads, DELETE tombstones |
| `roseplanner-reminder-module/main/Source/module.cpp` | Background reminder service module: polls `planner.db`, dedupes via `reminders.state`, posts notifications even when the app is closed |
| `tests/board_test.cpp` | Host tests for dates, geometry, Day panels, week buckets, colours, sample ordering, quick add, reminders, storage/migration, sample-fixture seeding and the sync planner |

`DemoData` supplies the deterministic sample month (events, open todos, notes,
completed todos and overflow) used by the host tests and the documentation
screenshots; the app itself no longer seeds it, so a fresh install opens on an
empty Personal calendar ready for real items. The UI reads and edits the shared
database, which is backed by `PlannerStore`, so a change in Day view shows up
immediately in Month and Week view and survives closing the app. Calendars
filter those views by visibility.

## Build and run

The app and its reminder service are two CMake projects under the app folder:
`roseplanner/` (the LVGL UI app) and `roseplanner-reminder-module/` (the
background notification module). `manifest.properties` declares both binaries,
so `tt app build` builds and packages them into one `.app` bundle.

Requires the Tactility build tooling and ESP-IDF v6.1 exported in the shell.

```sh
source ~/.espressif/v6.1/esp-idf/export.sh
./tt app build --path Apps/RosePlanner -a esp32p4
./tt app install Apps/RosePlanner/build/com.loelin.roseplanner.app --host tarden.local
./tt app run --path Apps/RosePlanner --host tarden.local

# T-Watch Ultra (esp32s3)
./tt app build --path Apps/RosePlanner -a esp32s3
./tt app install Apps/RosePlanner/build/com.loelin.roseplanner.app --host loelin-TACDEN.local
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
relative and explicit dates, colours and invalid input), reminder presets,
due-time rules and grace window, notification wording, storage (database round
trips with escaped multi-line text, reminders, accounts/calendars/tombstones,
version rejection, malformed-line tolerance, id repair, unknown-line
preservation, v1/v2→v3 migration, calendar helpers and the sample-fixture
seeding helper), the sync planner (new remote items, initial uploads, clean
pulls, remote moves, dirty uploads, conflicts both ways, read-only calendars,
remote deletes and resurrections, tombstones, duplicate/empty remote UIDs, and
`applySyncPlan` across two calendars), and the ICS/CalDAV codecs including
VALARM reminder round trips, multi-component .ics feeds (X-WR-CALNAME, VTODO,
cancelled events, synthetic ETags and change detection, BOM/malformed input)
and HTTPS/webcal subscription URL normalization.

### On-device UI test with Automatron

[Automatron](https://github.com/TactilityProject/TactilityApps/tree/main/Apps/Automatron)
is installed on the Tab5 as `tactility.automatron` for fast UI/UX checks. The
script in `tests/ui.auto` starts the app and checks:

1. the default month board and the three-dot menu with Month/Week/Day/Options
   choices (Calendars is reached from inside Options);
2. Week view's seven copies of each four-hour label and its toolbar quick-add
   shortcut (adds a note to the Week board and removes it again); tapping a
   week cell opens Day view for that day straight away, and Today returns to
   the current date;
3. Day view's glyph headers (bulb/moon and list), glyph legend with `06-18` /
   `18-06`, twelve two-hour panels, plus its top quick-add row and bottom
   `+ Add` button;
4. quick add: `note: Test idea` submitted with the plus button lands in the
   Notes section, `Dentist 8am !teal` becomes a scheduled event at 08:00;
5. in-place editing: renaming a note with text, switching an event to a
   completed todo, stepping its time, saving, then deleting both;
6. `+ Add` → Cancel discards a new draft;
7. persistence: a quick-added note is still there after stopping and restarting
   the app, and deleting it stays deleted after another restart;
8. Calendars panel (opened from Options → Calendars): the heading and actions
   are glyphs (no Hide/Show/Add/Account/Sync/Delete words); hiding Personal
   empties the Month board and
   showing it restores the items; a new local calendar (`Calendar 2`) is
   added, opened in the rename/colour editor, renamed to `Projects`, recoloured
   from the swatch row, hidden, shown and deleted again, leaving Personal as
   the only calendar;
9. the toolbar's top-left button is a close button only in Month/Week; in Day
   view and on Calendars it is a back arrow returning to the Month/Week view
   you came from (verified from both Week and Month, and from Calendars);
10. a tap on a Month day cell switches straight to Day view for that date, and
   the back arrow returns to Month view without closing the app;
11. the Month toolbar plus shortcut opens the quick-add dialog for the selected
   day, adds a quick note that appears on the board, and the note is removed
   again in Day view;
12. holding a Month day cell opens the quick-add dialog for that date and Cancel
   returns to Month view;
13. Options: the day/night steppers change the preview ranges from `06-18` /
   `18-06` to `07-19` / `19-07`, Day view shows the new legend, and stepping
   back restores the default `06:00`–`18:00` window;
14. slash quick actions: the Quick add dialog runs `/options` (opens Options),
   `/week` (switches to Week view) and `/sync` (opens Calendars with a status
   message); `/todo Pay rent` in Day view adds an untimed Todo that is then
   edited and deleted again;
15. the Calendars panel Default button makes a second local calendar the
   default for new items; the Day editor starts on it, moves a new item to
   Personal, saves it, and moves the existing item back to Personal with the
   same calendar arrows before deleting it and Calendar 2; Default view
   switches to Weekly, the app reopens on Week view after a restart, and
   switching back restores Monthly;
16. event reminders: the editor shows all seven reminder chips for timed
   events (and none for notes or todos), picking `15 min` keeps the typed title
   and shows `10:00  Event · 15 min before` on the row, the choice survives an
   app restart, switching to Todo hides/clears the reminder, and `At start` is
   saved, reopened and verified before the item is deleted;
17. swipe navigation: an item on today proves that swiping left on the Week
   board moves to the next week (the item disappears) and swiping right returns
   to the current week; swiping left twice on the Month board advances two
   months (the item leaves the board) and swiping right twice brings the
   current month back, without the swipe also opening Day view or quick add;
18. Daily summary and Vibration options: the Options card shows the summary
   toggle, `08:00` time stepper, the three count chips and the Vibration row;
   the time steps to `08:30` and back, the last selected chip cannot be turned
   off, the summary is enabled with Events off, survives an app restart, and is
   restored to Off with all chips on and `08:00` at the end;
19. the system-bar refresh sync button is present on the board; on the clean
   test account it opens Calendars with `No CalDAV calendars to sync`, and the
   back arrow returns to Month view;
20. the CalDAV account form offers PARDEN, Custom and ICS providers; PARDEN
   fills the PARDEN SSOT URL, ICS shows the ICS URL field and empty URL, and
   Custom clears the URL again;
21. Options scrolls down to the Banded columns, Week view title and Default
   calendar cards; both toggles turn on (and keep the Options scroll
   position), the Week title shows `Week` with abbreviated months, the Default
   calendar card names Personal, and both toggles are restored to Off at the
   end.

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
   in-place add/edit/delete with todo completion, and the rule-based quick-add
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
5. **Stage C — CalDAV sync (done, first pass).** Account setup UI with the
   password in app settings, manual collection paths, a background CalDAV sync
   task using `PlannerSync` for two-way events/todos/notes, and host-tested ICS
   and WebDAV parsing. Next: PROPFIND/collection discovery where exported HTTP
   supports it, recurrence expansion, and CardDAV contacts with derived
   birthdays as a separate service.
6. **Reminders and notifications (done).** Per-event reminder lead time in the
   editor and database (schema v3), VALARM sync, and a background package
   module that posts Tactility notifications for due events even while
   RosePlanner is closed.
7. **T-Watch Ultra (done).** Compact 410 px watch mode with paged Day,
   Calendars, account setup, Options and editor screens, target `esp32s3` and
   shared data/sync/reminder code. Later: optional Sunday start, optional voice
   input or cloud-assisted quick add on top of the on-device parser.

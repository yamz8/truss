# Findings

Reviewed against `main` at `1c204c9`. `bin/test` is green (31 passed, 0 failed). The bugs below are not covered by those tests. They were reproduced with `build/truss` and a small driver linked against the test objects.

## Schedule reporting

### A 10-day task in progress is shown as 17 days

Remaining work moving past the status date is intentional. The duration that the table, the PDF, and the CLI report is not.

Fixture: start `2026-01-05`, status date `2026-01-16`, a 10-day task with actual start `2026-01-05` and 30% complete.

```sh
truss schedule progress.truss --json
```

The task finishes `2026-01-27`, and the JSON says `"duration": 17`. That 17 is the working-day span from the actual start through the idle gap to the projected finish, not the 10-day activity and not the 7 days remaining.

The table, the PDF, and `taskJson` / `taskLine` all use `s.ef - s.es` (`src/ganttpainter.cpp`, `src/cli.cpp`). The inspector uses the stored duration for a leaf (`src/backend.cpp`, `summary ? s.ef - s.es : task.duration`). The same task reads as 10 days in the inspector and 17 in the chart.

### Summaries on the critical path are not critical

A summary whose children are both float 0 is omitted from the critical set. `truss schedule --json` marks the children `"critical": true`, leaves the flag off the summary, and reports `critical: 2`.

`Project::schedule()` rolls summary dates up and never sets `Scheduled::critical` (`src/project.cpp`). `paintBars()` always paints summaries with `c.summary`. The inspector chip reads the same flag, and MSPDI export writes `Critical` from it. A phase that is entirely critical looks ordinary, in the window and in the XML.

### `truss check` describes the wrong start

Project start `2026-01-05`, status date `2026-02-02`, two tasks with no links. Check warns that the second task "Has no predecessor, so it starts with the project". `truss schedule` shows both starting `2026-02-03`. The warning in `src/cli.cpp` does not account for the status-date push.

## Progress edits

Reproduced by driving `Backend` directly.

- **Progress on a future task records a future actual start.** A task constrained to `2026-03-02`, status date `2026-01-16`, set to 40%, stores actual start `2026-03-02`. `setPercent()` copies `s.start`. `markStarted()` uses `min(s.start, statusDate)`. `truss check` then warns that the actual start is after the status date, which the slider just created.
- **Shift+Left blames predecessors when the status date is holding the task.** A task with no links, held at `2026-01-19` by the status date, does not move, and the message is "Held in place by its predecessors." `shiftTask()` uses that string whenever a backward shift fails and `es > 0` (`src/backend.cpp`).
- **Clearing the actual finish throws away percent complete.** A task at 100% with an actual finish, after `setActualFinish("")`, has percent 0, no finish, and the actual start still set. The user only cleared the finish.

## Microsoft Project import

`truss export` printed no warning for the deadline, constraint, and holiday file. The dates that come out are not the dates Project had.

| Input | What truss does |
| --- | --- |
| SS+0 from a summary whose children start `2026-01-05` and `2026-01-19` | The successor starts `2026-01-19`, not when the phase starts. `expand()` in `src/msproject.cpp` copies the link onto every child, and start-to-start then takes the latest. Finish-to-start happens to match a summary finish. SS and SF do not. |
| 2 elapsed days (`LinkLag` 28800, `LagFormat` 8) | Imported as lag 6. The successor starts `2026-01-14` instead of about `2026-01-08`. Elapsed lag is divided by the 8-hour day. |
| `Deadline` of `2026-01-09`, and constraint type 7 (finish no later than) | Both absent from the `.truss`. Types 1 (as late as possible) and 5 (start no later than) take the same path. No warning. |
| Calendar exception for `2026-01-06` | A 3-day task starting Monday `2026-01-05` finishes Wednesday `2026-01-07`. Tuesday is treated as a working day. Exceptions are never read. |

For a construction schedule, those four change the critical path.

## Data and interaction

### Cancelling "save, then quit" quits on a later save

`Main.qml` `save(then)` keeps the follow-up in `afterSave`. When `backend.save()` returns false (no path yet, or the write failed), it opens Save As and leaves `afterSave` set. Cancelling the portal dialog returns without a signal (`PortalFilePicker::handleResponse`). The next successful save, including an ordinary Ctrl+S, runs the abandoned action: quit, new schedule, or open.

### A failed save can still truncate the file

`QSaveFile` is used in `Backend::saveAs`, XML export, the CLI, and PDF export. Nothing calls `setDirectWriteFallback(false)`. If the target directory cannot hold a temp file, Qt truncates and rewrites in place. The README says a failed save never leaves half a file.

### The predecessor list is rebuilt on every edit, including every drag frame

`predecessorChoices()` runs a fresh cycle search for every other task. The inspector combo depends on `backend.revision`, and a drag calls `commit()` on each mouse move. Measured on a chain, selecting the first task:

| Tasks | Time |
| --- | --- |
| 800 | 116 ms |
| 1500 | 449 ms |

A 1500-activity schedule hitches on each character in the name field, and a bar drag does this every frame.

### Single-key shortcuts fire while a control is focused

`typing` is only `activeFocusItem.cursorPosition !== undefined`. A focused button, slider, switch, or combo still has `keys` true, and the shortcuts are `Qt.ApplicationShortcut`. Space toggles the look-ahead. Up and Down change the selection instead of the progress slider. Tab indents instead of moving focus. `N` focuses the name field immediately, and Ctrl+Z is also gated on `keys`, so the new task cannot be undone until Escape.

### Trackpad zoom ignores pixel deltas

`GanttView::wheelEvent` zooms with `angleDelta().y()` only. On Wayland a trackpad often sends `pixelDelta` and a zero `angleDelta`, so the factor is `1.0018^0` and nothing happens.

### CLI columns run together

`taskLine()` concatenates the float and the name with no separator. The runs above printed `0dLoose` and `0dThree day pour`.

## Omarchy integration

The window does not follow the theme. `Main.qml` hardcodes `#0e0e10` and `Material.theme: Material.Dark`. `GanttColors::screen()` hardcodes the same dark chart. `Theme` exposes accent and rounding only. It does not read `background`, `foreground`, or `mode`, so a light theme (catppuccin-latte, flexoki-light, white) still gets a dark app.

`accentForeground` is computed and tested, and never used. A highlighted Material button will not pick black or white from it, because no button replaces its `contentItem`. Kanagawa's accent is `#dcd7ba`. Matte-black's is `#e68e0d`. A caption on either can be unreadable.

Rounding is polled. `Theme` starts a 1-second timer and runs `hyprctl` even while the window is idle (`src/theme.cpp`). Hyprland already announces `configreloaded` on its event socket. The accent regex also requires quotes. Shipped themes quote their colors, so this does not bite today. A bare `accent = #112233`, or a trailing comment, falls back to `#FFD60A`.

Chart text is fixed at 13 px (`GanttView::options`), and the QML labels are fixed pixel sizes. They do not follow the desktop text size.

`truss.desktop` has no `MimeType`. `Exec=truss open %f` is right, but a `.truss` file still does not open from the file manager.

## Fix first

1. MSPDI: holidays, deadlines, all eight constraint types, and elapsed lag. Warn when a value is dropped. For a summary predecessor, SS and SF must follow the summary start, not the latest child.
2. Show planned duration and remaining duration separately from the bar span. Mark a summary critical when a child is.
3. Clear `afterSave` when the file dialog is cancelled or fails. Call `setDirectWriteFallback(false)` on every `QSaveFile`.
4. Cache the successor graph, and stop calling `predecessorChoices()` on every `revision`.
5. Take colors, light and dark, and rounding from the Omarchy theme, and stop polling `hyprctl`.

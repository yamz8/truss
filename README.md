# truss

![truss showing a house build: the task table, a Gantt chart with the critical path in red, baselines under each bar, and the inspector](docs/screenshot.png)

A construction scheduler for Omarchy. Lay out the work as tasks with
working-day durations, link them, and truss finds the critical path, shows
how far each task has drifted from its baseline, and prints the three-week
look-ahead the site runs on. Schedules open from and save to Microsoft
Project XML, so they travel to Project, Primavera P6, and most other
schedulers.

- **Gantt chart you drag**: move a bar to hold a task to a later start, drag
  its right edge to change the duration, and drag the dot after it onto
  another task to link the two. Every drag is one undo step.
- **Critical path**: forward and backward passes over finish-to-start,
  start-to-start, finish-to-finish, and start-to-finish links with lags and
  leads. Critical tasks are red, and the table shows each task's float.
- **Baseline vs actual**: set a baseline, record actual starts, finishes, and
  percent complete, and each bar keeps its baseline underneath it, with the
  variance in working days. Unfinished work moves past the status date, the
  way Primavera reschedules it.
- **3-week look-ahead**: the work that touches the three weeks from the status
  date's Monday, by the day, with the summaries above it for context.
- **Microsoft Project XML** (MSPDI) in and out, keeping outline levels,
  links, lags, constraints, actuals, and baselines.
- **PDF**: the whole schedule or the look-ahead, on landscape Tabloid where
  Letter is the norm and A3 elsewhere.
- Summary tasks by indenting, milestones, start-no-earlier-than dates,
  Saturday work, notes.

## Install

```sh
bin/install
```

That builds the package with `makepkg -fsi`, which installs `truss`, its
launcher entry, and its icon, so it shows up under Super + Space.

## Use

Press `N` to add a task where the pointer is (or below the selection), type
its name, and press Enter. `L` links the selected task to the one above it;
`Tab` indents it under a summary. Space switches to the look-ahead.

| Key | Action |
| --- | --- |
| `N` / `M` | New task / milestone under the pointer |
| `Enter` | Rename the selected task |
| `Delete` | Delete the selected task (and its subtasks) |
| `↑` `↓` | Select the previous or next task |
| `Alt+↑` `Alt+↓` | Move the task up or down |
| `Tab` / `Shift+Tab` | Indent under a summary / outdent |
| `Shift+←` `Shift+→` | Move a working day earlier or later |
| `+` / `-` | One day longer / shorter |
| `L` / `Shift+L` | Link to the task above / remove its links |
| `S` / `C` | Mark started / complete (again to undo) |
| `Space` | Schedule or 3-week look-ahead |
| `[` / `]` | Look-ahead a week earlier / later |
| `T` | Back to the status date |
| `B` | Set the baseline from the current plan |
| `Ctrl+=` `Ctrl+-` `Ctrl+0` | Zoom in, out, to fit |
| `I` | Show or hide the inspector |
| `Ctrl+N` / `Ctrl+O` | New schedule / open a `.truss` or MS Project XML |
| `Ctrl+S` / `Ctrl+Shift+S` | Save / save as |
| `Ctrl+E` / `Ctrl+P` | Export MS Project XML / PDF of the current view |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / redo |
| `Esc` | Back to the chart, or deselect |
| `?` | Show every shortcut |
| `Q` | Quit (asks first if there are unsaved changes) |

Scroll to move through rows, Shift+scroll to move through time, and
Ctrl+scroll to zoom. Drag the line between the table and the chart to resize
the table.

truss never writes over a schedule it imported: an MS Project file opens as a
new schedule, and Save asks where to put the `.truss`. Every save writes
beside the target and renames, so a failed save never leaves half a file.

## Commands

Everything the window does with files also works without a display, for
scripts and coding agents. Each command takes `--json`, exits 0 or 1, and
prints errors on stderr.

```sh
truss check plan.truss              # loops, missing logic, odd progress
truss schedule plan.truss           # dates, float, and the critical path (*)
truss lookahead plan.truss --from 2026-11-02
truss export plan.truss plan.pdf    # or plan.xml, or --lookahead for the 3 weeks
truss export project.xml plan.truss # import MS Project XML
truss example sample.truss          # a made-up house build to try
truss skill install                 # teach Claude Code and Codex the format
```

A `.truss` file is JSON: the project's start, status date, and working days,
and its tasks with durations, outline levels, predecessors, progress, and
baselines. `truss skill` prints the full description.

## Develop

```sh
bin/build      # qmake6 + make into build/truss
bin/test       # the Qt Test suite, offscreen
build/truss example /tmp/sample.truss && build/truss open /tmp/sample.truss
```

C++ owns the schedule (`src/project.cpp`: the calendar, the passes, and the
file format), the files (`src/msproject.cpp`, `src/pdfexport.cpp`), and the
edits with undo (`src/backend.cpp`). `src/ganttpainter.cpp` lays out and
paints the table and chart for both the window and the PDF, and
`src/ganttview.cpp` turns mouse input into edits. QML (`src/Main.qml`,
`src/Inspector.qml`) holds the layout and the shortcuts.

truss follows the Omarchy theme's accent and window rounding, and the
language picked under Setup > Language. Translations live in `src/i18n/`.

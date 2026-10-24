---
name: truss
description: Read, check, edit, and export construction schedules with the truss command (critical path, baseline vs actual, 3-week look-ahead, Microsoft Project XML, PDF). Use when asked about a .truss file or an MS Project XML schedule, or to build, update, or print a schedule.
---

# truss

`truss` schedules construction work: tasks with working-day durations,
dependencies, the critical path, a baseline to measure progress against, and
a three-week look-ahead. A schedule is a `.truss` file (JSON) or Microsoft
Project XML (MSPDI). Every command below runs without a display, takes
`--json`, exits 0 or 1, and prints errors on stderr.

```sh
truss check plan.truss --json          # loops, missing logic, odd progress
truss schedule plan.truss --json       # every task with computed dates and float
truss schedule plan.truss --critical   # only the critical path
truss lookahead plan.truss --from 2026-11-02 --json
truss export plan.truss plan.pdf               # whole schedule, landscape
truss export plan.truss lookahead.pdf --lookahead
truss export plan.truss plan.xml               # for Microsoft Project / P6
truss export project.xml plan.truss            # import MS Project XML
truss example sample.truss                     # a made-up house build
truss open plan.truss                          # the window, for the user
```

## Editing a schedule

Edit the `.truss` JSON directly, then run `truss check` and `truss schedule`
to see the effect. Write the whole file at once; never leave it half written.

```json
{
  "format": "truss", "version": 1,
  "name": "Maple Street Duplex",
  "start": "2026-10-05",
  "statusDate": "2026-10-26",
  "workdays": [1, 2, 3, 4, 5],
  "tasks": [
    { "uid": 1, "name": "Foundation", "duration": 0 },
    { "uid": 2, "name": "Form and pour footings", "level": 1, "duration": 4,
      "percent": 40, "actualStart": "2026-10-21" },
    { "uid": 3, "name": "Foundation walls", "level": 1, "duration": 6,
      "predecessors": [{ "predecessor": 2, "type": "FS", "lag": 1 }] }
  ]
}
```

- Dates are `YYYY-MM-DD`. `workdays` uses 1 for Monday through 7 for Sunday.
- `duration` is in working days; 0 makes a milestone.
- A row followed by deeper `level` rows is a summary: its dates roll up from
  them, and it can't have links or its own duration.
- `predecessors` live on the successor. `type` is FS, SS, FF, or SF; `lag` is
  in working days and may be negative.
- `startNoEarlierThan` holds a task back; leave it out to start as soon as the
  logic allows.
- Progress: `percent`, `actualStart`, `actualFinish`. Actual dates override
  the logic. An actual finish means 100%.
- `baselineStart` and `baselineFinish` are the plan progress is compared to.
  Keep them unless the user asks to re-baseline.
- `uid` must be unique and stay the same when rows move; links refer to it.
- `statusDate` is the "as of" date for progress and the look-ahead; leave it
  out to use today.

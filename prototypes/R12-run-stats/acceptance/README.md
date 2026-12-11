# R12 hand-worked example

Made-up app, agents and tasks. Erlang worked out the expected values by hand, and no official solution exists. `desktop/tests.cpp` (`statsAcceptance`) checks that the viewer's calculation gives exactly these values.

- `activity-log.local.txt`: the log. Its times are UTC, so subtract 5 hours for Montreal.
- `example-state.js`: the snapshot, last updated Dec 9, 2026, 10:00 AM.

To see it, run this from the folder that holds `AgentHub.exe`, then press `M` and `7`:

```
.\AgentHub.exe --snapshot .\prototypes\R12-run-stats\acceptance\example-state.js
```

## What happens (Montreal time)

| Day | Time | Programmer | Designer |
|---|---|---|---|
| Dec 8 | 8:00 AM | No open tasks | No open tasks |
| | 9:00 AM | T1 and T2 open. Session A starts working. | |
| | 9:30–9:45 AM | Waits for an answer | |
| | 10:30 AM | T1 closed | |
| | 11:00 AM | Session A ends | |
| | 11:20 AM | T2 closed | |
| | 1:00 PM | | T5 open. Session A starts working. |
| | 1:25–1:50 PM | | Stops, with T5 still open |
| | 2:00–2:05 PM | Watcher off | Watcher off |
| | 2:10 PM | | T5 closed |
| | 2:20 PM | | Session A ends |
| | 8:00 PM | | T6 open, not started |
| Dec 9 | 6:00–6:45 AM | Watcher off | Watcher off |
| | 7:00 AM | T3 and T4 open. Session B works until 7:50. | |
| | 7:30 AM | Session C works until 8:20, overlapping B | |
| | 7:40 AM | T3 closed | |
| | 8:00 AM | | Session B starts working |
| | 8:55–9:10 AM | | Waits for an answer |
| | 9:05 AM | Session C works again until 9:30 | |
| | 9:15 AM | | T7 open |
| | 9:20 AM | T4 closed | |
| | 9:40 AM | | T7 closed |
| | 9:50 AM | | T6 closed, session B ends |

## Today: midnight to 10:00 AM, 600 minutes

| | Programmer | Share | Designer | Share |
|---|---|---|---|---|
| Busy | 7:00–8:20 is 80 + 9:05–9:30 is 25 = 105 | 105/600 = **17.5%** | 8:00–8:55 is 55 + 9:10–9:50 is 40 = 95 | 95/600 = 15.83 = **15.8%** |
| Waiting | 12:00–6:00 is 360 + 6:45–7:00 is 15 + 9:30–10:00 is 30 = 405 | 405/600 = **67.5%** | 9:50–10:00 = 10 | 10/600 = 1.67 = **1.7%** |
| Blocked | 8:20–9:05 (T4 open) = 45 | 45/600 = **7.5%** | 12:00–6:00 is 360 + 6:45–8:00 is 75 + 8:55–9:10 is 15 = 450 | 450/600 = **75.0%** |
| Unknown | 6:00–6:45 = 45 | 45/600 = **7.5%** | 6:00–6:45 = 45 | 45/600 = **7.5%** |
| Total | 105 + 405 + 45 + 45 = 600 | | 95 + 10 + 450 + 45 = 600 | |
| Handled | T3, T4 | **2 tasks** | T7, T6 | **2 tasks** |

Programmer's sessions B and C overlap from 7:30 to 7:50. Those 20 minutes count once.

## Previous session

- **Programmer:** session A, Dec 8, 9:00–11:00 AM, 120 minutes. The current session is C, the latest to start. B doesn't count as previous, because it ended after C started.
- **Designer:** session A, Dec 8, 1:00–2:20 PM, 80 minutes. The current session is B.

| | Programmer | Share | Designer | Share |
|---|---|---|---|---|
| Busy | 9:00–9:30 is 30 + 9:45–11:00 is 75 = 105 | 105/120 = **87.5%** | 1:00–1:25 is 25 + 1:50–2:00 is 10 + 2:05–2:20 is 15 = 50 | 50/80 = **62.5%** |
| Waiting | 0 | **0%** | 0 | **0%** |
| Blocked | 9:30–9:45 = 15 | 15/120 = **12.5%** | 1:25–1:50 (T5 open) = 25 | 25/80 = 31.25 = **31.3%** |
| Unknown | 0 | **0%** | 2:00–2:05 = 5 | 5/80 = 6.25 = **6.3%** |
| Total | 105 + 15 = 120 | | 50 + 25 + 5 = 80 | |
| Handled | T1 during it, T2 after it but before B starts on Dec 9 | **2 tasks** | T5 | **1 task** |

The Designer's shares total 100.1%, because each is rounded on its own.

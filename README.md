# AgentHub_Viewer
View Your Agents Working

Agent Hub shows the SimulationDev App team on an office floor and tracks local agent activity, assignments, and project status.

Open `index.html` to see the five configured roles: Designer, Programmer, Project Manager, Student, and Visual Designer. Their definitions are included in `.codex/agents` and `.claude/agents`. The definitions are for use in SimulationDev App and refer to that project's files.

## Live activity on Windows

Keep a local checkout of SimulationDev App next to this repository, or set `AGENTHUB_PROJECT` in PowerShell to its full path. From this repository, start the watcher:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\watch-office.ps1
```

The watcher reads local Codex and Claude Code session records and writes `office-state.js`. Keep the generated file local, since it can contain chat and assignment history.

For the management view with local token collection, build and run the loopback host with the .NET 11 SDK in a second terminal. Set `AGENTHUB_PROJECT` there too if the checkouts are in different parent folders.

```powershell
dotnet run --project .\workspace\HubWorkspace.csproj
```

Open [the local management dashboard](http://127.0.0.1:46831/index.html#management). Token collection uses the collector in your SimulationDev App checkout.

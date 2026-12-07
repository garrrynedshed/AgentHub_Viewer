# AgentHub_Viewer
View Your Agents Working

Agent Hub shows the SimulationDev App team on an office floor and tracks local agent activity, assignments, and project status.

Open `index.html` to see the five configured roles: Designer, Programmer, Project Manager, Student, and Visual Designer. Their definitions are included in `.codex/agents` and `.claude/agents`. The definitions are for use in SimulationDev App and refer to that project's files.

## Windows app

See the [guide with screenshots](guide/README.md).

`AgentHub.exe` is a native C++ app for Windows 10 and 11. It shows the live office, each agent's work as it happens, and the management pages in one window.

Keep a local checkout of SimulationDev App next to this repository, or set the `AGENTHUB_PROJECT` environment variable to its full path. Then open `AgentHub.exe` from this folder. It starts the watcher for you. The app is not code-signed, so Windows may ask you to confirm the first time.

**Update token usage** needs the local host described below to be running.

The source is in `desktop`. To build it, close the app and run:

```powershell
winget install BrechtSanders.WinLibs.POSIX.UCRT
```

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\desktop\build.ps1
```

## Live activity in the browser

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

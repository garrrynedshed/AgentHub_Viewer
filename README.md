# AgentHub_Viewer
View Your Agents Working

Agent Hub shows the SimulationDev App team on an office floor and tracks local agent activity, assignments, and project status.

Open `index.html` to see the five configured roles: Designer, Programmer, Project Manager, Student, and Visual Designer. Their definitions are included in `.codex/agents` and `.claude/agents`. The definitions are for use in SimulationDev App and refer to that project's files.

## December 8, 2026 development recap

The team built and tested these changes in the local AgentHub Viewer v2 workspace. This recap documents that development build. The downloadable executable in this repository is from an earlier revision.

- **Agent Studio.** Customize and preview a worker type's ThatAI badge, save it across office floors, and use **Find on the office floor** to select a matching agent. Skill cards show role summaries and their sources.
- **Claude Code and Codex activity.** Role details show each session's provider, assignment, and latest update in plain language. **View live work** and **View latest work** show states such as running a command, waiting for input, or finishing a turn. The watcher recognizes newer Codex session metadata and discovers Claude Code main and subagent sessions across the configured and discovered workspaces.
- **Roles and delegation.** The local viewer includes six SimulationDev App Codex role definitions, including GitHub. The live office shows which Codex session delegated work and which sessions it delegated to.
- **Skills across tools.** The Codex tab lists role instructions and skills from workspace and personal folders. **Current work** and **Live work** show recorded skill loads and successful reads for the current Codex turn. **Enable for Claude Code** writes a project-local skill reference and configures an existing Claude Code role to preload it on its next launch.
- **Team workflow.** The Project Manager assigns an initiative lead, specialists acknowledge handoffs, and milestone reviews capture decisions and follow-up checks. The R10 Agent Studio pilot used this workflow to resolve a badge-reset design discrepancy.

The native C++ build and tests passed. The team checked the badge workflow and skill tabs in the Windows app, confirmed both providers in the live feed, and tested creation of the Claude Code skill files in a temporary workspace. A live Claude Code launch with the enabled skill remains unverified.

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

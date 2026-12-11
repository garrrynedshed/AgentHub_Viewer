# AgentHub Viewer v3
View Your Agents Working

AgentHub shows the Claude Code and Codex agents working in your projects as a team on an office floor. You see who is working, who is waiting for you, what each one is doing, and how much each has handled.

This is the public version, on the `public` branch. It isn't set up for any particular computer or project, and it only shows what you choose:

- **You connect the folders.** Until you connect a project folder, AgentHub reads nothing. After that, it reads only the Claude Code and Codex session records for those folders.
- **You add the agents.** AgentHub lists the roles it finds in your sessions, and you choose which ones to add. You can rename an agent, choose its badge and room, or remove it.
- **It only reads.** AgentHub never changes your project files, runs commands in them, opens other apps or connects to the internet. The one exception is **Guide**, which opens the guide in your browser.

## Get started

1. Download or clone this repository, on the `public` branch.
2. Open `AgentHub.exe` on Windows 10 or 11. The app is not code-signed, so Windows may ask you to confirm the first time.
3. Click **Connect a folder** and choose a project folder where you use Claude Code or Codex.
4. Under **Agents**, click **Add** beside the roles you want on the floor.

See the [guide](guide/README.md) for the live office, Agent Studio, Live work and the Management pages.

## What AgentHub reads

| What | Where |
| --- | --- |
| Claude Code sessions started in a connected folder | `%USERPROFILE%\.claude\projects\` |
| Codex sessions that ran in a connected folder or a folder inside one | `%USERPROFILE%\.codex\sessions\` |
| Role and skill files | `.claude` and `.codex` in each connected folder, and `.agents/skills` |
| Idea board, task list and requirements, if your project keeps them | `board/`, `dashboard/tasks.json`, `dashboard/tokens.json` and `project/requirements.md` in each connected folder |

AgentHub writes only next to `AgentHub.exe`:

- **Your choices:** `connections.local.json`, `office-layout.local.txt` and `badge-settings.json`.
- **What the watcher sees:** `office-state.js` and `activity-log.local.txt`. The activity log keeps 30 days.

These files can contain chat history and folder paths. Keep them out of anything you share. They are listed in `.gitignore`.

## How it works

`AgentHub.exe` starts `watch-office.ps1` in the background. Every few seconds, the watcher reads the session records for your connected folders and writes `office-state.js`. The app reads that file and shows only the agents you added.

To see the app with made-up data, run:

```powershell
.\AgentHub.exe --snapshot .\prototypes\R12-run-stats\acceptance\example-state.js
```

## Build

The source is in `desktop`. Install the compiler once:

```powershell
winget install BrechtSanders.WinLibs.POSIX.UCRT
```

Then close the app and run the tests and build:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\desktop\build.ps1
```

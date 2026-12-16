# AgentHub Viewer v4
View Your Agents Working

Agent Hub shows the SimulationDev App team on an office floor and tracks local agent activity, assignments, and project status.

The viewer groups recorded Claude Code and Codex sessions by role. Select a role to see each active session’s provider, assignment, and latest update in plain language. Choose **View live work** or **View latest work** to follow a specific session and see when it is waiting for input, has finished its last turn, or has stopped. Its local `.codex/agents` folder contains the six SimulationDev App roles and the AgentHub Viewer Project Lead role.

## Agent communication strategy

The Project Manager and Project Lead share responsibility for each initiative from kickoff through delivery. Form a team around a requirement or outcome, then release its members when the customer accepts the work or the Project Manager closes the assignment.

| Role | Decision rights and responsibilities |
| --- | --- |
| Customer | Owns priorities, requirements, acceptance criteria, and final acceptance. Decides escalations that change what will be delivered. |
| Project Manager | Names a lead from the Lead-eligible agents in `board/pm-record.json`. Plans the work with the lead, reviews progress and evidence at each checkpoint, helps resolve blockers, and keeps the customer informed. |
| Project Lead | Plans the work with the manager, coordinates day-to-day handoffs, integrates contributions, and collects delivery evidence. |
| Specialists | Own decisions and checks in their discipline. Coordinate directly when the active chat supports it. Use the shared assignment record or ask the lead to relay when direct communication is unavailable. |

For a floor-plan initiative, the Designer can lead the workflow, the Programmer can own implementation and test evidence, and the Student can run a first-user trial. Bring in the Visual Designer when the work includes artwork or motion. The Project Manager brings the integrated result to the customer for acceptance.

### Assign, hand off, and escalate

1. **Assign.** At kickoff, the manager and lead agree on scope, acceptance checks, contributor ownership, and checkpoints. In the SimulationDev App brief under `project/briefs/`, record the requirement ID, acceptance check, manager, lead, contributors, dependencies, and next checkpoint. Use the same requirement version for everyone and keep one `dashboard/tasks.json` entry per tracked assignment with its owner, status, and evidence.
2. **Hand off.** Include the task ID, sender, receiver, requested action, artifact or evidence link, and due checkpoint. The receiver acknowledges ownership and flags any missing input. Record changes in ownership, blockers, or decisions on the assignment so everyone can see the current state.
3. **Review and escalate.** The manager and lead use each checkpoint to review progress, resolve blockers, and confirm next actions. Raise blockers that threaten delivery as soon as they surface. The manager and lead agree on a recommendation when priorities, scope, or acceptance criteria need to change, and the manager brings it to the customer for a decision. Record decisions in `project/log.md` and point the affected assignments to them.
4. **Deliver.** The manager and lead review the delivery evidence together. The manager presents the result to the customer for final acceptance.

### Improve the workflow

At the end of each milestone, the Project Manager and initiative leads review handoff delays, rework, and first-review acceptance. Start with the task records and available evidence. Pick one change to try, record its owner and success measure in `project/log.md`, and set a checkpoint for the next milestone. At that checkpoint, compare the result with the prior milestone and record whether to keep, revise, or drop the change. For example, try adding a test-data link to each handoff and compare how many handoffs are returned for missing inputs.

## December 8, 2026 development recap

The team built and tested these changes in the local AgentHub Viewer v2 workspace. This recap documents that development build.

- **Agent Studio.** Customize and preview a worker type's ThatAI badge, save it across office floors, and use **Find on the office floor** to select a matching agent. Skill cards show role summaries and their sources.
- **Claude Code and Codex activity.** Role details show each session's provider, assignment, and latest update in plain language. **View live work** and **View latest work** show states such as running a command, waiting for input, or finishing a turn. The watcher recognizes newer Codex session metadata and discovers Claude Code main and subagent sessions across the configured and discovered workspaces.
- **Roles and delegation.** The local viewer includes six SimulationDev App Codex role definitions, including GitHub. The live office shows which Codex session delegated work and which sessions it delegated to.
- **Skills across tools.** The Codex tab lists role instructions and skills from workspace and personal folders. **Current work** and **Live work** show recorded skill loads and successful reads for the current Codex turn. **Enable for Claude Code** writes a project-local skill reference and configures an existing Claude Code role to preload it on its next launch.
- **Team workflow.** The Project Manager assigns an initiative lead, specialists acknowledge handoffs, and milestone reviews capture decisions and follow-up checks. The R10 Agent Studio pilot used this workflow to resolve a badge-reset design discrepancy.

The native C++ build and tests passed. The team checked the badge workflow and skill tabs in the Windows app, confirmed both providers in the live feed, and tested creation of the Claude Code skill files in a temporary workspace. A live Claude Code launch with the enabled skill remains unverified.

## Windows app

See the [guide with screenshots](guide/README.md).

## Changes in v4

- Press **W** for recorded requests. Choose **Read the records** on a delivery to inspect its test, result and missing evidence. Press **Esc** to go back.
- Open **Ideas** or **Promotions** for the card view. Promotion decisions stay local until the project manager records them.
- After at least 15 minutes away, review replies, closed tasks, stops and recording gaps under **While you were away**. Dismiss the card when finished. The Viewer uses elapsed Windows idle time and stores the timing locally.
- Press **Ctrl+F** to find an agent, task, requirement or idea by name or ID in any app.
- Names appear beside agents on the floor when there is room. **Details** shows how long a verified Codex reply has been open.
- Click the computer of an agent sitting at a desk to see what it is working on, its latest step and its recorded demo. For an agent without a desk, select it and press **C**. A demo shows when the `evidence` of one of its tasks in `dashboard/tasks.json` names it, for example `Demo: design/page.html`. **Open demo** opens web pages from that app's folder in your browser.
- **Promotions** lists the approvals that the project manager has not recorded yet. Use **Decline** to turn an idea down. It promotes nobody.

### Privacy

The Viewer masks recognized keys and passwords in activity and new conversation exports. It cannot detect every secret. Keep snapshots, local activity logs, office layouts, decision files and exported conversations private. The original session records are unchanged.

For an upgrade, close the Viewer and stop its previous watcher before replacing the app and its companion files. Keep your local settings. Start the new copy from the repository folder.

`AgentHub.exe` is the native C++ AgentHub Viewer v4 for Windows 10 and 11. It shows the live office, each agent's work as it happens, and the management pages in one window. Select an agent in the live office to see active Codex delegation links recorded for its role.

The floor grows as the Project Manager gives promoted agents offices, and idle agents wait in the lounge. The idea board shows open ideas, completed ideas and the promotions they led to. Agents in the lounge aren't talking to each other: a lounge session runs only when you ask for one, and it uses AI tokens. See [Offices and the lounge](guide/README.md#offices-and-the-lounge). Each workspace keeps its own floor. An assigned office shows **Office** on its sign. Select an agent to see its assignment.

Open **Skills and badge** from an agent's details, then choose **Codex** in Agent Studio to see its role description and the workspace and personal skill files. **Show sources** displays the local path for each entry. The **Claude Code** tab shows the reviewed role summary, plus the role and skill descriptions from the `.claude` folder next to `AgentHub.exe`.

**Current work** and **Live work** show skills that the Codex session log records loading or reading during that turn. To give a Claude Code subagent the same skill, select its role in Agent Studio and click **Enable for Claude Code** beside the skill. AgentHub adds a local project skill that points to the original and adds it to that role's preload list. It applies when the subagent launches. Use this with an existing project Claude Code role.

Keep a local checkout of SimulationDev App next to this repository, or set the `AGENTHUB_PROJECT` environment variable to its full path. Then open `AgentHub.exe` from this folder. It starts the watcher for you. The app is not code-signed, so Windows may ask you to confirm the first time.

**Update token usage** needs the local host described below to be running.

**Agent stats**, the seventh Management page, shows how much of its time each agent spent busy, waiting or blocked, and how much it handled, today or in its previous session. It reads `activity-log.local.txt`, which the watcher keeps. Press `M`, then `7`. `Left` and `Right` switch between the two, and `Escape` returns to the Live office from any Management page.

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

## Agent Studio in the Windows app

Open **Agent Studio** to change a worker type's ThatAI badge and read its skill card. The **Skills and badge** button in agent details opens the corresponding type. Save applies the look across offices and keeps it after restarting. **Find on the office floor** selects a matching live role. Keep `studio-skills.json` alongside `AgentHub.exe` for skill summaries and source references.

The [Agent Studio design notes](https://github.com/garrrynedshed/SimulationDev_App/blob/a1ddf38ee54123c51bd2138411f268cadac43e92/SimulationDev_App/design/hub-agent-studio/notes.md) describe the badge controls and skill sources.

Browse the Hub role definitions for [Claude](https://github.com/garrrynedshed/AgentHub_Viewer/tree/main/.claude/agents) and [Codex](https://github.com/garrrynedshed/AgentHub_Viewer/tree/main/.codex/agents).

# AgentHub guide

How to use the AgentHub Windows app. You can also read this as a [web page](https://garrrynedshed.github.io/AgentHub_Viewer/guide/).

The screenshots use a made-up team and made-up projects.

## Start the app

1. Download or clone this repository.
2. Keep a checkout of SimulationDev App in the same parent folder, or set the `AGENTHUB_PROJECT` environment variable to its full path.
3. Open `AgentHub.exe`. The app is not code-signed, so Windows may ask you to confirm the first time.

The app starts the watcher that reads your local Codex and Claude Code sessions. The first update can take about 20 seconds. The label at the top right then changes to **Live**.

## Live office

![The floor plan, agent list, agent details and activity feed](screenshots/live-office.png)

- **Workspaces:** each card along the top is a project. Click one to see its agents.
- **Floor plan:** each square is an agent role, in the room that matches its job. Agents that are working together move to the meeting room. Point at a square for a summary, or click it for details.
- **Agents:** the list shows each role's status and when it was last active. A green dot means working, amber means collaborating or waiting for you, and gray means inactive.
- **Details:** the panel at the lower right shows current work and completed turns. Click a turn to read its result.
- **Activity and Assignments:** the panel at the bottom lists recent events, which you can filter by agent, or the project's assignments.

## Live work

![The steps an agent has taken, newest first](screenshots/live-work.png)

Click **Live work** above the floor plan to follow one agent. You see its messages, the commands and tools it uses, and the results, newest first. The view checks for new steps every two seconds.

Use the buttons at the top to switch between agents that are working now. Choose any other agent in the list to see its latest session.

Messages between Codex agents are encrypted in their logs, so they show as "(encrypted)".

## Answer a request

![A designer waiting for an answer](screenshots/request.png)

An amber banner appears when an agent needs your input or approval. Click it to go to that agent. If several are waiting, each click moves to the next one.

For a Codex agent, the button in the details panel opens its thread in Codex. For a Claude agent, the panel names the session to answer in.

## Management

Click **Management** at the top. Rows with an arrow open to show more.

### Overview

Pending requests, project KPIs, what each workspace is doing, and whether its Git branch is up to date.

![The Overview page](screenshots/management-overview.png)

### Assignments

How much assigned work is complete, by agent and by assignment.

![The Assignments page with one agent's tasks open](screenshots/management-assignments.png)

### Requirements

Must-have requirements that still need work. Choose **All requirements** for the full list, or open a row to see which agents contributed.

![The Requirements page with one requirement open](screenshots/management-requirements.png)

### AI usage

Recorded AI tokens for each agent. **Update token usage** collects new totals. It needs the local host described in the [main README](../README.md).

![The AI usage page](screenshots/management-usage.png)

### Agents

Every agent role with its current work, then the latest result from each session.

![The Agents page](screenshots/management-agents.png)

### Activity

Deliveries and their review status, then recent activity across all workspaces.

![The Activity page](screenshots/management-activity.png)

## Keyboard shortcuts

| Key | Live office | Management |
| --- | --- | --- |
| `M` | Open Management | Return to Live office |
| `L` | Switch between Floor plan and Live work | |
| `1` to `9` | Choose a workspace | Choose a page (`1` to `6`) |
| Up and Down | Choose an agent | Scroll |
| Page Up and Page Down | | Scroll faster |

## If something looks wrong

- **"Waiting for the first agent snapshot" does not go away:** the watcher cannot find SimulationDev App. Check step 2 of [Start the app](#start-the-app).
- **"Disconnected":** updates have stopped. The app tries to restart the watcher every 30 seconds.
- **A busy agent shows "No recent activity":** it has not logged anything for two minutes, often because it is waiting for a long command.
- **A Claude chat is missing:** the app tracks Codex sessions and the subagents that Claude Code starts, not main Claude chats.

## Privacy

The app reads session records on your computer and does not upload them. `office-state.js` can contain chat and assignment history, so keep it out of anything you share. Check your own screenshots before you post them.

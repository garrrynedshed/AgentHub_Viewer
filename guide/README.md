# AgentHub guide

How to use the AgentHub Windows app. It covers AgentHub Viewer v3, as of December 11, 2026. You can also read this as a [web page](https://garrrynedshed.github.io/AgentHub_Viewer/guide/).

The screenshots use a made-up team and made-up projects.

## Start the app

1. Download or clone this repository.
2. Keep a checkout of SimulationDev App in the same parent folder, or set the `AGENTHUB_PROJECT` environment variable to its full path.
3. Open `AgentHub.exe`. The app is not code-signed, so Windows may ask you to confirm the first time.

The app starts the watcher that reads your local Codex and Claude Code sessions. The first update can take about 20 seconds. The label at the top right then changes to **Live**.

## Live office

![The floor plan, agent list, agent details and activity feed](screenshots/live-office.png)

- **Workspaces:** each card along the top is a project. Click one to see its agents.
- **Floor plan:** each square is an agent role, in its own office or the room that matches its job. Agents that are working together move to the meeting room, unless they have their own office. Point at a square for a summary, or click it for details.
- **Agents:** the list shows each role's status and when it was last active. A green dot means working, amber means collaborating or waiting for you, and gray means inactive.
- **Details:** the panel at the lower right shows current work, the skills a Codex agent loaded, who a Codex session delegated work to, and completed turns. Click a turn to read its result.
- **Activity and Assignments:** the panel at the bottom lists recent events, which you can filter by agent, or the project's assignments.
- **Pause updates:** stops the app from refreshing. Choose **Resume updates** to catch up.

### Offices and the lounge

![Ada and Ben face to face in the lounge, with an idle agent on the sofa](screenshots/lounge.png)

- **New offices:** ask the Project Manager to give a promoted agent an office, and name the room to put it beside. The app adds it to the floor, with a lounge if you don't have one. Rooms shrink to stay in view.
- **Add a room:** click a plus sign. To add several, choose **Place offices** and drag a box over empty cells. The floor holds up to 30 rooms.
- **Change a room's type:** click the three dots on a room you added. Choose **Office**, **Meeting room**, **Workshop**, **Lounge** or **Unassigned**.
- **Choose where an agent works:** select the agent and click **Assign office**. **Automatic** goes back to the usual room.
- **Resize or recolor the floor:** click **Grid setup** and choose a size, or a color set under **Colors**.
- **Move or delete a room:** drag a room to another cell. To delete one that was added, click its three dots and choose **Delete room**. A deleted office stays deleted unless the Project Manager records it again.
- **Lounge:** an agent that has an agent file in the project goes there two minutes after they finish or stop, and leaves when they get work. Agents sitting there are idle. They aren't talking to each other.
- **Lounge sessions:** two or three agents work out an idea together, and the room's sign names them. To start one, ask AgentHub Viewer's Project Manager in Claude Code. Sessions run only when you ask, and they use AI tokens. You get a team idea on the idea board, or the reason there isn't one.

### Task board and org chart

Point at the TV in the Meeting Room for a summary, or click it to open the **Task board**.

- **Project board:** who is working now and which tasks are open, by app and team. Click a person to see them on the floor. It fills in by itself.
- **Idea board:** see [Idea board](#idea-board).

Click the chart in the Project Management office to open the **Org chart**. It shows the departments, their agents and the current Project Leads. Use the buttons at the top to filter by app, or by Claude Code and Codex. Click someone who is working to see them on the floor, or anyone else for their rank and promotion history.

### Idea board

Click the TV in the Meeting Room and choose **Idea board**, or click the coffee table in the lounge.

![Open ideas, completed ideas and ideas not going ahead](screenshots/idea-board.png)

- **Open ideas:** selected, under review, posted or parked.
- **Completed ideas:** you accepted the finished work.
- **Not going ahead:** not selected or withdrawn. Hidden when empty.

A line such as "Promotion: Ada: Student to Specialist, Dec 1" shows who an idea promoted. If you select a team idea, every agent it names is promoted.

## Agent Studio

Click **Agent Studio** at the top, or **Skills and badge** in an agent's details. Then choose a worker type on the left.

- **Badge:** choose a color, lanyard and background, then **Save badge**. The change shows on every floor and stays after a restart. Colors other types use are not listed.
- **Undo:** **Cancel edits** brings back the saved badge. **Reset default** previews the default one, and you still need to save it. If another type uses the default color, yours is kept.
- **Find on the office floor:** goes to an agent of that type.

**Role skills**, on the right, has two tabs. **Show sources** adds the files behind each entry.

- **Claude Code:** what the role does, plus the Claude Code skills in the folder that holds `AgentHub.exe`.
- **Codex:** the Codex role, plus the skill files from your workspace and personal folders. **Enable for Claude Code** gives that skill to the matching Claude Code role the next time it starts. The role must already have a Claude Code file.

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

Recorded AI tokens for each agent. **Update token usage** collects new totals. It needs the local host described in the [main README](../README.md). The picture below uses sample data, which hides that button.

![The AI usage page](screenshots/management-usage.png)

### Agents

Every agent role with its current work, then the latest result from each session.

![The Agents page](screenshots/management-agents.png)

### Activity

Deliveries and their review status, then recent activity across all workspaces.

![The Activity page](screenshots/management-activity.png)

### Agent stats

How each agent spent its time, and how much it handled. Choose **Today** or **Previous session**.

- **Busy:** working on a task, or a lead waiting on its own helpers.
- **Waiting:** no open tasks.
- **Blocked:** has open tasks but is not working on them. That includes tasks it has not started, as well as waiting for your reply.
- **Unknown:** AgentHub was not recording.
- **Handled:** finished tasks. Projects without a task list count turns instead, and their waiting and blocked time is unknown. **Not counted** means there is not enough recorded data.

![The Agent stats page](screenshots/management-stats.png)

## How AgentHub decides

### An agent's status

The app works down this list and shows the first status that fits. An agent with several sessions counts as one.

| Status | When |
| --- | --- |
| **Disconnected** | No update has arrived for 15 seconds. |
| **Awaiting response** | It asked you a question, or a Codex agent needs your approval. |
| **Collaborating** | It exchanged work or messages with another agent in the last 30 seconds. |
| **Working** | It is in the middle of a turn and logged something in the last two minutes. |
| **No recent activity** | It is in the middle of a turn but has logged nothing for two minutes. |
| **Idle** | None of the above. |

The app can miss an agent that is waiting for you. Claude Code permission prompts and questions asked in ordinary chat are not recorded as requests, so that agent can show **No recent activity** or **Idle** instead. A Claude Code helper that logs nothing for 15 minutes is treated as no longer working.

### Where an agent goes

The first rule that fits wins. While the app is disconnected, nobody moves.

1. **In a lounge session:** the lounge, or the Meeting Room if there is no lounge.
2. **Finished or stopped at least two minutes ago:** the lounge, if it has an agent file in the project and none of its helpers is running. Each lounge seats eight. When they are full, the agents that finished most recently get the seats.
3. **Has an office:** the one you chose with **Assign office**, or the one the Project Manager recorded.
4. **Collaborating:** the Meeting Room.
5. **Anyone else:** the room for its role. Leads and managers go to Project Management, designers to Design Studio, programmers to Engineering, students to Student Office, and everyone else to Operations. A promoted agent goes by its new role.

### When an office is added

- **Needed:** a promotion, an agent file, and a Project Manager record that names the room to go beside.
- **Where:** right of that room, then below, left or above. If all four are taken, the nearest free space.
- **Your choice wins:** if you already assigned that agent an office, no room is added.
- **Lounges:** one comes with the first office, then with the fifth, ninth and so on, unless you already have enough.

### Who decides what

| Who | Decides |
| --- | --- |
| **You** | Priorities, requirements, which ideas to select, who is promoted, when a lounge session runs, what is uploaded to GitHub, and whether finished work is accepted. |
| **Project Manager** | Which Lead-eligible agent leads each project. Records your decisions and reviews evidence. |
| **Project Lead** | Day-to-day handoffs and how the pieces fit together. |
| **Specialists** | Methods and checks in their own field. |

- **Ideas:** agents can post, park or withdraw their own. After that, the Project Manager's newest record of your decision counts.
- **Promotions:** Student, then Specialist, then Lead-eligible. Selecting an idea promotes the agents it names.

### When work is ready to build

The Project Manager scores each requirement out of 100. Each check earns all of its points or none.

| Check | Points | Earned when |
| --- | --- | --- |
| **Clear** | 25 | You confirm the written version. |
| **Testable** | 20 | You agree to a test that can be measured. |
| **Feasible** | 25 | There is an approach, an estimate that fits your limits, and a working prototype or similar past work. |
| **Designed** | 10 | You approve the design, or agree none is needed. |
| **Proven** | 20 | The test passes on the real software. |

- **The gate:** building starts at 70 points. Below that, it needs a separate yes from you.
- **Blockers:** an unresolved blocker holds the score at 60 or less.
- **Project confidence:** the lowest score among the must-haves, not the average.
- **Changes:** if a requirement changes, you confirm it and its test again.
- **Finished:** only when it is proven and you accept it.

### How Agent stats counts time

- **One state at a time:** Busy comes first, then Blocked, then Waiting. Anything else is Unknown.
- **Leads:** busy while any of their helpers is busy.
- **Quiet turns:** a turn with nothing logged for 15 minutes counts as ended at its last entry.
- **Gaps:** if AgentHub stops recording for more than a minute, that time is Unknown.
- **History:** recorded activity is kept for 30 days.

## Keyboard shortcuts

| Key | Live office | Management |
| --- | --- | --- |
| `M` | Open Management | Return to Live office |
| `L` | Switch between Floor plan and Live work | |
| `S` | Open Agent Studio | Open Agent Studio |
| `1` to `9` | Choose a workspace | Choose a page (`1` to `7`) |
| Left and Right | | Agent stats: Today or Previous session |
| `Esc` | Close the task board or org chart, or stop placing or moving a room | Return to Live office |
| Up and Down | Choose an agent | Scroll |
| Page Up and Page Down | | Scroll faster |

In Agent Studio, `Tab` or Up and Down move between controls, `Enter` selects, `Ctrl+S` saves the badge, Page Up and Page Down scroll the skills, and `Esc` returns to Live office.

## If something looks wrong

- **"Waiting for the first agent snapshot" does not go away:** the watcher cannot find SimulationDev App. Check step 2 of [Start the app](#start-the-app).
- **"Disconnected":** updates have stopped. The app tries to restart the watcher every 30 seconds.
- **A busy agent shows "No recent activity":** it has not logged anything for two minutes, often because it is waiting for a long command.
- **A Claude chat is missing:** main chats show as Project lead. The app finds Claude chats in SimulationDev App, its own folder and any folder where you have used Codex.
- **"Office waiting":** if the floor is full, delete a room you don't need. If the floor could not be saved, the app keeps trying.

## Privacy

The app reads session records on your computer and does not upload them. `office-state.js` can contain chat and assignment history, so keep it out of anything you share. Check your own screenshots before you post them.

## Agent Studio design preview

Download the [Agent Studio mockup](https://github.com/garrrynedshed/SimulationDev_App/blob/a1ddf38ee54123c51bd2138411f268cadac43e92/SimulationDev_App/design/hub-agent-studio/mockup.html) using **Download raw file**, then open it in a browser. Choose a worker type, change its badge color, save it and find its marker on the office floor. Edits last for the current preview session. The [design notes](https://github.com/garrrynedshed/SimulationDev_App/blob/a1ddf38ee54123c51bd2138411f268cadac43e92/SimulationDev_App/design/hub-agent-studio/notes.md) explain the prototype controls, role summaries and source citations.

Browse the Hub role definitions for [Claude](https://github.com/garrrynedshed/AgentHub_Viewer/tree/main/.claude/agents) and [Codex](https://github.com/garrrynedshed/AgentHub_Viewer/tree/main/.codex/agents).

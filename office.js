"use strict";

const canvas = document.querySelector("#plan");
const ctx = canvas.getContext("2d");
const rooms = [
  [28, 30, 242, 172, "PROJECT MANAGEMENT", "#385264"],
  [290, 30, 252, 172, "DESIGN STUDIO", "#4b4568"],
  [562, 30, 242, 172, "ENGINEERING", "#355965"],
  [28, 289, 242, 177, "STUDENT OFFICE", "#3a5554"],
  [290, 289, 252, 177, "MEETING ROOM", "#5a4c58"],
  [562, 289, 242, 177, "OPERATIONS", "#3f4e66"],
];

function rect(x, y, w, h, color) {
  ctx.fillStyle = color;
  ctx.fillRect(x, y, w, h);
}

function label(value, x, y, color = "#cbd7e6", size = 11) {
  ctx.fillStyle = color;
  ctx.font = '600 ' + size + 'px "IBM Plex Mono", monospace';
  ctx.fillText(value, x, y);
}

function tiles(x, y, w, h, base, alternate) {
  rect(x, y, w, h, base);
  for (let row = 0; row < h; row += 16) {
    for (let col = 0; col < w; col += 16) {
      if ((row + col) % 32 === 0) {
        rect(x + col, y + row, Math.min(16, w - col), Math.min(16, h - row), alternate);
      }
    }
  }
}

function plant(x, y) {
  rect(x + 2, y + 4, 19, 20, "#17212c");
  rect(x, y + 6, 19, 15, "#795d59");
  rect(x + 2, y + 8, 15, 11, "#344f48");
  rect(x + 6, y, 7, 16, "#52957a");
  rect(x + 2, y + 5, 15, 7, "#70b591");
  rect(x + 7, y + 4, 5, 5, "#a4cda0");
}

function chair(x, y, color = "#667a99") {
  rect(x + 2, y + 3, 20, 19, "#182132");
  rect(x + 2, y, 16, 16, color);
  rect(x, y + 4, 20, 9, color);
  rect(x + 3, y + 14, 14, 4, "#344258");
}

function desk(x, y, screen = "#73a8c6") {
  rect(x + 4, y + 6, 94, 38, "#17212d");
  rect(x, y, 94, 39, "#9a7464");
  rect(x, y, 94, 4, "#c39a81");
  rect(x + 3, y + 34, 88, 3, "#6d554f");
  rect(x + 29, y + 4, 34, 17, "#182331");
  rect(x + 32, y + 6, 28, 11, "#2b465b");
  rect(x + 35, y + 9, 19, 2, screen);
  rect(x + 35, y + 13, 12, 1, screen);
  rect(x + 43, y + 21, 7, 4, "#232c38");
  rect(x + 35, y + 28, 22, 3, "#d2c0ae");
  rect(x + 76, y + 11, 9, 11, "#d2b78f");
  rect(x + 79, y + 13, 4, 1, "#9f816d");
  chair(x + 37, y + 45);
}

function shelf(x, y) {
  rect(x + 2, y + 5, 49, 21, "#17212d");
  rect(x, y, 49, 21, "#6e5961");
  rect(x + 3, y + 4, 43, 12, "#373247");
  ["#aa826c","#6e9d99","#8477a0","#c0a181","#79a0bd","#a47687"].forEach((color, index) => {
    rect(x + 5 + index * 7, y + 6, 5, 9, color);
  });
}

function drawOffice() {
  ctx.clearRect(0, 0, 832, 496);
  rect(24, 27, 784, 444, "#0b101a");
  tiles(28, 32, 776, 432, "#222c3c", "#253042");
  for (const [x, y, w, h, name, wall] of rooms) {
    tiles(x + 5, y + 5, w - 10, h - 10, "#303c50", "#334055");
    rect(x, y, w, 6, wall);
    rect(x, y, 6, h, wall);
    rect(x + w - 6, y, 6, h, wall);
    rect(x, y + h - 6, w, 6, wall);
    rect(x + 6, y + 6, w - 12, 4, "#222b3e");
    const doorY = y < 200 ? y + h - 6 : y;
    rect(x + w / 2 - 17, doorY, 34, 6, "#263143");
    rect(x + w / 2 - 17, doorY + 2, 34, 2, "#6c7d91");
    rect(x + 13, y + 15, w - 26, 22, "#222b3c");
    rect(x + 13, y + 15, 3, 22, wall);
    label(name, x + 22, y + 30);
    plant(x + w - 33, y + h - 38);
  }

  rect(55, 78, 126, 98, "#3b4c63");
  desk(71, 91, "#efbe85");
  shelf(194, 84);
  desk(318, 91, "#cfaaf3");
  desk(430, 91, "#bf9df3");
  desk(581, 91, "#77d9b8");
  desk(691, 91, "#77d9b8");
  desk(56, 352, "#84c6df");
  shelf(190, 353);
  desk(580, 352, "#e9a88f");
  shelf(723, 351);

  rect(335, 342, 161, 105, "#4b4359");
  rect(342, 349, 147, 91, "#55475a");
  rect(359, 377, 116, 42, "#1d2633");
  rect(355, 371, 116, 42, "#a17d68");
  rect(355, 371, 116, 4, "#c3a088");
  for (const x of [367, 401, 435]) {
    chair(x, 350, "#7b718e");
    chair(x, 416, "#7b718e");
  }
  rect(398, 383, 27, 14, "#d1bb9f");
  rect(403, 387, 17, 2, "#8c756d");
  rect(403, 392, 13, 2, "#8c756d");
  rect(439, 387, 7, 7, "#e0aa87");

  rect(28, 219, 776, 2, "#384559");
  rect(28, 272, 776, 2, "#384559");
  for (const x of [144, 410, 678]) {
    rect(x, 235, 10, 22, "#37485b");
    rect(x - 6, 241, 22, 10, "#37485b");
  }
  plant(45, 235);
  plant(768, 235);
  label("MAIN HALL", 204, 250, "#8294ac", 10);
  label("01", 738, 250, "#8294ac", 10);
}

let zoom = 100;
const minus = document.querySelector("#minus");
const plus = document.querySelector("#plus");
const reset = document.querySelector("#reset");
function setZoom(value) {
  zoom = value;
  const map = document.querySelector("#map");
  map.style.width = zoom + "%";
  map.style.minWidth = 580 * zoom / 100 + "px";
  reset.textContent = zoom + "%";
  minus.disabled = zoom === 75;
  plus.disabled = zoom === 150;
}
minus.addEventListener("click", () => setZoom(zoom - 25));
plus.addEventListener("click", () => setZoom(zoom + 25));
reset.addEventListener("click", () => setZoom(100));

drawOffice();
document.fonts.ready.then(drawOffice);
setZoom(100);

const el = id => document.getElementById(id);
let selected;
let paused = false;
let loading = false;
let previous = "";

const expandedTurns = new Set();
const simulationAgents = new Map([
  ["designer", "Designer"],
  ["programmer", "Programmer"],
  ["project-manager", "Project Manager"],
  ["student", "Student"],
  ["visual-designer", "Visual Designer"],
]);
const offlineSnapshot = {
  primaryWorkspace: "SimulationDev_App",
  agents: [], events: [], requirements: [], deliveries: [], portfolio: [],
};
function officeAgents(sessions, fresh, roster = new Map()) {
  const roles = new Map([...roster.keys()].map(role => [role, []]));
  const now = Date.now();
  for (const session of sessions) {
    const role = session.role.toLowerCase();
    if (!roles.has(role)) roles.set(role, []);
    roles.get(role).push(session);
  }
  return [...roles].map(([role, members]) => {
    members.sort((a,b)=>Date.parse(b.time)-Date.parse(a.time));
    const working = members.filter(s=>fresh && s.active && now-Date.parse(s.time)<120000);
    const collaborating = working.some(s=>now-Date.parse(s.handoff)<30000);
    const requests = members.filter(s=>s.request?.text);
    const status = !members.length ? "No sessions recorded" : !fresh ? "Disconnected" : requests.length ? "Awaiting response" : collaborating ? "Collaborating" : working.length ? "Working" :
      members.some(s=>s.active) ? "No recent activity" : "Idle";
    const history = members.flatMap(s=>(s.history || []).map(turn=>({...turn, session:s})))
      .sort((a,b)=>Date.parse(b.time)-Date.parse(a.time));
    return {id:role,role,name:roster.get(role) || role[0].toUpperCase()+role.slice(1),members,requests,working,status,history,time:members[0]?.time};
  }).sort((a,b)=>b.working.length-a.working.length || a.name.localeCompare(b.name));
}
const activityRoles = new Set();
// Named deliverables in the SimulationDev ledger. Unknown assignments keep their own titles.
const deliverables = [
  ["Build and verify the management dashboard", /^dashboard-/],
  ["Fit distributions and apply them to the simulation", /^fit-/],
  ["Review the simulation against the classroom example", /^roundtable-/],
  ["Design and build the animation placement tools", /^picker-/],
  ["Show how individual entities move during playback", /^(travel|trace|motion|scene|publish-animation)$/],
  ["Design and build the animation floor-plan editor", /^r8-floor-plan-(design|native)$/],
  ["Compare alternative emergency department layouts", /^r8-(layout-alternatives-design|native-layout-alternatives|saved-ed-alternatives|indu421-layout-optimization|ed-layout-optimization-test)$/],
  ["Model and test emergency department capacity and shifts", /^r8-ed-(patient-paths|capacity-shifts|five-year-test)$/],
  ["Compare hourly staffing and patient wait times", /^r5-hourly-/]
];
function plainTask(value) {
  const text=String(value || "").replace(/gAAAA[A-Za-z0-9_=-]+/g,"").replace(/\s+/g," ").trim();
  if (!text || /^(Awaiting a recorded assignment|Please implement the plan\.?|<[^>]+>)/i.test(text)) return "";
  return text.replace(/^please\s+/i,"").replace(/^./,c=>c.toUpperCase());
}
function readableSnapshot(data) {
  const ledgers=new Map((data.portfolio || []).map(p=>[p.path,p.tasks || []]));
  const agents=data.agents.map(a=>{
    const tasks=ledgers.get(a.workspace)||[];
    function title(value) {
      const text=plainTask(value);
      const matches=tasks.filter(t=>t.id && text.split(/[^\w-]+/).includes(t.id));
      return matches.length===1 ? matches[0].title : text;
    }
    const owner=a.name==="Project lead" ? "pm" : a.name.toLowerCase();
    const pending=tasks.filter(t=>t.owner?.toLowerCase()===owner && ["active","in progress"].includes(t.status));
    const fallback="Assignment details unavailable";
    const recorded=pending.length ? "Assigned in project ledger: "+pending.map(t=>t.title).join(" · ") : fallback;
    return {...a,task:title(a.task)||recorded,firstTask:title(a.firstTask),action:plainTask(a.action),
      lastResult:plainTask(a.lastResult),history:(a.history||[]).map(t=>({...t,task:title(t.task)||fallback,summary:plainTask(t.summary)}))};
  });
  return {...data,agents};
}
function renderWorkBoard(id,projects,sessions,primary) {
  const board=el(id);
  const groups=[];
  for(const project of projects) {
    const work=new Map();
    for(const t of project.tasks || []) {
      const known=project.path===primary && deliverables.find(([,pattern])=>pattern.test(t.id));
      const title=t.sharedTask || (known && known[0]) || t.title;
      if(!work.has(title)) work.set(title,[]);
      work.get(title).push(t);
    }
    if(!work.size) {
      for(const a of sessions.filter(s=>s.workspace===project.path && s.active && s.task!=="Assignment details unavailable")) {
        // An identical prompt alone does not establish collaboration.
        groups.push({path:project.path,title:a.task,rows:[{owner:a.name,title:a.task,status:"Last recorded assignment"}]});
      }
    }
    for(const [title,rows] of work) groups.push({path:project.path,title,rows});
  }
  const version=JSON.stringify(groups);
  if(board.dataset.version===version) return;
  board.dataset.version=version;
  const expanded=new Set([...board.querySelectorAll("details[open]")].map(d=>d.dataset.key));
  board.replaceChildren();
  groups.sort((a,b)=>Number(b.rows.some(t=>t.status!=="complete"))-Number(a.rows.some(t=>t.status!=="complete")));
  for(const group of groups) {
    const owners=[...new Set(group.rows.map(t=>t.owner))];
    const key=JSON.stringify([group.path,group.title,owners]);
    const item=document.createElement("details");
    item.dataset.key=key;
    item.open=expanded.has(key);
    const summary=document.createElement("summary");
    const title=document.createElement("strong");
    title.textContent=group.title;
    const label=document.createElement("small");
    label.textContent=(id==="management-work"?workspaceName(group.path)+" · ":"")+(owners.length>1?"Shared by ":"")+owners.join(", ")+" · "+group.rows.filter(t=>t.status==="complete").length+"/"+group.rows.length+" complete";
    summary.append(title,label);
    item.append(summary);
    for(const t of group.rows) {
      const p=document.createElement("p");
      p.textContent=t.owner+" · "+t.title+" · "+(t.status==="active"?"In progress":t.status);
      item.append(p);
    }
    board.append(item);
  }
  if(!groups.length) board.textContent="No assignments recorded for this workspace.";
}
function activityRecords(snapshot) {
  const sessions = new Map(snapshot.agents.map(a=>[a.id,a]));
  const result = [];
  for (const e of snapshot.events) {
    const actor=sessions.get(e.actor);
        let peer=sessions.get(e.peer) || snapshot.agents.find(a=>a.workspace===actor?.workspace && a.name.toLowerCase()===String(e.peer).toLowerCase());
    if(e.peer==="/root" && actor?.parent) {
      peer=sessions.get(actor.parent);
      const seen=new Set();
      while(peer?.parent && sessions.has(peer.parent) && !seen.has(peer.id)) {seen.add(peer.id);peer=sessions.get(peer.parent);}
    }
    const participants=[actor,peer].filter(Boolean);
        const shared=plainTask(e.sharedTask) || (e.delegation && actor?.firstTask) || "";
    const note=e.delegation ? (peer?.name || "Project lead")+" assigned work to "+(actor?.name || "an agent") :
      (actor?.name || "An agent")+" sent an update"+(peer?" to "+peer.name:"");
    result.push({...e,participants,shared,note:note+(shared?" · "+shared:"")});
  }
  for (const a of snapshot.agents) {
    for (const turn of a.history || []) {
      result.push({time:turn.time,note:a.name+" completed a turn · "+turn.task,participants:[a]});
    }
  }
  return result.sort((a,b)=>Date.parse(b.time)-Date.parse(a.time));
}
function renderActivities(agents, records, management=false) {
  const filtered=records.filter(e=>!activityRoles.size || e.participants.some(a=>activityRoles.has(a.role.toLowerCase()))).slice(0,30);
  for (const [filterId,feedId] of [management ? ["management-filters","management-feed"] : ["office-filters","feed"]]) {
    const controls=el(filterId);
    controls.replaceChildren();
    for (const [id,name] of [["","All agents"],...agents.map(a=>[a.id,a.name])]) {
      const button=document.createElement("button");
      button.textContent=name;
      button.setAttribute("aria-pressed",String(id ? activityRoles.has(id) : !activityRoles.size));
      button.onclick=()=>{
        if (!id) activityRoles.clear();
        else if (activityRoles.has(id)) activityRoles.delete(id);
        else activityRoles.add(id);
        renderActivities(agents,records,management);
        [...controls.children].find(b=>b.textContent===name)?.focus();
      };
      controls.append(button);
    }
    const feed=el(feedId);
    feed.replaceChildren();
    for (const e of filtered) {
      const li=document.createElement("li");
      li.textContent=new Date(e.time).toLocaleString()+" · "+e.note;
      feed.append(li);
    }
    if (!filtered.length) {
      const li=document.createElement("li");
      li.textContent="No recorded activity for this selection.";
      feed.append(li);
    }
  }
}
function sessionLabel(session) {
  return session.name+" · "+(session.id.startsWith("agent-") ? "Claude" : "Codex")+" · "+session.id.slice(-6);
}
function showRequest(parent, session) {
  const card=document.createElement("article");
  const title=document.createElement("strong");
  title.textContent=session.name+" · "+(session.request.kind==="approval" ? "Approval requested" : "Input requested");
  const text=document.createElement("p");
  text.textContent=session.request.text;
  card.append(title,text);
  if (/^[0-9a-f-]{36}$/i.test(session.id)) {
    const link=document.createElement("a");
    link.className="button";
    link.href="codex://threads/"+session.id;
    link.textContent=session.request.kind==="approval" ? "Review and approve in Codex" : "Respond in Codex";
    card.append(link);
  } else {
    const source=document.createElement("small");
    source.textContent="Respond in the Claude session "+session.parentSession;
    card.append(source);
  }
  parent.append(card);
}
function showAgentDetails(agent, status, requirements) {
  const panel = el("details");
  function append(tag, text, parent = panel) {
    const node = document.createElement(tag);
    node.textContent = text;
    parent.append(node);
    return node;
  }
  append("h2",agent.name);
  append("small",agent.time ? status + " · " + new Date(agent.time).toLocaleString() : status);
  if(agent.check) {
    append("h3",agent.check.branch || "Repository status");
    append("p",agent.check.status);
    if(agent.check.changes!=null) append("p","Working tree changes: "+agent.check.changes);
    append("small","Compared with the last fetched reference.");
    return;
  }
  for (const session of agent.requests) showRequest(panel,session);
  append("h3","Current work");
  if (!agent.working.length) append("p","No recently active assignment recorded.");
  for (const s of agent.working) {
    append("small",sessionLabel(s));
    append("p",s.task);
    append("p",s.action);
  }
  const history = agent.history || [];
  append("h3","Completed turns (" + history.length + ")");
  if (!history.length) append("p","No completed turns recorded.");
  const list = append("div","");
  list.className = "turn-history";
  for (const turn of history) {
        const item = append("details","",list);
    const key = turn.session.id + "/" + turn.time;
    append("summary",turn.task,item);
    item.open = expandedTurns.has(key);
    item.ontoggle = () => {
      if (!item.isConnected) return;
      if (item.open) expandedTurns.add(key);
      else expandedTurns.delete(key);
    };
    append("small",sessionLabel(turn.session),item);
    append("small",new Date(turn.time).toLocaleString(),item);

    append("p",turn.summary || "No completion summary recorded.",item);
    const matches = requirements.filter(r => turn.requirements.includes(r.id));
    if (!matches.length) append("p","No explicit requirement reference recorded.",item);
    for (const r of matches) {
      append("p",r.id + " · " + r.title + " · " + r.priority + " · " +
        (r.proven ? "Acceptance test passed" : "Acceptance test pending"),item).className = "requirement-ref";
    }
  }
}
let selectedWorkspace;
let floorVersion="";
let currentFloorSnapshot;
function selectFloor(data, fresh) {
  const primary=data.primaryWorkspace || offlineSnapshot.primaryWorkspace;
  const groups=new Map([[primary,[]]]);
  for (const agent of data.agents) {
    const path=agent.workspace || primary;
    if (!groups.has(path)) groups.set(path,[]);
    groups.get(path).push(agent);
  }
  const paths=[...groups.keys()].sort((a,b)=>a===b ? 0 : a===primary ? -1 : b===primary ? 1 : a.localeCompare(b));
  if (!groups.has(selectedWorkspace)) selectedWorkspace=primary;
  const floors=paths.map(path=>{
    const roles=officeAgents(groups.get(path),fresh);
    const active=roles.filter(role=>role.working.length || (fresh && role.requests.length));
    return {path,active:active.map(role=>role.name)};
  });
  const version=JSON.stringify([floors,selectedWorkspace,fresh]);
  if (floorVersion!==version) {
    floorVersion=version;
    el("floor-list").replaceChildren();
    floors.forEach(({path,active},index)=>{
      const button=document.createElement("button");
      button.title=path;
      button.setAttribute("aria-pressed",String(path===selectedWorkspace));
      const title=document.createElement("strong");
      title.textContent=(index+1)+" · "+path.split(/[\\/]/).pop();
      const detail=document.createElement("small");
      detail.textContent=!fresh ? "Disconnected" : active.length ? active.length+" active · "+active.join(", ") : "No recent agent activity";
      button.append(title,detail);
      button.onclick=()=>{
        selectedWorkspace=path;
        selected=undefined;
        selectedRequirement=undefined;
        activityRoles.clear();
        previous="";
        managementVersion=undefined;
        refreshView();
      };
      el("floor-list").append(button);
    });
  }
  const name=selectedWorkspace.split(/[\\/]/).pop();
  el("workspace-name").textContent=name;
  el("management-workspace").textContent="ALL WORKSPACES";
  el("floor-number").textContent="LEVEL "+String(paths.indexOf(selectedWorkspace)+1).padStart(2,"0");
  const agents=groups.get(selectedWorkspace);
  const ids=new Set(agents.map(a=>a.id));
  const scope=selectedWorkspace===primary ? {} : {requirements:[],deliveries:[],confidence:null};
  return {...data,...scope,agents,events:data.events.filter(e=>ids.has(e.actor))};
}
function refreshView() {
  const data = readableSnapshot(window.officeSnapshot || offlineSnapshot);

  const fresh = Date.now() - Date.parse(data.updated) < 15000;
  const snapshot = currentFloorSnapshot = selectFloor(data, fresh);
  el("simulation-state").textContent = paused ? "Paused" : fresh ? "Live · AgentHub" : "Disconnected";
  const roster = selectedWorkspace === data.primaryWorkspace ? simulationAgents : undefined;
  const agents = officeAgents(snapshot.agents, fresh, roster);
  const check=data.portfolio?.find(p=>p.path===selectedWorkspace)?.git;
  if(check) agents.push({id:"github-status",name:"GitHub status",role:"Repository monitor",members:[],working:[],requests:[],history:[],status:fresh?"Monitoring":"Disconnected",time:check.checked,check});
  const records = activityRecords(snapshot);
  const projects=data.portfolio || [];
  renderWorkBoard("floor-work",projects.filter(p=>p.path===selectedWorkspace),snapshot.agents,data.primaryWorkspace);
  renderWorkBoard("management-work",projects,data.agents,data.primaryWorkspace);
  updateManagement(data);
  selected ??= agents[0]?.id;
  const signature = JSON.stringify([selectedWorkspace,snapshot.agents,snapshot.events,snapshot.requirements,selected, fresh,Math.floor(Date.now()/15000)]);
  if (signature === previous) return;
  previous = signature;
  for (const id of ["agents","markers","feed","details"]) el(id).replaceChildren();
  el("count").textContent = agents.length;
  const occupancy = {};
  for (const a of agents) {
    const room = /lead|manager/i.test(a.role) ? 0 : /design/i.test(a.role) ? 1 : /programm/i.test(a.role) ? 2 : /student/i.test(a.role) ? 3 : 5;
    const interaction=records.find(e=>e.participants.length===2 && e.participants.some(p=>p.role.toLowerCase()===a.id));
    const partner=interaction?.participants.find(p=>p.role.toLowerCase()!==a.id) || interaction?.participants[1];
    const live=interaction && fresh && Date.now()-Date.parse(interaction.time)<30000;
    const status = live && !a.requests.length ? "Collaborating" : a.status;
    const meeting = status === "Collaborating";
    const zone = meeting ? 4 : room;
    const seat = occupancy[zone] || 0;
    occupancy[zone] = seat + 1;
    const color = ["#f2bf79","#c7a6fa","#79e0c6","#89c9f0","#efb978","#f3a99d"][zone];
    const initials = a.name.slice(0,2).toUpperCase();
    const row = document.createElement("button");
    row.className = "agent";
    row.innerHTML = '<span class="avatar"></span><span><strong></strong><small></small></span><i class="state-dot"></i>';
    row.querySelector(".avatar").textContent = initials;
    row.querySelector("strong").textContent = a.name;
    row.querySelector("small").textContent = status;
    row.querySelector("i").classList.add(meeting ? "meeting" : status === "Working" ? "working" : "idle");
    const marker = document.createElement("button");
    marker.className = "marker";
    marker.textContent = initials;
    marker.style.left = (rooms[zone][0]+40+seat%5*40)/832*100+"%";
    marker.style.top = (rooms[zone][1]+104+Math.floor(seat/5)*29)/496*100+"%";
    for (const button of [row,marker]) {
      button.style.setProperty("--agent",color);
      button.setAttribute("aria-pressed",String(a.id===selected));
            const tooltip = document.createElement("span");
      tooltip.className = "agent-tooltip";
      tooltip.setAttribute("role","tooltip");
      const current = a.working[0];
      tooltip.textContent = a.name+" · "+status+(current ? "\n"+current.task : a.time ? "\nLast activity · "+new Date(a.time).toLocaleString() : "");
            if(a.check) tooltip.textContent+="\n"+a.check.status;
      for (const s of a.requests) tooltip.textContent+="\nRequest · "+s.request.text;
      if (partner) {
        tooltip.textContent+="\n"+(live ? "Collaborating with " : "Last collaboration with ")+partner.name+" ("+partner.role+")";
        tooltip.textContent+="\nShared assignment · "+(interaction.shared || "Task not recorded");
        if (!live) tooltip.textContent+="\n"+new Date(interaction.time).toLocaleString();
      }
      button.setAttribute("aria-label",tooltip.textContent);
      button.append(tooltip);
      button.onclick = () => {selected=a.id; refreshView();};
    }
    el("agents").append(row);
    el("markers").append(marker);
    if (selected===a.id) {
      showAgentDetails(a, status, snapshot.requirements || []);
    }
  }
  renderActivities(agents,records);
}
function poll() {
  if (paused || loading) return;
  loading=true;
  const script=document.createElement("script");
  script.src="office-state.js?t="+Date.now();
  script.onload=script.onerror=()=>{loading=false;script.remove();if (!paused) refreshView();};
  document.head.append(script);
}
el("play").onclick=()=>{
  paused=!paused;
  el("play").textContent=paused?"Resume updates":"Pause updates";
  if(paused) el("simulation-state").textContent="Paused";
  else poll();
};
refreshView();
poll();
setInterval(poll,2000);

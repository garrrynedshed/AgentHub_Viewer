const byId = id => document.getElementById(id);
for (const view of ["office","management"]) {
  byId(view+"-tab").onclick = () => {
    for (const name of ["office","management"]) {
      byId(name+"-view").hidden = view !== name;
      byId(name+"-tab").setAttribute("aria-pressed", String(view === name));
    }
  };
}
function table(id, headings, rows) {
  const t = document.createElement("table");
  const header = t.createTHead().insertRow();
  for (const title of headings) {
    const cell = document.createElement("th");
    cell.textContent = title;
    header.append(cell);
  }
  const body = t.createTBody();
  for (const values of rows) {
    const row = body.insertRow();
    for (const value of values) row.insertCell().textContent = value;
  }
  if (!rows.length) {
    const empty = body.insertRow().insertCell();
    empty.colSpan = headings.length;
    empty.textContent = "No records available";
  }
  byId(id).replaceChildren(t);
}
let selectedRequirement;
function requirementDetails(r, agents) {
  const panel = byId("requirement-detail");
  panel.hidden = false;
  panel.replaceChildren();
  function add(tag, value) {
    const node = document.createElement(tag);
    node.textContent = value;
    panel.append(node);
  }
  add("h2",r.id+" · "+r.title);
  add("h3","Remaining milestones");
  add("p",r.remaining?.join(" · ") || "All scored milestones recorded.");
  add("h3","Agent contributions");
  let found=false;
  for (const a of agents) {
    const completed=(a.history || []).filter(t=>t.requirements.includes(r.id));
    const current=a.active && (a.references?.includes(r.id) || new RegExp("\\b"+r.id+"\\b","i").test(a.task));
    if (!completed.length && !current) continue;
    found=true;
    add("h4",a.name+" · "+a.role+" · "+a.id.slice(-6));
    if (current) add("p","Latest open assignment · "+a.task);
    for (const t of [...completed].reverse()) {
      add("p",new Date(t.time).toLocaleDateString()+" · "+t.task);
      add("p",t.summary || "Completed turn; no outcome recorded.");
    }
  }
  if (!found) add("p","No recorded agent work explicitly references this requirement.");
}
let managementVersion;
function updateManagement(s) {
  if (s.updated === managementVersion) return;
  managementVersion = s.updated;
  byId("asof").textContent = "Project records and agent sessions · Updated "+new Date(s.updated).toLocaleString();
  const portfolio=s.portfolio || [...new Set([s.primaryWorkspace,...s.agents.map(a=>a.workspace)])].filter(Boolean).map(path=>({
    path,requirements:path===s.primaryWorkspace?s.requirements:[],tasks:path===s.primaryWorkspace?s.dashboard?.tasks:[],hasLedger:path===s.primaryWorkspace && !!s.dashboard?.tasks
  }));
  const requirements=portfolio.flatMap(p=>(p.requirements || []).map(r=>({...r,workspace:p.path,key:p.path+"/"+r.id})));
  table("git-checks",["Workspace","Branch","Push status","Working tree changes","Last check"],portfolio.map(p=>[workspaceName(p.path),p.git?.branch || "—",p.git?.status || "Waiting for check",p.git?.changes ?? "—",p.git ? new Date(p.git.checked).toLocaleTimeString() : "—"]));
  renderPortfolio(s,portfolio);
  const must = requirements.filter(r => /^must$/i.test(r.priority));
  const proven = must.filter(r => r.proven).length;
  const deliveries = s.deliveries || [];
  const primaryMust=must.filter(r=>r.workspace===s.primaryWorkspace);
  renderDashboard(s, primaryMust, primaryMust.filter(r=>r.proven).length, deliveries);
  table("task-table",["Workspace","Agent / session","Latest assignment","Completed turns","Stopped turns","Latest completed turn summary"],s.agents.map(a=>[workspaceName(a.workspace),a.name+" · "+a.id.slice(-6),a.task,a.completed??"—",a.stopped??"—",a.lastResult||"No summary recorded"]));
  const unmet = must.filter(r=>!r.proven || r.remaining?.length);
  const showingUnmet = byId("scope-filter").value === "unmet";
  const visible = showingUnmet ? unmet : requirements;
  byId("scope-summary").textContent = requirements.length ?
    unmet.length+" of "+must.length+" must-have requirements have open milestones. "+(must.length-proven)+" await acceptance-test evidence." :
    "Requirements register unavailable.";
  if (!visible.some(r=>r.key===selectedRequirement)) {
    selectedRequirement=undefined;
    byId("requirement-detail").hidden=true;
  }
  table("requirement-table",["ID","Workspace","Requirement","Priority","Acceptance test","Remaining work"],visible.map(r=>[r.id,workspaceName(r.workspace),r.title,r.priority,r.proven?"Passed":"Pending",r.remaining?.join(" · ") || "No open milestones recorded"]));
  if (!visible.length && requirements.length) byId("requirement-table").querySelector("td").textContent="No unmet must-have requirements.";
  const rows=byId("requirement-table").querySelectorAll("tbody tr");
  visible.forEach((r,index)=>{
    const row=rows[index];
    const button=document.createElement("button");
    button.className="button";
    button.textContent=r.id;
    button.setAttribute("aria-expanded",String(r.key===selectedRequirement));
    row.cells[0].replaceChildren(button);
    row.style.cursor="pointer";
    row.onclick=()=>{
      selectedRequirement=r.key;
      rows.forEach(other=>other.querySelector("button")?.setAttribute("aria-expanded",String(other===row)));
      requirementDetails(r,s.agents.filter(a=>a.workspace===r.workspace));
      byId("requirement-detail").scrollIntoView({block:"nearest"});
    };
    if (selectedRequirement===r.key) requirementDetails(r,s.agents.filter(a=>a.workspace===r.workspace));
  });
  table("delivery-table",["Date","Delivery","Customer review"],deliveries.map(d=>[d.date,d.title,d.status]));
}

byId("scope-filter").onchange=()=>{
  if (!window.officeSnapshot) return;
  managementVersion=undefined;
  updateManagement(readableSnapshot(window.officeSnapshot));
};

function workspaceName(path) { return (path || "").split(/[\\/]/).pop(); }
let completionChartVersion;
function renderPortfolio(s,projects) {
  const fresh=Date.now()-Date.parse(s.updated)<15000;
  const directory=[], summary=[], tasks=[], feed=[];
  const inbox=byId("approval-inbox");
  inbox.replaceChildren();
  for (const p of projects) {
    const name=workspaceName(p.path);
    const sessions=s.agents.filter(a=>a.workspace===p.path);
    const groups=officeAgents(sessions,fresh);
    const working=groups.filter(g=>g.working.length).map(g=>g.name);
    const waiting=sessions.filter(a=>a.request?.text);
    const open=(p.requirements || []).filter(r=>/^must$/i.test(r.priority) && (!r.proven || r.remaining?.length));
    summary.push([name,working.join(", ") || (fresh?"No recent activity":"Disconnected"),p.requirements?.length ? open.map(r=>r.id).join(", ") || "None" : "No requirements register",waiting.map(a=>a.name+" · "+(a.request.kind==="approval"?"approval":"input")).join(", ") || "None recorded"]);
    for (const g of groups) directory.push([name,g.name,g.status,g.working.map(a=>a.task).join(" · ") || "—",g.history.length]);
    for (const a of waiting) {
      const label=document.createElement("h3");
      label.textContent=name;
      inbox.append(label);
      showRequest(inbox,a);
    }
    for (const t of p.tasks || []) tasks.push({...t,workspace:name,path:p.path});
    const ids=new Set(sessions.map(a=>a.id));
    for (const e of activityRecords({agents:sessions,events:s.events.filter(e=>ids.has(e.actor))})) feed.push({...e,note:name+" · "+e.note});
  }
  if (!inbox.children.length) inbox.textContent="No pending requests recorded across workspaces.";
  table("portfolio-summary",["Workspace","Working now","Open must-haves","Waiting on you"],summary);
  table("directory",["Workspace","Agent","Status","Current work","Completed turns"],directory);
  renderActivities(officeAgents(s.agents,fresh),feed.sort((a,b)=>Date.parse(b.time)-Date.parse(a.time)),true);
  byId("primary-metrics-title").textContent=workspaceName(s.primaryWorkspace)+" project KPIs";
  const target=byId("completion-charts");
  const liveAssignments=s.agents.filter(a=>fresh && a.active && Date.now()-Date.parse(a.time)<120000);
  const usage=(typeof capturedUsage!=="undefined" && capturedUsage && Date.parse(capturedUsage.asOfUtc)>=Date.parse(s.dashboard?.asOfUtc || 0)) ? capturedUsage : s.dashboard;
  const version=JSON.stringify([tasks,liveAssignments.map(a=>[a.workspace,a.name,a.task]),usage?.tokens,projects.map(p=>[p.path,p.hasLedger])]);
  if(version===completionChartVersion) return;
  completionChartVersion=version;
  const focused=target.contains(document.activeElement) ? document.activeElement.dataset.owner : null;
  const previousOwner=target.dataset.owner;
  target.replaceChildren();
  function add(parent,tag,text,cls) {
    const n=document.createElement(tag);
    n.textContent=text;
    if(cls)n.className=cls;
    parent.append(n);
    return n;
  }
  const complete=tasks.filter(t=>t.status==="complete").length;
  const percent=tasks.length?100*complete/tasks.length:0;
  const left=add(target,"div","","chart-section");
  add(left,"h3","Assignment completion");
  const ring=add(left,"div","","completion-ring");
  ring.style.setProperty("--done",percent+"%");
  add(ring,"strong",tasks.length?Math.round(percent)+"%":"—");
  add(left,"p",complete+" complete · "+(tasks.length-complete)+" open");
  const right=add(target,"div","","chart-section");
  add(right,"h3","Completed assignments by agent");
  const owners=new Map();
  for(const t of tasks){
    const key=t.path+" / "+t.owner;
    owners.set(key,(owners.get(key)||0)+Number(t.status==="complete"));
  }
  const columns=add(right,"div","","completion-columns");
  const max=Math.max(1,...owners.values());
  const detail=add(right,"section","","bar-detail");
  detail.id="bar-detail";
  detail.hidden=true;
  function showBar(col,key,assigned) {
    target.dataset.owner=key;
    detail.replaceChildren();
    detail.hidden=false;
    add(detail,"h4",assigned[0].owner+" · "+assigned[0].workspace);
    const agentTotal=assigned[0].path===s.primaryWorkspace && usage?.tokens?.find(t=>t.owner===assigned[0].owner)?.total;
    if(Number.isSafeInteger(agentTotal)) add(detail,"p","Agent total · "+agentTotal.toLocaleString()+" tokens");
    const current=liveAssignments.filter(a=>a.workspace===assigned[0].path && a.name.toLowerCase()===assigned[0].owner.toLowerCase());
    add(detail,"h5","Working now");
    if(!current.length) add(detail,"p","No recent session activity recorded.");
    for(const a of current) add(detail,"p",a.task);
    const labels={active:"Active assignments",blocked:"Blocked assignments",complete:"Completed tasks"};
    for(const status of new Set(assigned.map(t=>t.status))) {
      const label=labels[status] || status;
      const matches=assigned.filter(t=>t.status===status);
      if(!matches.length) continue;
      add(detail,"h5",label+" ("+matches.length+")");
      const list=add(detail,"ul","");
      for(const task of matches) {
        const row=add(list,"li",task.title);
        const measured=Number.isSafeInteger(task.tokensUsed) && task.tokensUsed>=0;
        add(row,"small",measured ? task.tokensUsed.toLocaleString()+" task tokens" : "Task tokens unrecorded");
      }
    }
    for(const b of columns.children) b.setAttribute("aria-expanded",String(b===col));
  }
  function dismiss() {
    delete target.dataset.owner;
    detail.hidden=true;
    for(const b of columns.children) b.setAttribute("aria-expanded","false");
  }
  right.onpointerleave=()=>{if(!right.contains(document.activeElement)) dismiss();};
  right.onfocusout=e=>{if(!right.contains(e.relatedTarget)) dismiss();};
  right.onkeydown=e=>{if(e.key==="Escape") dismiss();};
  for(const [owner,count] of [...owners].sort((a,b)=>b[1]-a[1])){
    const col=add(columns,"button","","completion-column");
    add(col,"strong",String(count));
    const bar=add(col,"i","");
    bar.style.height=100*count/max+"px";
    add(col,"small",owner.split(" / ").pop());
    col.dataset.owner=owner;
    col.setAttribute("aria-controls",detail.id);
    col.setAttribute("aria-expanded","false");
    col.setAttribute("aria-label",owner+" · "+count+" completed tasks");
    const assigned=tasks.filter(t=>t.path+" / "+t.owner===owner);
    const open=()=>showBar(col,owner,assigned);
    col.onpointerenter=open;
    col.onfocus=open;
    col.onclick=open;
    if(previousOwner===owner) open();
    if(focused===owner) col.focus({preventScroll:true});
  }
  const missing=projects.filter(p=>!p.hasLedger).map(p=>workspaceName(p.path));
  add(target,"p","Counts use recorded task ledgers."+(missing.length?" No ledger available for "+missing.join(", ")+".":""),"chart-note");
}




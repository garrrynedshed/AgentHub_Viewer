let capturedUsage;
const number = new Intl.NumberFormat();
function renderDashboard(snapshot, must, proven, deliveries) {
  const d = snapshot.dashboard || {};
  const tasks = d.tasks || [];
  const usage = capturedUsage && (!d.asOfUtc || Date.parse(capturedUsage.asOfUtc) >= Date.parse(d.asOfUtc))
    ? capturedUsage : d;
  const tokens = usage.tokens || [];
  const complete = tasks.filter(t => t.status === "complete").length;
  const atGate = must.filter(r => Number(r.score) >= d.gate && /^none$/i.test(r.blocker)).length;
  const metrics = byId("metrics");
  metrics.replaceChildren();
  function metric(title, numerator, denominator, detail) {
    const article = document.createElement("article");
    article.className = "panel metric";
    const heading = document.createElement("h2");
    heading.textContent = title;
    const value = document.createElement("strong");
    if (denominator > 0 && numerator != null) {
      const pct = 100*numerator/denominator;
      value.className = "metric-ring";
      value.style.setProperty("--percent", pct+"%");
      value.textContent = Math.round(pct)+"%";
    } else value.textContent = numerator ?? "—";
    const description = document.createElement("p");
    description.textContent = detail;
    article.append(heading,value,description);
    metrics.append(article);
  }
  metric("Project confidence", snapshot.confidence, 100, snapshot.confidence == null ? "Score unavailable" : snapshot.confidence+" / 100 points · lowest must-have score");
  metric("Must-haves at gate", d.gate == null || !must.length ? null : atGate, must.length,
    d.gate == null ? "Gate unavailable" : atGate+" / "+must.length+" at "+d.gate+" points or higher with no blocker");
  metric("Required scope proven", must.length ? proven : null, must.length, proven+" / "+must.length+" must-haves with full acceptance-test evidence");
  metric("Assignments complete", tasks.length ? complete : null, tasks.length, complete+" / "+tasks.length+" scoped assignments verified");
  metric("Awaiting customer review", deliveries.filter(d=>/awaiting.*review/i.test(d.status)).length, null, deliveries.length+" recorded deliveries");

  byId("task-scope").textContent = d.scope || "Task ledger unavailable.";
  const observed = tokens.filter(t => Number.isSafeInteger(t.total) && t.total >= 0);
  byId("token-total").textContent = "Total recorded AI tokens · "+(observed.length ? number.format(observed.reduce((n,t)=>n+BigInt(t.total),0n)) : "Unknown");
  const owners = [...new Set([...tasks.map(t=>t.owner), ...tokens.map(t=>t.owner)].filter(Boolean))].sort();
  const measured = new Map(observed.map(t=>[t.owner,t.total]));
  const unknown = owners.filter(owner=>!measured.has(owner)).length;
  const date = usage.asOfUtc ? new Date(usage.asOfUtc).toLocaleString() : "unavailable";
  byId("token-coverage").textContent = "Snapshot "+date+" · "+unknown+" of "+owners.length+" named agents have unknown usage. "+(usage.coverage || "").split(" Refresh from the repository:")[0];
  byId("data-issues").textContent = (d.issues || []).join(" ");
  const rows = owners.map(owner => {
    const assigned = tasks.filter(t=>t.owner===owner);
    const done = assigned.filter(t=>t.status==="complete").length;
    return [owner, assigned[0]?.role || "—", tasks.length ? done+" / "+assigned.length : "Unknown", measured.has(owner) ? number.format(measured.get(owner)) : "Unknown"];
  });
  if (tokens.some(t=>t.owner==null)) rows.push(["Unattributed","—","—",measured.has(null) ? number.format(measured.get(null)) : "Unknown"]);
  table("workload-table", ["Agent","Role","Completed / assigned","Recorded AI tokens"],rows);
  const maximum = Math.max(1,...owners.map(owner=>tasks.filter(t=>t.owner===owner).length));
  owners.forEach((owner,i)=>{
    const assigned = tasks.filter(t=>t.owner===owner);
    if (!assigned.length) return;
    const bar = document.createElement("span");
    bar.className = "assignment-bar";
    bar.setAttribute("aria-hidden","true");
    bar.style.width = 100*assigned.length/maximum+"%";
    bar.style.setProperty("--complete",100*assigned.filter(t=>t.status==="complete").length/assigned.length+"%");
    byId("workload-table").querySelector("tbody").rows[i].cells[2].append(bar);
  });
}

document.addEventListener("DOMContentLoaded",async ()=>{
  if (location.hash === "#management") byId("management-tab").click();
  const status = byId("update-status");
  if (location.origin !== "http://127.0.0.1:46831") {
    if (decodeURI(location.pathname).toLowerCase() === "/f:/agenthub_viewplatform/index.html") {
      const link = document.createElement("a");
      link.href = "http://127.0.0.1:46831/index.html#management";
      link.textContent = "Open workspace dashboard";
      status.append(link," to update token usage. To start it, double-click Open Management.vbs in the Hub folder.");
    }
    return;
  }
  const button = byId("update-usage");
  function display(data) {
    capturedUsage = data;
    if (window.officeSnapshot) {
      managementVersion = undefined;
      updateManagement(window.officeSnapshot);
    }
  }
  try {
    const capabilities = await (await fetch("/api/workspace")).json();
    if (!capabilities.available) return;
  } catch { status.textContent = "Workspace connection unavailable. Showing the saved snapshot."; return; }
  try {
    const previous = await fetch("/api/tokens");
    if (previous.ok) display(await previous.json());
  } catch { status.textContent = "Saved usage could not be read. Update to collect a new snapshot."; }
  button.hidden = false;
  button.onclick = async () => {
    if (button.disabled) return;
    button.disabled = true;
    status.textContent = "Collecting local token usage…";
    try {
      const response = await fetch("/api/tokens",{method:"POST",headers:{"X-Hub-Action":"tokens"}});
      if (!response.ok) throw new Error(await response.text());
      display(await response.json());
      status.textContent = "Token usage updated.";
    } catch (error) {
      status.textContent = "Update unsuccessful. "+error.message;
    } finally { button.disabled = false; }
  };
});

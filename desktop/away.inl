// R18: the only persisted values are last input and the undismissed intervals.
#include "away.hpp"
namespace away {
static History history;
static bool loaded, selected, damaged, writeFailed, readFailed, dirty;
static int64_t checkedAt;
static vector<LogLine> lines;
static vector<Card> cards;
static size_t finalized;
static FILETIME stamp{};
static std::filesystem::path file(const wchar_t* name) {
    return std::filesystem::path(snapshotPath).replace_filename(name);
}
static bool available() { return damaged || writeFailed || !history.periods.empty(); }
static void openTab() {
    selected = true;
    feedScroll.y = 0;
    redraw();
}
static bool save(const History& next) {
    auto path = file(L"last-here.local.txt"), temp = file(L"last-here.tmp.local.txt");
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out << next.encode();
    out.close();
    return out && MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}
static void dismiss() {
    History next = history;
    next.periods.clear();
    if (!save(next)) { writeFailed = true; redraw(); return; }
    history = next;
    cards.clear();
    finalized = 0;
    selected = showTasks = damaged = writeFailed = dirty = false;
    feedScroll.y = 0;
    redraw();
}
static void update() {
    const int64_t now = ownSnapshot ? snapshot.updated : nowMs();
    if (!now) return;
    const bool opening = !loaded;
    if (opening) {
        FILETIME t{};
        string data;
        if (readChanged(file(L"last-here.local.txt").wstring(), t, data)) {
            if (!t.dwLowDateTime && !t.dwHighDateTime) return; // retry a failed read
            if (!history.load(data, now)) {
                history.last = now;
                damaged = dirty = true;
            }
        } else if (GetLastError() != ERROR_FILE_NOT_FOUND) return;
        loaded = true;
        if (available()) openTab();
    }
    // Fixtures use only the supplied times, never the user's last input.
    if (!ownSnapshot) {
        LASTINPUTINFO input{sizeof(LASTINPUTINFO),0};
        static DWORD previous;
        if (GetLastInputInfo(&input) && (opening || previous != input.dwTime)) {
            DWORD idleMs = GetTickCount() - input.dwTime; // unsigned wrap at 49.7 days
            if (idleMs > 4294900000UL) idleMs = 0;
            previous = input.dwTime;
            if (now - idleMs > history.last) {
                if (history.observe(now - idleMs, opening)) openTab();
                dirty = true;
            }
        }
        if (dirty) {
            writeFailed = !save(history);
            dirty = writeFailed;
        }
    }
    if (!available()) { selected = false; return; }
    if (paused) return;
    checkedAt = now;
    if (history.periods.size()==finalized) return;
    FILETIME t = stamp;
    string data;
    if (!readChanged(file(L"activity-log.local.txt").wstring(), t, data)) {
        if (GetLastError() != ERROR_FILE_NOT_FOUND) { readFailed = true; return; }
        lines.clear();
        stamp = {};
    } else if (CompareFileTime(&stamp, &t)) {
        lines = readLog(data);
        order(lines);
        stamp = t;
        readFailed = !data.empty() && lines.empty();
        if (readFailed) { stamp = {}; return; }
    }
    readFailed = false;
    // A late idle record is stamped at the last sign of work. Recheck until
    // the watcher has covered 15 minutes past return, then keep that result.
    for (size_t i = finalized; i < history.periods.size(); ++i) {
        auto p = history.periods[i];
        if (i >= cards.size()) cards.emplace_back();
        cards[i] = summarize(lines,p,snapshot.updated);
        for (auto& project : snapshot.projects)
            if (!project.hasLedger) cards[i].noLedger.insert(project.path);
        if (snapshot.updated >= p.back+threshold) finalized = i+1;
    }
}
static SYSTEMTIME montreal(int64_t ms) {
    static const DYNAMIC_TIME_ZONE_INFORMATION zone = []{
        DYNAMIC_TIME_ZONE_INFORMATION z{};
        for (DWORD i=0; EnumDynamicTimeZoneInformation(i,&z)==ERROR_SUCCESS; ++i)
            if (wcscmp(z.TimeZoneKeyName,L"Eastern Standard Time")==0) return z;
        GetDynamicTimeZoneInformation(&z);
        return z;
    }();
    int64_t ticks = ms * 10000 + epochGap;
    FILETIME f{DWORD(ticks),DWORD(ticks>>32)};
    SYSTEMTIME utc{}, local{};
    FileTimeToSystemTime(&f,&utc);
    SystemTimeToTzSpecificLocalTimeEx(&zone,&utc,&local);
    return local;
}
static string day(int64_t t) {
    static const char* months[]{"","Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    auto d = montreal(t);
    return string(months[d.wMonth])+" "+std::to_string(d.wDay);
}
static string when(int64_t t, bool date=false) {
    auto d = montreal(t);
    return (date ? day(t)+", " : "") + std::to_string(d.wHour%12 ? d.wHour%12 : 12)
        + (d.wMinute < 10 ? ":0" : ":") + std::to_string(d.wMinute) + (d.wHour<12 ? " AM" : " PM");
}
static string range(int64_t a, int64_t b, bool between=false) {
    bool cross = day(a)!=day(b);
    string start = when(a,cross || day(a)!=day(checkedAt));
    if (!cross && montreal(a).wHour/12 == montreal(b).wHour/12) start.resize(start.size()-3);
    return (between ? "Between " : "") + start + (between ? " and " : " to ") + when(b,cross);
}
static string person(const string& key) {
    auto cut = key.rfind('|');
    string name = key.substr(cut+1);
    if (name=="(no matching agent)" || name.empty()) name="Agent not known";
    else for (size_t i=0;i<name.size();++i)
        if (!i || name[i-1]==' ') name[i]=char(std::toupper((unsigned char)name[i]));
    return name+" · "+workspaceName(key.substr(0,cut));
}
static string taskName(const Item& item) {
    for (auto& p : snapshot.projects) if (p.path == item.agent.substr(0,item.agent.rfind('|')))
        for (auto& t : p.tasks) if (t.id == item.task && !t.title.empty()) return t.title;
    return item.task;
}
static void draw(D2D1_RECT_F r, float y) {
    outline(r,0x698aa0,10);
    button("Dismiss",r.right-buttonWidth("Dismiss")-12,r.top+9,dismiss);
    hits.back().tip = "Dismiss all absences (D)";
    auto area = D2D1::RectF(r.left+1,y,r.right-1,r.bottom-5);
    beginScroll(feedScroll,area);
    y -= feedScroll.y;
    float left=r.left+14, w=r.right-r.left-32;
    auto line = [&](const string& s, UINT color=Muted, Font f=Small) {
        y += text(s,left,y,w,f,color,true)+4;
    };
    auto row = [&](const string& label, const string& who, const string& time, const string& note, UINT color) {
        float h=text(label,left,y,142,Small,color,true);
        float actor=std::min(216.f,w*.32f);
        h=std::max(h,text(who,left+147,y,actor-5,Small,Text,true));
        float rest=w-147-actor;
        float timeWidth = measure(time,Small).width+12;
        bool inlineNote = !note.empty() && rest-timeWidth>=170;
        h=std::max(h,text(time,left+147+actor,y,inlineNote?timeWidth:rest,Small,Text,true));
        if (inlineNote) h=std::max(h,text(note,left+147+actor+timeWidth,y,rest-timeWidth,Small,Muted,true));
        y+=h+4;
        if (!note.empty() && !inlineNote) line(note);
    };
    if (writeFailed) line("Could not save last-here.local.txt. Changes may be lost after restarting. AgentHub keeps trying.",Red);
    if (damaged) {
        line("No card this time",Text,Bold);
        line("The saved last-here time (last-here.local.txt) is damaged, so AgentHub can't tell when you left. A card you had not dismissed may have been lost. Counting starts again from now, "+when(opened)+", Montreal time.",Red);
    }
    if (paused) line("Updates paused. This card stops at "+when(snapshot.updated)+".",Amber);
    else if (checkedAt-snapshot.updated>60000)
        line("Disconnected. AgentHub has not recorded anything since "+when(snapshot.updated,day(checkedAt)!=day(snapshot.updated))+".",Red);
    if (readFailed) line("Could not read activity-log.local.txt (unavailable or damaged). What the agents did while you were away can't be shown yet. AgentHub keeps trying.",Red);
    else for (size_t i=cards.size();i-- > 0;) {
        const auto& p=history.periods[i];
        const auto& c=cards[i];
        const bool earlier=i+1<cards.size(), cross=day(p.left)!=day(p.back);
        if (earlier) { y+=6; fill(box(left,y,w,1),Line); y+=7; }
        if (p.closed) {
            line(string(earlier?"Earlier: since ":"Since ")+"AgentHub last saw you on "+day(p.left)+" at "+when(p.left)+", Montreal time",Text,Bold);
            line("AgentHub was closed for part of this time, so it can't tell when you left or whether you were away throughout.");
        } else {
            string a = cross || day(p.left)!=day(checkedAt) ? "on "+day(p.left)+" " : "";
            string b = cross ? "on "+day(p.back)+" " : "";
            line(string(earlier?"Earlier: you left ":"You left ")+a+"at "+when(p.left)+" and came back "+b+"at "+when(p.back)+", Montreal time ("+lengthText(p.back-p.left)+")",Text,Bold);
        }
        string counts;
        auto count=[&](size_t n,const string& what,const string& verb) {
            if (n) counts+=(counts.empty()?"":" · ")+std::to_string(n)+" "+what+(n==1?"":"s")+verb;
        };
        count(c.stops.size(),"agent"," stopped without finishing");
        count(c.tasks.size(),"task"," closed");
        count(c.replies,"finished turn","");
        if (!counts.empty()) line(counts+(c.replies?". A finished turn is one reply, not finished work.":"."),Text);
        int64_t duration=p.back-p.left, missing=0;
        string ranges;
        for (auto [a,b] : c.gaps) {
            missing+=b-a;
            ranges+=(ranges.empty()?"":" · ")+range(a,b);
        }
        if (missing) {
            string note=c.gaps.size()>1 ? std::to_string(c.gaps.size())+" times, "+lengthText(missing)+" in all. " : lengthText(missing)+". ";
            if (missing==duration) note+="AgentHub was not recording at any time while you were away. ";
            note+="What agents did is not known.";
            row("Not recorded","All agents · all apps",ranges,note,Amber);
        }
        if (counts.empty() && missing<duration) {
            line(string(missing?"":"AgentHub was recording the whole time. ")+"No finished turns, closed tasks or stopped agents were recorded"+
                (missing?" in the other "+lengthText(duration-missing):"")+". Questions from agents are in Waiting on you. Claude permission prompts are not recorded.");
        }
        auto at=[&](int64_t t){return when(t,day(t)!=day(checkedAt));};
        for (auto& s : c.stops) row("Stopped, not finished",person(s.agent),s.since?range(s.since,s.at,true):"Last record "+at(s.at),"",Amber);
        for (auto& t : c.tasks) {
            string label=taskName(t);
            if (t.agent.ends_with("|(no matching agent)")) label+=". Its owner in the task list matches no agent.";
            row("Task closed",person(t.agent),t.since?range(t.since,t.at,true):at(t.at),label,Accent);
        }
        for (auto& [agent,times] : c.turns) {
            string list;
            for (auto t : times) list+=(list.empty()?"":" · ")+at(t);
            row(std::to_string(times.size())+(times.size()==1?" turn finished":" turns finished"),person(agent),list,"",Accent);
        }
        if (snapshot.updated<p.back+threshold && missing<duration) {
            bool offline=checkedAt-snapshot.updated>60000;
            line("An agent that goes silent counts as stopped after 15 minutes. One that went silent after "+at((offline?snapshot.updated:p.back)-threshold)+
                (offline?" may be added here once recording resumes.":" may still be added here, until "+at(p.back+threshold)+"."));
        }
        for (auto& app : c.noLedger) line(workspaceName(app)+" has no task list, so its closed tasks are not known.");
    }
    endScroll(feedScroll,y+feedScroll.y-area.top);
}
} // namespace away

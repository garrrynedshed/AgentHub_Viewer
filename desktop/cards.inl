// R19. A card is measured and painted with the same operations. Cached layouts
// survive a redraw, but obsolete widths and changed records drop out next frame.
#include <memory>
#include <tuple>
namespace cards {
struct Label {
    std::shared_ptr<IDWriteTextLayout> layout;
    float height = 0, width = 0;
    bool hidden = false, used = false;
    void paint(float x, float y, UINT colour) const {
        if (layout) target->DrawTextLayout({x,y},layout.get(),ink(colour),D2D1_DRAW_TEXT_OPTIONS(D2D1_DRAW_TEXT_OPTIONS_CLIP | 4));
    }
};
static std::map<std::tuple<string,Font,float,unsigned>, Label> cache;
static const Label& wrapped(const string& s, Font f, float w, unsigned limit=0) {
    auto [it, fresh] = cache.try_emplace(std::make_tuple(s,f,w,limit));
    Label& result = it->second;
    result.used = true;
    if (!fresh) return result;
    auto l = layout(s, f==Title ? Bold : f, w, true);
    if (!l) return result;
    result.layout.reset(l, [](auto* p){p->Release();});
    if (f==Title) l->SetFontSize(15, {0,UINT32_MAX});
    l->SetMaxHeight(1000000.f);
    DWRITE_TEXT_METRICS m{};
    l->GetMetrics(&m);
    result.width = m.widthIncludingTrailingWhitespace;
    result.height = m.height;
    if (limit && m.lineCount > limit) {
        vector<DWRITE_LINE_METRICS> lines(m.lineCount);
        UINT32 count=0;
        if (SUCCEEDED(l->GetLineMetrics(lines.data(),m.lineCount,&count)) && count>limit) {
            size_t end=0;
            result.height=0;
            for (unsigned i=0;i<limit;++i) { end+=lines[i].length; result.height+=lines[i].height; }
            result.hidden=wide(s).find_first_not_of(L" \t\r\n\x00a0",end)!=wstring::npos;
            l->SetMaxHeight(result.height);
            if (result.hidden) {
                IDWriteInlineObject* dots=nullptr;
                writer->CreateEllipsisTrimmingSign(fonts[f],&dots);
                DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
                l->SetTrimming(&trim,dots);
                if (dots) dots->Release();
            }
        }
    }
    return result;
}

static std::set<string> expanded;
static std::map<string,int> positions;
static int lastTab=-1, lastCount=0;
static void resetColumns() { positions.clear(); lastTab=-1; }
static float action(const string& name, float x, float y, const std::function<void()>& click, bool chosen=false) {
    const float width=button(name,x,y,click,chosen,&pageScroll.area);
    outline(box(x,y,width,26),chosen ? Accent : Quiet,6);
    return width;
}
struct Card {
    string key;
    float x,y,w,top;
    bool paint,open,hidden=false;
    void line(const string& value, Font f=Small, UINT color=Text, unsigned limit=0, float indent=0) {
        if (value.empty()) return;
        const auto& t=wrapped(value,f,w-indent,open?0:limit);
        if (paint) t.paint(x+indent,y,color);
        hidden |= t.hidden;
        y+=t.height+5;
    }
    void status(const string& value, UINT color) {
        auto& t=wrapped(value,Small,w-20);
        float h=std::max(22.f,t.height+6);
        if (paint) {
            fill(box(x,y,std::min(w,t.width+20),h),Panel,11);
            t.paint(x+10,y+(h-t.height)/2,color);
        }
        y+=h+7;
    }
    void toggle(size_t tasks=0) {
        if (!hidden && !tasks && !open) return;
        string label=open?"Show less":hidden?"Show all text":"Show all";
        if (tasks && !open) label+=(hidden?" and ":" ")+std::to_string(tasks)+" open tasks";
        if (paint) action(label,x,y,[id=key,at=top]{
            if (expanded.erase(id)) {
                if (at<pageScroll.area.top) pageScroll.y=std::max(0.f,pageScroll.y+at-pageScroll.area.top-12);
            } else expanded.insert(id);
            redraw();
        });
        y+=31;
    }
};

struct Grid {
    vector<float> bottom;
    float x, width;
    Grid(float left,float y,float w) : x(left) {
        int count=std::max(1,int((w+12)/(boardTab==2?532:372)));
        if (boardTab!=lastTab || count!=lastCount) resetColumns();
        lastTab=boardTab; lastCount=count;
        width=(w+12)/count-12;
        bottom.assign(count,y);
    }
    template<typename Render>
    void add(const string& key, Render render) {
        auto least=std::min_element(bottom.begin(),bottom.end())-bottom.begin();
        int col=positions.try_emplace(key,int(least)).first->second;
        float left=x+col*(width+12), top=bottom[col];
        Card c{key,left+14,top+14,width-28,top,false,expanded.contains(key)};
        render(c);
        float height=c.y+9-top;
        if (top<pageScroll.area.bottom && top+height>pageScroll.area.top) {
            auto r=box(left,top,width,height);
            fill(r,Raised,8); outline(r,0x3d4a60,8);
            c.y=top+14; c.paint=true; c.hidden=false;
            render(c);
        }
        finder::land(key,box(left,top,width,height));
        bottom[col]+=height+12;
    }
    float end() const { return *std::max_element(bottom.begin(),bottom.end()); }
};

static void project(Card& c, const BoardGroup& g, const string& age) {
    size_t waiting=0;
    for (auto* person:g.people) waiting+=!person->request.text.empty();
    auto tasks=g.openTasks;
    const size_t must=std::count_if(tasks.begin(),tasks.end(),[](const auto* t){return awaitsCustomer(t->status);});
    const string status=std::to_string(g.people.size()-waiting)+"\u00a0working · Waiting for you — "+
        std::to_string(waiting)+(waiting==1?"\u00a0agent":"\u00a0agents")+" and "+
        std::to_string(must)+(must==1?"\u00a0task":"\u00a0tasks");
    c.status(status+age,!age.empty()?Muted:(waiting || must)?Amber:Accent);
    c.line(teamName(g.team),Title);
    for (auto* s:g.people) {
        string name=s->name;
        if (name.empty()) name=s->role;
        else if (!s->role.empty() && lowerRole(s->role)!=lowerRole(name)) name+=" · "+s->role;
        name+=" · "+toolLabel(s->provider=="codex"?"codex":"claude");
        auto& n=wrapped(name,Bold,c.w-36);
        const string activity=s->statusText(true,true)+age;
        auto& state=wrapped(activity,Body,c.w-36);
        auto* task=s->task.empty()?nullptr:&wrapped(plainText(s->task),Body,c.w-36,c.open?0:2);
        c.hidden |= task && task->hidden;
        float h=n.height+state.height+19+(task?task->height+3:0);
        if (c.paint) {
            auto r=box(c.x,c.y,c.w,h);
            fill(r,hovered(r)?0x263248:Panel,6); outline(r,Quiet,6);
            n.paint(c.x+9,c.y+8,Text);
            state.paint(c.x+9,c.y+11+n.height,age.empty()&&!s->request.text.empty()?Amber:Muted);
            if (task) task->paint(c.x+9,c.y+14+n.height+state.height,Text);
            text("›",r.right-20,c.y+(h-22)/2,18,Title,Text);
            hit(r,[app=g.app,id=lowerRole(s->role)]{showBoard=false;pickFloor(app,id);},
                "Open "+titleAndName(snapshot,*s)+" on its floor",&pageScroll.area);
        }
        c.y+=h+6;
    }
    size_t count=tasks.size();
    bool trim=!c.open && count>=std::max(size_t(3),must)+2;
    if (trim) {
        std::stable_partition(tasks.begin(),tasks.end(),[](const auto* t){return awaitsCustomer(t->status);});
        tasks.resize(std::max(size_t(3),must));
    }
    if (count) c.line("Open tasks: "+(trim?std::to_string(tasks.size())+" of ":"")+std::to_string(count)+(trim?" shown":""),Small,Muted);
    for (auto t:tasks) c.line("• "+t->title+" ("+t->status+")",Small,awaitsCustomer(t->status)?Amber:Text);
    c.toggle(trim?count:0);
}

static const PromotionReview* matchIdea(const vector<PromotionReview>& reviews, const Idea& i, const string& app) {
    const PromotionReview* found=nullptr;
    for (const auto& r:reviews) if (r.workspace==app && r.id==i.id) {
        if (found || isCandidate(r) || r.updated!=i.updated || r.title!=(i.title.empty()?i.id:i.title) || r.description!=i.description)
            return nullptr;
        found=&r;
    }
    return found;
}

// Keep the entire title readable. Both layout passes reserve the same space for the decision.
static void ideaHeading(Card& c,const string& title,const PromotionReview* review) {
    if (!review || !reviewLoaded || review->members.empty()) { c.line(title,Title); return; }
    auto saved=latestChoice(*review);
    const bool fits=saved && stillFits(*saved,*review);
    const bool approved=fits && saved->action=="Approved", declined=fits && saved->action=="Declined";
    const string label=approved?"Approved":"Approve", decline=declined?"Declined":"Decline";
    const auto width=std::max(buttonWidth(label),buttonWidth(decline));
    const auto& heading=wrapped(title,Title,std::max(1.f,c.w-width-10));
    if (c.paint) {
        const float x=c.x+c.w-width;
        heading.paint(c.x,c.y+3,Text);
        auto choice=[&](const string& name,float y,bool chosen,int decision){
            if (chosen) {
                fill(box(x,y,width,26),0x203332,6);
                text(name,x,y+5,width,Small,Accent,false,true);
            } else action(name,x,y,[r=*review,decision]{decideReview(r,decision);});
        };
        choice(label,c.y,approved,1);
        choice(decline,c.y+31,declined,3);
    }
    c.y+=std::max(heading.height+3,57.f)+5;
}

static void idea(Card& c, const Idea& i, const Project& project, const PromotionReview* review) {
    const auto& app = project.path;
    string status=i.status;
    if (!status.empty()) status[0]=char(std::toupper((unsigned char)status[0]));
    c.status(workspaceName(app)+" · "+status+(i.requirement.empty()?"":" · "+i.requirement),
             i.status=="selected"?Accent:i.status=="under review"?Amber:i.status=="posted"?Text:Muted);
    ideaHeading(c,i.title.empty()?i.id:i.title,review);
    if (auto progress = ideaProgress(i, project); !progress.empty()) c.line(progress,Small,Accent);
    if (review && reviewLoaded) {
        if (auto saved=latestChoice(*review)) {
            const bool fits=stillFits(*saved,*review);
            c.line(decisionLine(saved,*review),Small,fits && !notRecorded(saved,*review)?Accent:Amber);
            if (fits && !saved->assignment.empty()) c.line("Next assignment · "+saved->assignment,Small,Amber);
        }
    }
    string by;
    if (!i.contributors.empty()) by="Team idea";
    else {
        by=!i.poster.persona.empty()?i.poster.persona:!i.poster.role.empty()?i.poster.role:"No contributor recorded";
        if (!i.poster.persona.empty() && !i.poster.role.empty() && lowerRole(i.poster.persona)!=lowerRole(i.poster.role)) by+=" ("+i.poster.role+")";
        if (!i.poster.tool.empty()) by+=" · "+toolLabel(i.poster.tool);
    }
    if (i.posted) {
        auto date=boardDay(i.posted);
        for (auto pos=date.rfind('-');pos!=string::npos;pos=date.rfind('-')) date.replace(pos,1,"‑");
        by+=" · posted "+date;
    }
    c.line(by,Small,Muted);
    if (!i.contributors.empty()) c.line(contributorsText(i));
    const auto promos=ideaPromotions(snapshot,i);
    for (auto* p:promos) {
        Rank rank=promotedRank(*p);
        if (c.paint) rankMark(rank,c.x,c.y+6);
        c.line(promotionText(*p,nowMs()),Small,0xf2d16b,0,7+7*(int(rank)+1));
    }
    if (promos.empty() && ideaSection(i)==IdeaSection::Completed) c.line("No promotion",Small,Muted);
    c.line(i.description,Small,Text,4);
    if (!i.notes.empty()) c.line("Latest note: "+i.notes.back().text,Small,Muted,2);
    c.toggle();
}

static void review(Card& c,const PromotionReview& r) {
    auto saved=reviewLoaded ? latestChoice(r) : nullptr;
    bool fits=saved && stillFits(*saved,r);
    bool allowed=reviewLoaded && !r.members.empty();
    const bool pending=notRecorded(saved,r);
    c.status(!reviewLoaded?"Decision unknown":!allowed?"Cannot decide yet":!saved?"Awaiting decision":
             pending?decisionLine(saved,r):fits?saved->action+" on this computer":"Changed since your decision",fits && allowed && !pending?Accent:Amber);
    if (isCandidate(r)) c.line(r.title,Title);
    else ideaHeading(c,r.title,&r);
    if (pending) c.line(approvedLine(*saved),Small,Amber);
    c.line(workspaceName(r.workspace),Small,Muted);
    if (saved && !fits) c.line("You chose: "+saved->action+", "+localTime(saved->time)+". Please decide again.",Small,Amber);
    if (saved && !saved->assignment.empty()) c.line((fits?"Next assignment · ":"Earlier assignment · ")+saved->assignment,Body,Amber);
    c.line(r.description,Body);
    if (r.members.empty()) c.line("No contributor recorded, so there is nobody to promote.",Small,Amber);
    for (const auto& member:r.members) {
        string rank=rankName(member.rank);
        rank+=member.rank==Rank::LeadEligible?" (highest rank)":member.rank==Rank::Student?" → Specialist":" → Lead-eligible";
        c.y+=5;
        c.line(member.name+" · "+rank+(member.tool.empty()?"":" · "+toolLabel(member.tool)),Bold);
        auto history=[&](const string& heading,const vector<string>& entries){
            c.line(heading,Small,Muted);
            if (entries.empty()) c.line("None recorded",Small,Muted,0,10);
            for (const auto& entry:entries) c.line(entry,Small,Text,0,10);
        };
        history(isCandidate(r)?"Ideas":"Other recent ideas",member.ideas);
        history(isCandidate(r)?"Recent projects":"Last tasks listed",member.tasks);
    }
    if (allowed) {
        c.y+=5;
        if (c.paint) {
            float x=c.x;
            const bool approved=fits && saved->action=="Approved";
            if (isCandidate(r)) x+=action(approved?"Approved":"Approve",x,c.y,[r]{decideReview(r,1);},approved)+8;
            action("Postpone...",x,c.y,[r]{decideReview(r,2);},fits && saved->action=="Postponed");
        }
        c.y+=31;
    }
}

static float draw(float x,float y,float w) {
    if (!snapshot.updated) return y+text("No records have been read yet.",x,y,w,Body,Muted);
    std::erase_if(cache,[](const auto& e){return !e.second.used;});
    for (auto& [_,label]:cache) label.used=false;
    auto notice=[&](const string& message,UINT color){
        auto& t=wrapped(message,Small,w-24);
        fill(box(x,y,w,t.height+16),color==Red?0x39232d:0x30281c,6);
        t.paint(x+12,y+8,color);
        y+=t.height+24;
    };
    bool stale=paused || !view.fresh;
    const string at=stale?waitAsOf(waits,nowMs()):"";
    if (stale) notice("What you see here is from "+at+" and may have changed since.",Red);
    for (auto& p:snapshot.projects)
        for (auto& problem:p.board.problems) notice("Could not show part of "+workspaceName(p.path)+": "+problem,Amber);
    if (boardTab==0) {
        auto groups=projectBoard(snapshot,stale?snapshot.updated:nowMs());
        if (groups.empty()) return y+text(stale?"Nobody was working at "+at+", and no task was open.":"Nobody is working right now, and no task is open.",x,y,w,Body,Muted,true);
        for (size_t i=0;i<groups.size();) {
            auto app=groups[i].app;
            y+=text(workspaceName(app),x,y,w,Title,Text,true)+8;
            Grid grid(x,y,w);
            do {
                const auto& group=groups[i++];
                grid.add("team|"+app+"|"+teamName(group.team),[&](Card& c){project(c,group,stale?" at "+at:"");});
            } while (i<groups.size() && groups[i].app==app);
            y=grid.end();
        }
    } else if (boardTab==1) {
        refreshChoices();
        if (!reviewLoaded) notice("Cannot read promotion-reviews.local.txt. Approvals are unavailable.",Amber);
        const auto reviews=promotionReviews(snapshot);
        const auto ideas=ideaBoard(snapshot);
        std::map<const Idea*,const Project*> owners;
        for (const auto& p:snapshot.projects) for (const auto& i:p.board.ideas) owners[&i]=&p;
        const struct { IdeaSection section; const char *title, *none; } sections[]={
            {IdeaSection::Open,"Open ideas","No open ideas."},
            {IdeaSection::Completed,"Completed ideas","No completed ideas yet. An idea moves here once you accept the finished work."},
            {IdeaSection::NotGoingAhead,"Not going ahead",nullptr}};
        for (const auto& [section,title,none]:sections) {
            auto count=std::count_if(ideas.begin(),ideas.end(),[&](auto i){return ideaSection(*i)==section;});
            if (!count && !none) continue;
            y+=text(string(title)+" · "+std::to_string(count),x,y,w,Title)+8;
            if (!count) y+=text(none,x,y,w,Body,Muted,true)+14;
            Grid grid(x,y,w);
            for (auto i:ideas) if (ideaSection(*i)==section) {
                const auto& project=*owners.at(i);
                const auto review=matchIdea(reviews,*i,project.path);
                grid.add("idea|"+project.path+"|"+i->id,[&](Card& c){idea(c,*i,project,review);});
            }
            y=grid.end();
        }
    } else {
        refreshChoices();
        auto reviews=allReviews();
        const auto approvals=unrecorded(reviews);
        for (auto& line:uncheckedLines(approvals)) notice(line,Amber);
        if (approvals.count()) {
            y+=text("Approved, not recorded yet · "+std::to_string(approvals.count()),x,y,w,Title)+4;
            y+=text("You approved these. Each one leaves this list when the Project Manager records it.",x,y,w,Small,Muted,true)+12;
            for (auto* c:approvals.gone) notice(goneLine(*c),Amber);
            const auto rest=std::stable_partition(reviews.begin(),reviews.end(),[](auto& r){return notRecorded(latestChoice(r),r);});
            Grid grid(x,y,w);
            for (auto r=reviews.begin();r!=rest;++r) grid.add("approved|"+r->workspace+"|"+r->id,[&](Card& c){review(c,*r);});
            y=grid.end()+6;
            reviews.erase(reviews.begin(),rest);
        }
        y+=text("Promotion candidates",x,y,w,Title)+4;
        y+=text("Approve or postpone each agent. Approve an idea to select its whole team, postpone it, or decline it. Decisions stay on this computer for the Project Manager to record. The Idea board changes after that.",x,y,w,Small,Muted,true)+12;
        if (!reviewLoaded) notice("Could not read promotion-reviews.local.txt. Your earlier decisions are not shown, and you cannot decide here until the file can be read.",Amber);
        if (!candidatesRead) notice("Could not read board/promotion-candidates.json, so its candidates are not shown.",Amber);
        if (reviews.empty()) y+=text(approvals.count()?"No other candidates or ideas to decide.":"No candidates, posted ideas or ideas under review.",x,y,w,Body,Muted,true);
        Grid grid(x,y,w);
        for (auto& r:reviews) grid.add("review|"+r.workspace+"|"+r.id,[&](Card& c){review(c,r);});
        y=grid.end();
    }
    return y;
}
} // namespace cards

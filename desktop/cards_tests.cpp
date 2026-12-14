// R19. Exercise DirectWrite line limits and the actual card placement code without a window.
// From desktop/ run build/cards-tests.exe ../tests/cards/grid-template.json.
#define wWinMain unusedMain
#include "main.cpp"
#include <iostream>

static int failed=0;
#define CHECK(expr) do { if (!(expr)) { std::cerr << "FAILED line " << __LINE__ << ": " << #expr << "\n"; ++failed; } } while(0)

int main(int argc, char** argv) {
    if (argc!=2) { std::cerr<<"Expected the R19 synthetic grid template\n"; return 2; }
    std::ifstream file(argv[1]);
    string json{std::istreambuf_iterator<char>(file),{}};
    if (json.empty()) return 2;
    for (size_t pos; (pos=json.find("__NOW__"))!=string::npos;) json.replace(pos,7,"2026-12-12T12:00:00Z");
    snapshot=readSnapshot(json);
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),reinterpret_cast<IUnknown**>(&writer)))) return 2;
    for (Font f:{Body,Bold,Small,Title})
        if (FAILED(writer->CreateTextFormat(L"Segoe UI",nullptr,f==Bold?DWRITE_FONT_WEIGHT_SEMI_BOLD:DWRITE_FONT_WEIGHT_NORMAL,
                                           DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,f==Small?12:13,L"",&fonts[f]))) return 2;
    const auto teams=projectBoard(snapshot,snapshot.updated);
    const auto ideas=ideaBoard(snapshot);
    std::set<string> states;
    for (auto* i:ideas) states.insert(i->status);
    CHECK(teams.size()==8 && ideas.size()==12 && states.size()==7);
    const auto reviews=promotionReviews(snapshot);
    CHECK(reviews.size()==5);
    CHECK(std::any_of(reviews.begin(),reviews.end(),[](auto& r){return r.members.empty();}));
    CHECK(!cards::wrapped("one\ntwo\n \n",Body,120,2).hidden);
    CHECK(cards::wrapped("one\ntwo\nthree",Body,120,2).hidden);
    pageScroll.area=box(0,-100,50,10); // All cards below the viewport. Only the measure pass runs.
    auto seen=[](const string& text){
        for (auto& [key,_]:cards::cache) if (std::get<0>(key).find(text)!=string::npos) return true;
        return false;
    };
    {
        Idea selected{.id="progress", .title="Progress test", .status="selected", .requirement="R11"};
        Project project{.path="F:\\Bakery"};
        project.tasks = {{.status="complete", .idea=selected.id}, {.status="in progress", .idea=selected.id}};
        cards::Card card{selected.id,0,0,190,0,false,false};
        cards::idea(card,selected,project,nullptr);
        auto label=cards::cache.find({"Work in progress · 1/2 tracked tasks complete",Small,card.w,0});
        CHECK(label!=cards::cache.end());
        if (label!=cards::cache.end()) {
            DWRITE_TEXT_METRICS metrics{};
            CHECK(label->second.layout && SUCCEEDED(label->second.layout->GetMetrics(&metrics)));
            CHECK(metrics.width<=card.w && !label->second.hidden);
        }
    }
    for (auto& review:reviews) {
        cards::Card card{review.id,0,0,500,0,false,false};
        cards::review(card,review);
    }
    CHECK(seen("Decision unknown"));
    reviewLoaded=true; // No saved choices, file readable.
    std::map<const Idea*,const Project*> owners;
    for (const auto& p:snapshot.projects) for (const auto& i:p.board.ideas) owners[&i]=&p;
    int eligible=0;
    for (auto* i:ideas) {
        auto r=cards::matchIdea(reviews,*i,owners.at(i)->path);
        if (!r || r->members.empty()) continue;
        ++eligible;
        CHECK(!cards::matchIdea(reviews,*i,"other floor"));
        CHECK(!cards::matchIdea({*r,*r},*i,owners.at(i)->path));
        auto changed=*i;
        changed.description+="!";
        CHECK(!cards::matchIdea(reviews,changed,owners.at(i)->path));
        cards::Card card{r->id,0,0,290,0,false,false};
        cards::ideaHeading(card,r->title,r);
        const auto buttons=[](const char* approve,const char* decline){return std::max(buttonWidth(approve),buttonWidth(decline));};
        CHECK(card.y>=62 && cards::cache.count({r->title,Title,290-buttons("Approve","Decline")-10,0}));
        choices.push_back({r->workspace,r->id,r->team,"Approved","",r->updated,1,true,r->title,r->description});
        cards::idea(card,*i,*owners.at(i),r);
        CHECK(seen("Approved, not recorded yet") && cards::cache.count({r->title,Title,290-buttons("Approved","Decline")-10,0}));
        cards::cache.clear();
        cards::Card page{r->id,0,0,500,0,false,false};
        cards::review(page,*r);
        CHECK(seen("Approved, not recorded yet") && seen(approvedLine(choices[0])) && !seen("on this computer"));
        cards::cache.clear();
        choices[0].action="Declined";
        cards::Card no{r->id,0,0,290,0,false,false};
        cards::idea(no,*i,*owners.at(i),r);
        CHECK(seen("Declined locally") && !seen("not recorded yet") && cards::cache.count({r->title,Title,290-buttons("Approve","Declined")-10,0}));
        cards::review(page,*r);
        CHECK(seen("Declined on this computer"));
        choices.clear();
    }
    CHECK(eligible==4);
    // The Promotions card in Live office draws at most 260 units of text.
    CHECK(measure(promotionsDetail(12,34),Small).width<=260 && measure(promotionsDetail(12,0,true),Small).width<=260);
    auto checkWaiting=[](size_t agents,size_t tasks,const string& expected){
        Session asking;
        asking.request.text="Review this";
        Task pending,ordinary,accepted;
        pending.status="pending customer review";
        ordinary.status="in progress";
        accepted.status="accepted after awaiting customer review";
        BoardGroup team{"Bakery",Team::Engineering};
        team.people.assign(agents,&asking);
        team.openTasks={&ordinary,&accepted};
        team.openTasks.insert(team.openTasks.end(),tasks,&pending);
        for (bool open:{false,true}) for (string age:{""," at 12:34"}) {
            cards::cache.clear();
            cards::Card card{"test",0,0,190,0,false,open};
            cards::project(card,team,age);
            auto it=cards::cache.find({"0\u00a0working · Waiting for you — "+expected+age,Small,card.w-20,0});
            CHECK(it!=cards::cache.end());
            if (it!=cards::cache.end()) {
                const auto& label=it->second;
                DWRITE_TEXT_METRICS metrics{};
                CHECK(label.layout && SUCCEEDED(label.layout->GetMetrics(&metrics)));
                CHECK(metrics.lineCount>1 && metrics.width<=card.w-20 && !label.hidden);
                CHECK(label.height==metrics.height);
            }
        }
    };
    checkWaiting(0,0,"0\u00a0agents and 0\u00a0tasks");
    checkWaiting(1,0,"1\u00a0agent and 0\u00a0tasks");
    checkWaiting(0,1,"0\u00a0agents and 1\u00a0task");
    checkWaiting(2,3,"2\u00a0agents and 3\u00a0tasks");
    checkWaiting(12,10,"12\u00a0agents and 10\u00a0tasks");
    for(int width:{1240,1256,860}) for (boardTab=0;boardTab<3;++boardTab) {
        cards::resetColumns();
        cards::expanded.clear();
        std::map<string,float> first;
        for (bool open:{false,true}) {
            cards::cache.clear();
            cards::Grid grid(24,0,width-56);
            CHECK(grid.bottom.size()==size_t((width==860?2:3)-(boardTab==2)));
            vector<D2D1_RECT_F> rects;
            int toggles=0;
            auto add=[&](string key,auto render){
                if(open) cards::expanded.insert(key);
                grid.add(key,[&](cards::Card& c){
                    CHECK(!c.paint);
                    if(open) CHECK(first.at(key)==c.x);
                    else first[key]=c.x;
                    render(c);
                    if(open) CHECK(!c.hidden);
                    toggles+=c.hidden;
                    auto r=box(c.x-14,c.top,c.w+28,c.y+9-c.top);
                    CHECK(r.left>=23.99 && r.right<=width-31.99 && r.bottom>r.top);
                    for(auto b:rects) CHECK(r.left>=b.right || r.right<=b.left || r.top>=b.bottom || r.bottom<=b.top);
                    rects.push_back(r);
                });
            };
            bool checkedEngineering=false;
            if(boardTab==0) for(auto& t:teams) add(t.app+teamName(t.team),[&](auto& c){
                cards::cache.clear(); // Inspect only this team's measured text.
                cards::project(c,t,"");
                if (t.app=="F:\\Bakery" && t.team==Team::Engineering) {
                    checkedEngineering=true;
                    CHECK(seen("Maple"));
                    CHECK(seen("Check batch 7 (awaiting customer acceptance)"));
                    CHECK(seen("Check batch 6 (in progress)")==open);
                    CHECK(cards::cache.count({"1\u00a0working · Waiting for you — 1\u00a0agent and 1\u00a0task",Small,c.w-20,0}));
                }
            });
            if(boardTab==0) CHECK(checkedEngineering);
            if(boardTab==1) for(auto* i:ideas) add(i->id,[&](auto& c){cards::idea(c,*i,*owners.at(i),cards::matchIdea(reviews,*i,owners.at(i)->path));});
            if(boardTab==2) for(auto& r:reviews) add(r.id,[&](auto& c){cards::review(c,r);});
            CHECK(rects.size()==(boardTab==0?teams.size():boardTab==1?ideas.size():reviews.size()));
            if (!open) CHECK(boardTab==2? toggles==0 : toggles>0);
            if (boardTab==2) CHECK(seen("Cannot decide yet"));
        }
    }
    cards::cache.clear();
    for(auto* f:fonts) if(f) f->Release();
    writer->Release();
    std::cout<<"R19: "<<ideas.size()<<" ideas, "<<teams.size()<<" teams, "<<reviews.size()<<" reviews, 3 widths, expanded and collapsed, 5 synthetic waiting cases. "<<failed<<" failures.\n";
    return failed!=0;
}

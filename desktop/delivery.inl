// R17. Keep the record the user opened, even if it leaves the next snapshot.
namespace records {
static bool opened;
static WaitRow current;
static int64_t readAt;
static float returnY, rowOffset;
static bool restoring;
static const WaitRow* match(bool& ambiguous) {
    ambiguous=false;
    const WaitRow *only=nullptr, *same=nullptr;
    int candidates=0, identical=0;
    for (auto& r:waits.rows) {
        if (r.group!=WaitGroup::Delivery || r.workspace!=current.workspace ||
            r.delivery.date!=current.delivery.date || r.what!=current.what) continue;
        ++candidates;
        only=&r;
        if (r.delivery.parts==current.delivery.parts && r.delivery.status==current.delivery.status) {
            if (r.delivery.line && r.delivery.line==current.delivery.line) return &r;
            same=&r;
            ++identical;
        }
    }
    if (identical==1) return same;
    ambiguous=candidates>1;
    return ambiguous ? nullptr : only;
}
static void open(const WaitRow& row, float offset) {
    current = row;
    rowOffset = offset;
    readAt = waits.checked;
    returnY = pageScroll.y;
    pageScroll.y = 0;
    opened = true;
    redraw();
}
static void back() {
    opened = false;
    restoring = true;
    pageScroll.y = returnY;
    redraw();
}
static string partName(const string& kind) {
    if (kind == "requirement") return "Requirement";
    if (kind == "unchecked") return "Not checked";
    if (kind == "test") return "Agreed test";
    if (kind == "proof") return "Requirement proven?";
    if (kind == "result") return "Recorded result";
    if (kind == "version") return "Version checked";
    return kind;
}
static void draw(D2D1_RECT_F area) {
    const auto& d = current.delivery;
    const float x = area.left + 8, w = area.right - x - 18;
    float y = area.top;
    float bw = button("‹ Back to Waiting on you", x, y, back);
    text("Records read " + montrealClock(readAt) + ", Montreal time", x+bw+16, y+5, w-bw-16, Small, Muted);
    y += 36;
    auto line = [&](const string& s, Font font, UINT colour) {
        y += text(s,x,y,w,font,colour,true)+6;
    };
    const auto title = "Before you accept: " + d.title;
    // For exceptionally long records keep the back button usable and scroll the heading too.
    const auto details = current.app + "  ·  " + d.date + "  ·  " + d.status;
    const auto instructions = "Where to answer: " + current.where + ". This page does not record your answer.";
    const bool scrollTitle = measure(title,Title,w).height + measure(details,Small,w).height
        + measure(instructions,Body,w).height > area.bottom-y-140;
    auto header = [&] {
        line(title,Title,Text);
        line(details,Small,Muted);
        line(instructions,Body,Text);
    };
    if (!scrollTitle) header();
    area.top = y + 4;
    beginScroll(pageScroll,area);
    y = area.top - pageScroll.y;
    if (scrollTitle) header();
    if (paused || !view.fresh) {
        line(string(paused?"Updates paused.":"Disconnected.") + " These records were read at " + montrealClock(readAt) + " and may have changed since.",Body,Red);
    } else {
        bool ambiguous=false;
        const WaitRow* it=match(ambiguous);
        if (std::find(waits.unreadableApps.begin(),waits.unreadableApps.end(),current.app)!=waits.unreadableApps.end())
            line("Could not check all current records for " + current.app + ". This page shows the earlier copy.",Body,Red);
        else if (ambiguous)
            line("Several deliveries have the same title and date. Reopen the record from the list to check the current version.",Body,Text);
        else if (!it)
            line("No longer listed as awaiting your acceptance, checked " + montrealClock(waits.checked) + ".",Body,Text);
        else if (it->delivery.parts!=d.parts || it->delivery.status!=d.status)
            line("The records have changed. Return to the list and reopen this delivery for the latest copy.",Body,Text);
    }
    line("What the team recorded. Text beside a grey line is copied word for word. This page does not judge the work.",Body,Muted);
    if (d.parts.empty()) {
        line("This snapshot has no record details for this delivery. Check the project log or refresh with the updated watcher.",Body,Text);
    } else {
        const float a = std::min(164.f, w*.2f), b = w*.74f, middle = b-a-30;
        fill(box(x,y,w,28),Raised);
        text("Part",x+8,y+6,a-12,Small,Muted);
        text("What the records say",x+a+8,y+6,middle,Small,Muted);
        text("From file",x+b+8,y+6,w-b-14,Small,Muted);
        y+=28;
        for (const auto& p : d.parts) {
            const bool error = p.state=="could not read";
            const bool gap = p.state=="not recorded" || p.note.starts_with("Not recorded");
            const float top = y;
            const string file = current.app + "/" + (p.file.empty()?"project/log.md":p.file)
                + (p.id.empty()?"":", "+p.id) + (p.line>0?", line "+std::to_string(p.line):"");
            float h = text(partName(p.kind)+(p.id.empty()?"":" · "+p.id),x+8,y+11,a-14,Bold,Text,true);
            h = std::max(h,text(file,x+b+8,y+11,w-b-14,Small,error?Red:Muted,true));
            y += 11;
            string note = p.note;
            if (error && !note.starts_with("Could not read")) note="Could not read "+file+(note.empty()?".":" ("+note+")");
            if (gap && !note.starts_with("Not recorded")) note="Not recorded. "+note;
            if (!note.empty()) {
                if (gap) {
                    float height = measure(note,Body,middle-16).height+12;
                    for (float i=0;i<middle;i+=9) for (float t : {y,y+height}) fill(box(x+a+8+i,t,std::min(5.f,middle-i),1),Quiet);
                    for (float i=0;i<height;i+=9) for (float l : {x+a+8,x+a+8+middle}) fill(box(l,y+i,1,std::min(5.f,height-i)),Quiet);
                    text(note,x+a+16,y+6,middle-16,Body,Text,true);
                    y+=height+6;
                } else y+=text(note,x+a+8,y,middle,Body,error?Red:Muted,true)+5;
            }
            if (!p.text.empty()) {
                float th = text(p.text,x+a+20,y,middle-12,Body,Text,true);
                fill(box(x+a+8,y,3,th),Quiet);
                y += th;
            }
            y = std::max(top+11+h,y)+11;
            fill(box(x,y,w,1),Line);
        }
    }
    endScroll(pageScroll,y+pageScroll.y-area.top+12);
}
} // namespace records

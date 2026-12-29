#include "studio.hpp"
#include <SDL3/SDL_time.h>
namespace ml::ui {
namespace {
string clockLabel(int64_t stamp){
    if(stamp>INT64_MAX/1000000||stamp<=0)return "—";
    SDL_DateTime t{};
    if(!SDL_TimeToDateTime(stamp*1000000,&t,true))return "—";
    return fmt("%02d.%02d.%04d   %02d:%02d:%02d",t.day,t.month,t.year,t.hour,t.minute,t.second);
}
string itemTitle(const archive::Entry& e){
    return e.pinned()?e.name:e.source.empty()?e.title:e.source;
}
}
void Studio::archivePanel(R pane){
    auto& a=archives;
    auto header=pane.top(33);
    if(button(header.left(136),ic::FileAudio,tr("Этот проект","This project"),!a.all?Active:Fill)&&a.all){openArchive(false);return;}
    if(button(header.sub(142,0,124,33),ic::History,tr("Все проекты","All projects"),a.all?Active:Fill)&&!a.all){openArchive(true);return;}
    auto add=header.end(205);
    if(button(add,ic::FilePlus2,tr("Запомнить проект","New checkpoint"),Primary)){
        returnTo=Window::Archive;
        prompt(tr("Название версии","Checkpoint name"),doc.title,[this](string value){pinProject(value);},
            tr("Сохраняет монтаж и состояние микшера. Медиаданные остаются в исходных файлах.",
               "Save the arrangement and mix. Media stays in its source files."));return;
    }
    auto slots=add.shift(-180).left(156);
    text({header.x+278,header.y,slots.x-header.x-288,header.h},tr("При сохранении","On project save"),12.6f,pal.muted,Regular,Right);
    auto label=[](int n){return n?fmt(tr("Последние %d","Keep last %d"),n):string(tr("Без истории","No history"));};
    if(select(slots,label(prefs.archiveSlots),tr("Предыдущее состояние на диске перед сохранением. Именованные версии хранятся отдельно.",
        "Keep the old file before saving. Named checkpoints are independent."))){
        Choices opts;
        for(int i:{0,3,5,10,20})opts.emplace_back(label(i),[this,i]{prefs.archiveSlots=i;savePrefs();},nullptr,"",i==prefs.archiveSlots);
        pop(std::move(opts),slots);
    }
    auto body=pane.sub(0,49,pane.w,pane.h-107);
    auto side=body.left(336);
    auto search=side.top(32);
    if(entry(search.left(294),"##history_filter",a.filter,sizeof a.filter,tr("Проект или версия…","Project or checkpoint…")))a.laneScroll=a.row=a.scroll=0;
    if(icon(search.end(34),ic::Pin,tr("Только именованные","Named checkpoints only"),a.pins)){
        a.pins=!a.pins;a.row=a.laneScroll=a.scroll=0;
    }
    vector<const archive::Entry*> entries;
    for(auto& e:a.index.items){
        if(a.pins&&!e.pinned())continue;
        if(a.filter[0]&&!SDL_strcasestr(e.title.c_str(),a.filter)&&!SDL_strcasestr(e.source.c_str(),a.filter)&&!SDL_strcasestr(e.name.c_str(),a.filter))continue;
        entries.push_back(&e);
    }
    int total=int(entries.size());
    a.row=clamp(a.row,0,std::max(0,total-1));
    auto left=side.foot(side.h-41);
    int visible=std::max(1,int(left.h/54));
    float step=left.h/visible;
    box(left,pal.graph,7);outline(left,pal.line,7);
    scroll(left,a.scroll,total,visible);
    for(int i=a.scroll;i<std::min(total,a.scroll+visible);++i){
        auto& e=*entries[i];
        auto b=left.sub(5,(i-a.scroll)*step+3,left.w-20,step-5);
        bool active=i==a.row;
        C color=e.pinned()?pal.accent:pal.mint;
        if(active||hot(b))box(b,active?blend(pal.panel,color,.14f):pal.head,5);
        if(active)box({b.x,b.y+6,3,b.h-12},color,2);
        glyph(b.left(41),e.pinned()?ic::Pin:ic::FileClock,active||e.pinned()?color:pal.muted,16);
        auto label=b.sub(42,b.h*.5f-20,b.w-50,22);
        text(label,itemTitle(e),13.3f,active?pal.ink:pal.text,Strong);
        text(label.shift(0,20),clockLabel(e.stamp),11.8f,pal.muted,Mono);
        text(label.shift(0,20).end(99),timecode(e.stats.duration,false),11.8f,pal.muted,Mono,Right);
        if(hot(b))pointer();
        if(hit(b)){a.row=i;a.laneScroll=0;}
    }
    scrollbar(left.end(6).pad(1,4).shift(-3),a.scroll,total,visible);
    auto right=body.end(body.w-side.w-13);
    box(right,pal.graph,7);outline(right,pal.line,7);
    auto row=right.pad(18,13);
    auto footer=pane.foot(34);
    if(!total){
        text(left,tr("Здесь пока нет версий","No versions to display"),13,pal.muted,Strong,Center);
        glyph(row.shift(0,-57),ic::History,pal.accent,35);
        text(row.shift(0,-3),a.index.items.empty()?tr("Сохраните этап работы","Keep a milestone"):
            tr("Нет подходящих версий","No matching versions"),18,pal.ink,Bold,Center);
        auto note=row.sub(51,row.h*.5f+26,row.w-102,110);
        paragraph(note,a.index.items.empty()?tr(
            "Нажмите «Запомнить проект». Перед повторной записью файла его прошлое состояние тоже попадёт сюда, если история включена.",
            "Choose New checkpoint. When history is enabled, saving over a project also keeps the previous file here."):
            tr("Измените запрос или выключите фильтр с булавкой.","Change your search or turn off the pin filter."),14,pal.muted);
    }else{
        auto& e=*entries[a.row];auto& u=e.stats;auto& v=a.current;
        text(row.top(26).left(row.w-155),itemTitle(e),17.4f,pal.ink,Bold);
        hint(row.top(26),itemTitle(e));
        text(row.top(26).end(149),e.pinned()?tr("Именованная","Named"):tr("До сохранения","Before save"),12,e.pinned()?pal.accent:pal.mint,Strong,Right);
        text(row.sub(0,28,row.w,21),e.title+"    ·    "+clockLabel(e.stamp)+fmt("    ·    %.1f BPM    ·    %.1f kHz",u.bpm,u.rate/1000.),12.1f,pal.muted);
        float w=row.w/4;
        auto counter=[&](int i,const char* name,int was,int current){
            auto cell=row.sub(i*w,61,w-5,58);
            box(cell,pal.panel,5);
            text(cell.pad(10,4).top(18),name,12,pal.muted,Strong);
            text(cell.pad(10,6).foot(28),std::to_string(was),17,pal.ink,Mono);
            int delta=was-current;
            if(delta)text(cell.pad(9,7).foot(24).end(w*.45f),fmt("%+d",delta),11.5f,delta>0?pal.mint:pal.gold,Mono,Right);
            hint(cell,fmt(tr("Сейчас в проекте  %d","Current project  %d"),current));
        };
        counter(0,tr("Дорожки","Tracks"),u.tracks,v.tracks);
        counter(1,tr("Клипы","Clips"),u.clips,v.clips);
        counter(2,tr("Ноты","Notes"),u.notes,v.notes);
        counter(3,tr("Эффекты","Devices"),u.devices,v.devices);
        auto line=row.sub(0,129,row.w,22);
        text(line,tr("Разница с открытым проектом","Difference from the current project"),12.4f,pal.muted);
        text(line.end(199),timecode(u.duration)+"   ·   "+fmt("%.2f MB",e.bytes/1048576.),12,pal.text,Mono,Right);
        auto table=row.sub(0,159,row.w,row.h-201);
        box(table,pal.panel,5);
        int count=int(u.channels.size());
        int rows=std::max(1,int((table.h-12)/25));
        scroll(table,a.laneScroll,count,rows);
        for(int i=a.laneScroll;i<std::min(count,a.laneScroll+rows);++i){
            auto& channel=u.channels[i];
            auto b=table.sub(11,6+(i-a.laneScroll)*25,table.w-28,24);
            auto ink=channel.mute?pal.faint:colors[channel.color&7];
            box(b.left(3).pad(0,5),ink,2);
            text(b.sub(11,0,150,b.h),channel.name,12.4f,channel.mute?pal.faint:pal.text);
            R bar=b.sub(164,8,b.w-323,8);
            box(bar,pal.control,2);
            if(channel.duration>0)box(bar.left(std::max(1.f,bar.w*float(channel.duration/std::max(.0001,u.duration)))),ink,2);
            text(b.end(146).left(55),fmt("%d",channel.clips),12,pal.muted,Mono,Right);
            text(b.end(90),channel.mute?string("MUTE"):fmt("%+.1f dB",channel.volume),12,ink,Mono,Right);
            hint(b,channel.name+"   ·   "+timecode(channel.duration)+fmt(tr("   ·   Эффекты %d","   ·   Devices %d"),channel.devices));
        }
        if(!count)text(table,tr("Без дорожек","No tracks"),12.5f,pal.muted,Strong,Center);
        scrollbar(table.end(6).pad(1,4).shift(-3),a.laneScroll,count,rows);
        text(row.foot(26),tr("Откроется отдельная копия со ссылками на исходники.","Opens a separate copy that references the original media."),12.5f,pal.muted);
        auto load=footer.end(193);
        if(button(load,ic::FolderOpen,tr("Открыть копию","Open copy"),Primary)){recallProject(e);return;}
        if(!e.pinned()&&button(load.shift(-181).left(169),ic::Pin,tr("Закрепить…","Keep a copy…"),Fill)){
            returnTo=Window::Archive;
            prompt(tr("Название версии","Checkpoint name"),e.title,[this,e](string title){keepProject(e,title);});return;
        }
    }
    box(pane.foot(47).top(1),pal.line);
    auto folder=footer.left(176);
    if(button(folder,ic::Folder,tr("Папка истории","History folder"),Fill)){
        auto dir=archive::folder(paths,a.all?0:doc.master.id);
        if(!fs::is_directory(dir)||!SDL_OpenURL(fileUrl(dir).c_str()))message(tr("Сначала создайте версию","Save a checkpoint first"));
    }
    auto summary=footer.sub(192,0,footer.w-576,footer.h);
    text(summary,fmt(tr("Версии  %d    ·    %.1f МБ","Versions  %d    ·    %.1f MB"),total,a.index.bytes/1048576.),12.5f,pal.muted);
    if(a.index.rejected)text(summary.end(145),fmt(tr("Пропущено  %d","Skipped  %d"),a.index.rejected),12,pal.gold,Strong,Right);
}
}

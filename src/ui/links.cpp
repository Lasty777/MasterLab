#include "studio.hpp"

namespace ml::ui {
void Studio::pauseLinks(int index){
    for(auto& g:doc.editGroups)if(g.index==index){
        rememberChange(tr("Связанный монтаж","Linked editing"));
        g.enabled=!g.enabled;
        message(g.name+(g.enabled?tr(" · Монтаж связан"," · Edits linked"):tr(" · Связь приостановлена"," · Linked editing paused")));
        return;
    }
}
void Studio::openLinks(Id focus){
    if(doc.tracks.empty()){message(tr("Сначала добавьте дорожки","Add tracks first"));return;}
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    links={};links.focus=focus?focus:track()?edit.track:doc.tracks.front().id;
    links.length=std::max(.1,doc.duration());
    auto* g=doc.linkFor(links.focus);linkSelect(g?g->index:0);
    show(Window::Links);
}
void Studio::linkSelect(int index){
    auto& d=links;
    d.group={};d.picked.clear();d.anchor=-1;
    auto* g=doc.linkNumber(index);
    if(g){
        d.group=*g;
        d.picked.insert(g->tracks.begin(),g->tracks.end());
    }else{
        d.picked.insert(d.focus);
        if(!edit.range()&&edit.multi())for(auto& t:doc.tracks)
            for(auto& c:t.clips)if(edit.selected(c.id)){d.picked.insert(t.id);break;}
    }
    auto name=d.group.name.substr(0,sizeof(d.name)-1);
    if(name.size()<d.group.name.size())while(name.size()&&(uint8_t(d.group.name[name.size()])&192)==128)name.pop_back();
    std::snprintf(d.name,sizeof(d.name),"%s",name.c_str());
    d.scroll=std::max(0,rowOf(doc,d.focus)-3);
}
void Studio::linkApply(bool remove){
    auto& d=links;
    if(remove){
        if(!d.group.index)return;
        rememberChange(tr("Разъединить дорожки","Unlink tracks"));
        linked::release(doc,d.group.index);
    }else{
        if(d.picked.size()<2)return;
        auto draft=d.group;draft.name=d.name;draft.tracks.clear();
        for(auto& t:doc.tracks)if(d.picked.contains(t.id))draft.tracks.push_back(t.id);
        auto p=doc;
        linked::assign(p,std::move(draft));
        rememberChange(tr("Связать дорожки","Link tracks"));
        doc.editGroups=std::move(p.editGroups);
    }
    close();
}
void Studio::linkList(R r){
    auto& d=links;
    box(r,pal.graph,7);outline(r,pal.line,7);
    auto top=r.top(36).pad(14,0);
    text(top.left(148),tr("Дорожки","Tracks"),13.4f,pal.text,Strong);
    text(top.end(336).left(197),timecode(0)+"    —    "+timecode(d.length),11.5f,pal.muted,Mono,Center);
    text(top.end(132).left(70),tr("Дубли","Takes"),12.6f,pal.muted,Strong,Center);
    text(top.end(57),tr("Связь","Link"),12.6f,pal.muted,Strong,Center);
    box(r.sub(0,35,r.w,1),pal.line);
    auto area=r.sub(5,42,r.w-10,r.h-48);
    const int count=int(doc.tracks.size()),visible=7;
    scroll(area,d.scroll,count,visible);
    d.scroll=clamp(d.scroll,0,std::max(0,count-visible));
    float height=area.h/visible;
    for(int i=0;i<visible&&i+d.scroll<count;++i){
        auto row=area.sub(0,i*height,area.w-9,height-3);
        int index=i+d.scroll;
        auto& t=doc.tracks[index];
        auto tint=colors[t.color%8];
        bool on=d.picked.contains(t.id),over=hot(row);
        box(row,on?blend(pal.head,tint,.085f):over?pal.hot:pal.panel,5);
        if(on||over)outline(row,on?alpha(tint,110):pal.border,5);
        auto check=row.sub(11,(row.h-18)*.5f,18,18);
        box(check,on?tint:pal.control,4);
        if(on)glyph(check,ic::Check,pal.graph,14);
        else outline(check,pal.border,4);
        text(row.sub(37,0,26,row.h),fmt("%02d",index+1),12.4f,tint,Mono,Center);
        auto title=row.sub(70,0,row.w-418,row.h);
        text(title.top(row.h*.54f).shift(0,2),t.name,13.7f,on?pal.ink:pal.text,Strong);
        auto count=std::count_if(t.clips.begin(),t.clips.end(),[](auto& c){return !c.sessionOnly;});
        string details=t.frozen?tr("Заморожено","Frozen"):fmt(tr("Клипов   %d","Clips   %d"),int(count));
        text(title.foot(row.h*.47f).shift(0,-2),details,12,t.frozen?pal.gold:pal.muted);
        R preview=row.end(335).left(190).pad(0,8);
        box(preview,pal.graph,4);
        for(int k=1;k<4;++k)box(preview.sub(preview.w*k/4,0,1,preview.h),alpha(pal.border,93));
        clip(preview);
        for(auto& c:t.clips)if(!c.sessionOnly){
            auto a=float(c.start/d.length),b=float(c.end()/d.length);
            auto span=preview.sub(preview.w*a,2,std::max(1.f,(b-a)*preview.w-1),preview.h-4);
            box(span,alpha(tint,c.muted?38:81),2);
            if(c.src&&span.w>4){
                auto n=std::min(190,int(span.w));
                float amp=span.h*.44f/std::max(.15f,c.src->peak);
                for(int j=0;j<n;++j){
                    auto l=c.sourceAt(c.duration*j/n)*c.src->rate,h=c.sourceAt(c.duration*(j+1)/n)*c.src->rate;
                    auto signal=c.src->overview(int64_t(std::min(l,h)),int64_t(std::ceil(std::max(l,h))));
                    box({span.x+j,span.cy()-amp*signal.hi,1,std::max(.6f,amp*(signal.hi-signal.lo))},alpha(tint,c.muted?70:194));
                }
            }else if(c.midi&&span.w>3){
                int left=128;
                for(auto& n:c.notes){
                    float x=span.x+span.w*float(doc.spanTime(c.start,n.beat)/c.duration);
                    float w=span.w*float(doc.spanTime(c.start,n.length)/c.duration);
                    box({x,span.y+2+(n.key%9)*(span.h-5)/9.f,std::max(1.f,w),1.6f},alpha(tint,210));
                    if(!--left)break;
                }
            }
        }
        unclip();
        text(row.end(131).left(69),std::to_string(t.takes.size()),13,t.takes.empty()?pal.faint:pal.ink,Mono,Center);
        auto badge=row.end(51);
        if(auto* g=doc.linkFor(t.id)){
            auto col=g->enabled?colors[(g->index-1)%8]:pal.faint;
            glyph(badge.left(17),g->enabled?ic::Link2:ic::Link2Off,col,14);
            text(badge.end(32),fmt("%02d",g->index),12.7f,col,Mono,Center);
            hint(badge,g->name);
        }else text(badge,"—",13,pal.faint,Regular,Center);
        if(over){
            pointer();
            if(pressed){
                if(shift&&d.anchor>=0){
                    for(int j=std::min(index,d.anchor);j<=std::max(index,d.anchor);++j)d.picked.insert(doc.tracks[j].id);
                }else if(on)d.picked.erase(t.id);else d.picked.insert(t.id);
                d.anchor=index;
            }
        }
    }
    scrollbar(area.end(5),d.scroll,count,visible);
}
void Studio::linkPanel(R r){
    auto& d=links;auto& group=d.group;
    auto top=r.top(32);
    auto current=top.left(241);
    auto title=group.index?fmt("%02d    %s",group.index,group.name.c_str()):tr("Новая связь","New link");
    if(select(current,title)){
        Choices rows;
        rows.emplace_back(tr("Новая связь","New link"),[this]{linkSelect(0);},ic::Plus,"",!group.index);
        for(auto& g:doc.editGroups)rows.emplace_back(fmt("%02d    %s",g.index,g.name.c_str()),[this,k=g.index]{linkSelect(k);},
            g.enabled?ic::Link2:ic::Link2Off,fmt("×%d",int(g.tracks.size())),group.index==g.index,false,colors[(g.index-1)%8]);
        pop(std::move(rows),current,260);
    }
    if(button(top.sub(249,0,36,32),ic::Plus,{},Fill,tr("Создать ещё одну связь","Create another link"),15))linkSelect(0);
    if(button(top.sub(303,0,151,32),ic::CheckCheck,tr("Все аудио","All audio"),Fill)){
        d.picked.clear();
        for(auto& t:doc.tracks)if(std::any_of(t.clips.begin(),t.clips.end(),[](auto& c){return !c.sessionOnly&&!c.midi&&c.src;}))d.picked.insert(t.id);
    }
    auto* selected=doc.track(d.focus);
    if(button(top.sub(461,0,119,32),ic::FolderTree,tr("Группа","Group"),selected&&selected->output?Fill:Disabled,
        tr("Дорожки, направленные в ту же группу микшера","Select tracks in this mixer group"))){
        d.picked.clear();
        for(auto& t:doc.tracks)if(doc.memberOf(t.id,selected->output))d.picked.insert(t.id);
    }
    auto state=top.end(345);
    box(state,blend(pal.graph,pal.mint,group.enabled?.09f:.01f),5);
    glyph(state.sub(7,0,29,32),group.enabled?ic::Link2:ic::Link2Off,group.enabled?pal.mint:pal.muted,16);
    text(state.sub(41,0,134,32),fmt(tr("Выбрано    %d","Selected    %d"),int(d.picked.size())),13,pal.ink,Strong);
    if(button(state.end(152).pad(3,3),group.enabled?ic::Pause:ic::Play,group.enabled?tr("Приостановить","Pause link"):tr("Возобновить","Resume link"),
        group.enabled?Plain:Active,tr("Временная пауза сохраняет состав связи","Temporarily suspend linked edits without losing members"),12.4f))group.enabled=!group.enabled;
    auto body=r.sub(0,46,r.w,r.h-101);
    linkList(body.left(r.w-360));
    auto panel=body.end(345);
    box(panel,pal.head,6);outline(panel,pal.line,6);
    auto side=panel.pad(15,13);
    text(side.top(21),tr("Название","Name"),13,pal.muted,Strong);
    entry(side.sub(0,26,side.w,32),"##linkName",d.name,sizeof(d.name),tr("Например, ударные","For example, drums"));
    box(side.sub(0,72,side.w,1),pal.line);
    auto setting=[&](int i,bool* flag,const char* label,const char* help){
        auto line=side.sub(0,81+73*i,side.w,31);
        if(flag)toggle(line,label,*flag);
        else{
            glyph(line.left(22),ic::MoveHorizontal,pal.mint,17);
            text(line.sub(30,0,line.w-30,31),label,14,pal.ink,Strong);
        }
        paragraph(line.sub(0,31,line.w,37),help,12.7f,pal.muted);
    };
    setting(0,nullptr,tr("Монтаж на шкале","Timeline edits"),tr("Перемещение, обрезка, разрез и дублирование. Сдвиг звука внутри клипа.","Move, trim, split, duplicate and slip the audio inside clips."));
    setting(1,&group.edges,tr("Фейды и переходы","Fades and crossfades"),tr("Одинаковые границы и форма кривых на всех микрофонах.","Match the edges and fade curves on all microphones."));
    setting(2,&group.takes,tr("Монтаж дублей","Take editing"),tr("Прослушивание и выбор одной фразы из совпадающих дублей.","Audition and promote the same phrase across matching takes."));
    setting(3,&group.levels,tr("Уровень и отключение клипов","Clip gain and mute"),tr("Изменения уровня в дБ сохраняют разницу между каналами.","Gain changes in dB retain the level difference between channels."));
    auto foot=r.foot(37);
    bool displaced=false,frozen=false;
    for(auto id:d.picked){
        if(auto* g=doc.linkFor(id);g&&g->index!=group.index)displaced=true;
        if(auto* t=doc.track(id);t&&t->frozen)frozen=true;
    }
    if(group.index&&button(foot.left(157),ic::Link2Off,tr("Разъединить","Unlink tracks"),Fill)){
        linkApply(true);return;
    }
    auto info=foot.sub(group.index?174:0,0,r.w-(group.index?450:279),37);
    if(displaced)paragraph(info,tr("Выбранные дорожки перейдут из прежней связи в эту.","Selected tracks will move from their previous edit group."),12.6f,pal.gold);
    else if(frozen)paragraph(info,tr("Перед монтажом разморозьте выбранные дорожки.","Unfreeze these tracks before editing."),12.6f,pal.gold);
    else paragraph(info,tr("Для целых клипов нужны общие границы. При разной длине выделите время. Shift выбирает соседние дорожки.",
                           "Whole clips need matching edges. Use a time selection for unequal lengths. Shift selects a range of tracks."),12.6f,pal.muted);
    if(button(foot.end(257).left(100),nullptr,tr("Отмена","Cancel"),Fill)){close();return;}
    if(button(foot.end(145),ic::Check,group.index?tr("Применить","Apply"):tr("Связать","Link tracks"),d.picked.size()>=2?Primary:Disabled,"Ctrl + Enter")||
        (live&&ctrl&&ImGui::IsKeyPressed(ImGuiKey_Enter,false)))linkApply();
}
}

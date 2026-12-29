#include "studio.hpp"
namespace ml::ui {
void Studio::searchPlugin(){
    auto* slot=effect();
    if(!slot||slot->type!=Fx::Plugin||slot->missing()||recording())return;
    if(plugSearch.slot!=slot->id||plugSearch.host.lock()!=slot->plugin)plugSearch={};
    job(tr("Получаю список параметров VST","Reading plug-in parameters"),
        [this,id=slot->id,host=slot->plugin](const Progress& cb){
        vector<plug::Parameter> data;
        auto count=clamp(host->parameterCount(),0,65536);
        data.reserve(count);
        for(int start=0;start<count;start+=plug::pageSize){
            progress(cb,float(start)/count);
            auto page=host->parameters(start);
            if(!host->healthy())throw Error(tr("Плагин не отвечает","Plug-in did not respond"));
            for(auto& q:page)if(q.index>=start&&q.index<std::min(count,start+plug::pageSize))data.push_back(q);
        }
        progress(cb,1.f);
        return [this,id,host,data=std::move(data)]()mutable{
            if(!effect()||effect()->id!=id||effect()->plugin!=host)return;
            plugSearch.slot=id;plugSearch.host=host;plugSearch.rows=std::move(data);
            plugSearch.dirty=plugSearch.focus=true;
            show(Window::VstParameters);
        };
    });
}
void Studio::visitParameter(const plug::Parameter& item,int action){
    auto* slot=effect();if(!slot||slot->type!=Fx::Plugin||slot->missing()||slot->id!=plugSearch.slot)return;
    auto values=slot->plugin->parameters(item.index);
    auto match=std::find_if(values.begin(),values.end(),[&](auto& v){return v.index==item.index&&item.id==v.id;});
    if(match==values.end()){
        message(tr("Параметр изменился. Обновите список.","Parameter changed. Refresh the list."),true);
        return;
    }
    auto p=*match;
    close();tabId=Tab::Devices;plugSearch.jump=p.index;refreshParams=true;
    if(action==1)automatePlugin(bus().id,slot->id,p);
    if(action==2)quickMacro(slot->id,p.index,&p);
}
void Studio::pluginFinder(R b){
    auto* m=effect();auto& s=plugSearch;
    if(!m||m->id!=s.slot||m->plugin!=s.host.lock()||m->missing()){
        text(b,tr("Плагин недоступен","Plug-in unavailable"),15,pal.gold,Strong,Center);return;
    }
    auto& owner=bus();
    auto recent=[&](uint32_t id){
        auto it=std::find(lastVstMoves.begin(),lastVstMoves.end(),std::pair{m->id,id});
        return it==lastVstMoves.end()?-1:int(it-lastVstMoves.begin());
    };
    auto automated=[&](const plug::Parameter& p){
        auto* l=owner.lane(Target::Parameter,m->id,p.index);return l&&l->pluginId==p.id&&!l->points.empty();
    };
    auto mapped=[&](const plug::Parameter& p){return bool(owner.macros.find(m->id,p.index));};
    auto head=b.top(32);
    bool enter=entry(head.left(362),"##vst_param",s.input,sizeof s.input,tr("Название, номер или ID","Name, number or ID"),s.focus);
    s.focus=false;
    vector<string> filters{tr("Все параметры","All parameters"),tr("Недавние в VST","Recent in editor"),
        tr("С автоматизацией","Automated"),tr("Связаны с макросом","Mapped to macros"),tr("Можно менять","Writable")};
    R menu=head.sub(371,0,208,32);
    if(select(menu,filters[s.filter]))options(menu,filters,s.filter,[this](int i){plugSearch.filter=i;plugSearch.dirty=true;});
    if(button(head.end(134),ic::RefreshCw,tr("Обновить","Refresh"),Fill)){searchPlugin();return;}
    if(icon(head.sub(597,0,34,32),ic::History,tr("Последняя ручка в окне VST","Last parameter touched in editor"),s.filter==1)){
        s.filter=s.filter==1?0:1;s.dirty=true;s.input[0]=0;
    }
    if(s.dirty||s.query!=s.input){
        s.query=s.input;s.dirty=false;s.index=0;s.offset=0;s.visible.clear();
        for(int i=0;i<int(s.rows.size());++i){
            auto& p=s.rows[i];
            if(s.filter==1&&recent(p.id)<0)continue;
            if(s.filter==2&&!automated(p))continue;
            if(s.filter==3&&!mapped(p))continue;
            if(s.filter==4&&(p.flags&1))continue;
            if(!s.query.empty()&&!SDL_strcasestr(plug::str(p.name).c_str(),s.input)&&
                !SDL_strcasestr(fmt("#%d   %u",p.index+1,p.id).c_str(),s.input))continue;
            s.visible.push_back(i);
        }
        if(s.filter==1)std::sort(s.visible.begin(),s.visible.end(),[&](int a,int b){return recent(s.rows[a].id)<recent(s.rows[b].id);});
    }
    int total=int(s.visible.size());
    auto table=b.sub(0,47,b.w,337);
    box(table,pal.graph,7);outline(table,pal.line,7);
    auto heading=table.top(32);
    text(heading.sub(12,0,55,32),"#",12,pal.muted,Mono);
    text(heading.sub(78,0,289,32),m->name(),13,pal.ink,Strong);
    text(heading.sub(376,0,137,32),tr("Значение","Value"),12,pal.muted,Strong);
    text(heading.sub(532,0,106,32),"ID",12,pal.muted,Strong);
    text(heading.end(152),tr("Назначения","Assignments"),12,pal.muted,Strong);
    line(table.x,heading.bottom(),table.right(),heading.bottom(),pal.line);
    constexpr int shown=8;
    auto key=[&](ImGuiKey which){return live&&!nextFocus&&ImGui::IsKeyPressed(which,true);};
    int step=int(key(ImGuiKey_DownArrow))-int(key(ImGuiKey_UpArrow))+shown*(int(key(ImGuiKey_PageDown))-int(key(ImGuiKey_PageUp)));
    if(total&&step){
        s.index=clamp(s.index+step,0,total-1);
        s.offset=clamp(s.offset,std::max(0,s.index-shown+1),s.index);
    }
    scroll(table,s.offset,total,shown);
    if(!total)text(table,s.filter==1?tr("Сначала измените параметр в окне плагина","Move a control in the plug-in editor first"):
        tr("Нет подходящих параметров","No matching parameters"),14,pal.muted,Regular,Center);
    for(int i=s.offset;i<std::min(total,s.offset+shown);++i){
        auto& p=s.rows[s.visible[i]];
        auto r=table.sub(0,37+(i-s.offset)*37,b.w-11,35);
        if(hot(r)||s.index==i)box(r.pad(5,0),s.index==i?alpha(pal.accent,35):pal.head,5);
        text(r.sub(12,0,58,r.h),fmt("%d",p.index+1),12,s.index==i?pal.accent:pal.muted,Mono);
        auto title=plug::str(p.name);
        text(r.sub(78,0,287,r.h),title.empty()?tr("Параметр","Parameter"):title,13,pal.ink,Strong);
        auto value=plug::str(p.text);
        text(r.sub(376,0,147,r.h),value.empty()?percent(p.value):value,12.5f,pal.mint,Mono);
        text(r.sub(532,0,106,r.h),fmt("%u",p.id),12,pal.text,Mono);
        if(p.flags&1)glyph(r.sub(644,0,30,r.h),ic::Lock,pal.muted,14);
        if(automated(p))glyph(r.sub(674,0,30,r.h),ic::ChartSpline,pal.gold,16);
        if(mapped(p))glyph(r.sub(704,0,30,r.h),ic::CircleGauge,pal.mint,16);
        if(recent(p.id)>=0)glyph(r.end(48),ic::History,pal.accent,16);
        if(hot(r)){pointer();hint(r,title+"    "+percent(p.value));}
        if(hit(r)){s.index=i;if(dbl){visitParameter(p,0);return;}}
    }
    scrollbar(table.end(6).shift(-1),s.offset,total,shown);
    R status=b.foot(79).top(31);
    text(status.left(216),fmt(tr("Найдено %d из %d","Found %d of %d"),total,int(s.rows.size())),12.5f,pal.text,Strong);
    text(status.end(582),tr("Значения на момент поиска    ·    ↑ ↓ Выбор    ·    Enter Перейти",
        "Values at scan time    ·    ↑ ↓ Select    ·    Enter Reveal"),12,pal.muted,Regular,Right);
    R foot=b.foot(35);
    auto* selected=s.index>=0&&s.index<total?&s.rows[s.visible[s.index]]:nullptr;
    bool editable=selected&&!(selected->flags&1);
    if(button(foot.left(203),ic::ChartSpline,tr("Автоматизация","Automate"),editable?Fill:Disabled)&&editable){
        visitParameter(*selected,1);return;
    }
    if(button(foot.sub(212,0,203,35),ic::CircleGauge,tr("Связать с макросом","Map to macro"),editable?Fill:Disabled)&&editable){
        visitParameter(*selected,2);return;
    }
    if((button(foot.end(217),ic::ArrowRight,tr("Показать ручку","Reveal control"),selected?Primary:Disabled)||enter||key(ImGuiKey_Enter))&&selected)
        visitParameter(*selected,0);
}
}

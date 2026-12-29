#include "studio.hpp"

namespace ml::ui {
void Studio::DspCosts::add(const WorkProfile& trace,int underruns){
    if(hold||trace.budget<=0)return;
    ++blocks;workers=trace.workers;xruns=underruns;truncated|=trace.truncated;
    float k=1-std::exp(-trace.budget/440.f);
    float amount=trace.elapsed/trace.budget;
    total.update(amount,trace.elapsed,k,trace.latency,blocks);
    for(int i=0;i<trace.count;++i){
        auto& m=trace.items[i];
        rows[m.id].update(m.ms/trace.budget,m.ms,k,m.latency,blocks);
    }
    sum+=trace.elapsed;millis+=trace.budget;highest=std::max(highest,amount);
    if(millis>=40){
        trail[position]={sum/millis,highest};
        position=(position+1)%history;count=std::min(count+1,history);
        sum=millis=highest=0;
    }
}
static string loadFraction(float ratio){
    if(ratio>9.99f)return ">999%";
    if(ratio>0&&ratio<.00005f)return "<0.01%";
    return fmt(ratio<.01f?"%.2f%%":ratio<1?"%.1f%%":"%.0f%%",ratio*100);
}
void Studio::performanceChart(R rect){
    auto& p=dsp;
    auto tone=[&](float v){return v<.72f?pal.mint:v<1?pal.gold:pal.red;};
    box(rect,pal.graph,6);outline(rect,pal.line,6);
    auto top=rect.pad(14,8).top(23);
    text(top.left(top.w*.50f),tr("Время обработки DSP","DSP processing time"),13.3f,pal.text,Strong);
    auto avg=top.end(std::min(218.f,top.w*.52f));
    circ(avg.x+5,avg.cy(),3,pal.mint);
    text(avg.shift(14).left(91),tr("Среднее","Average"),11.5f,pal.muted);
    circ(avg.x+108,avg.cy(),3,pal.accent);
    text(avg.shift(118).left(80),tr("Пик","Peak"),11.5f,pal.muted);
    auto plot=rect.sub(15,39,rect.w-69,rect.h-54);
    if(!p.blocks){
        text(plot,tr("Начните воспроизведение для замера","Start playback to measure load"),13,pal.muted,Regular,Center);return;
    }
    float high=0;
    for(auto& bin:p.trail)high=std::max(high,bin.peak);
    float scale=float(step125(std::max(.005f,high)*50.)*.02);
    auto y=[&](float x){return plot.bottom()-std::min(1.f,x/scale)*plot.h;};
    for(float level:{0.f,.5f,1.f}){
        float at=y(level*scale);
        line(plot.x,at,plot.right(),at,pal.line);
        text({plot.right()+3,at-8,43,16},percent(level*scale),10,pal.muted,Mono,Right);
    }
    const float dx=plot.w/p.history;
    int start=p.history-p.count;
    auto lookup=[&](int i){return p.trail[(p.position+i)%p.history];};
    for(int i=start;i<p.history;++i){
        auto s=lookup(i);
        float x=plot.x+dx*i;
        float a=y(s.average),b=y(s.peak);
        C accent=s.peak>=1?pal.red:pal.accent;
        gradient({x,a,dx+.5f,plot.bottom()-a},alpha(tone(s.average),85),alpha(pal.mint,14));
        if(i>start){
            auto prev=lookup(i-1);
            line(x-dx,y(prev.peak),x,b,accent,1.25f);
            line(x-dx,y(prev.average),x,a,tone(s.average),1.7f);
        }
    }
    if(scale>=1)line(plot.x,y(1),plot.right(),y(1),pal.red);
    if(hot(plot)&&p.count){
        int i=clamp(int(plot.nx(mouse.x)*p.history),start,p.history-1);
        auto s=lookup(i);
        line(plot.x+dx*i,plot.y,plot.x+dx*i,plot.bottom(),pal.text);
        hint(plot,fmt(tr("Среднее %.2f%%    Пик %.2f%%","Average %.2f%%    Peak %.2f%%"),100*s.average,100*s.peak));
    }
}
void Studio::performancePanel(R r){
    auto& p=dsp;
    auto tone=[&](float v){return v<.72f?pal.mint:v<1?pal.gold:pal.red;};
    auto h=clamp(r.h*.258f,105.f,139.f);
    auto stats=r.top(h).left(r.w*.45f);
    performanceChart(r.top(h).end(r.w-stats.w-10));
    auto card=[&](int i,const char* label,string value,C color,string detail={}){
        float w=(stats.w-8)/2,y=(stats.h-8)/2;
        auto b=stats.sub(i%2*(w+8),i/2*(y+8),w,y);
        box(b,pal.head,6);outline(b,pal.line,6);
        b=b.pad(11,5);
        text(b.top(17),label,11.8f,pal.muted,Strong);
        text(b.foot(b.h-17),value,b.h<46?16:19,color,Mono);
        if(!detail.empty())hint(b,detail);
    };
    float lag=1000.f*p.total.latency/doc.rate;
    card(0,tr("Средняя нагрузка","Average load"),p.blocks?loadFraction(p.total.mean):"—",tone(p.total.mean),
        tr("Доля длительности аудиоблока. Замер включает ожидание плагинов.","Share of audio block duration, including time spent waiting on plug-ins."));
    card(1,tr("Максимум","Maximum"),p.blocks?loadFraction(p.total.peak):"—",tone(p.total.peak));
    card(2,tr("Задержка эффектов","Effect latency"),p.blocks?fmt("%.2f ms",lag):"—",pal.text,
        fmt(tr("%d отсчётов. Задержка устройства не включена.","%d samples. Device latency is separate."),p.total.latency));
    card(3,tr("Пропуски буфера","Buffer underruns"),p.blocks?std::to_string(p.xruns):"—",p.xruns?pal.red:pal.text,
        tr("Счётчик транспорта с начала воспроизведения или перемотки.","Transport counter since play or seek."));
    auto bar=r.sub(0,h+11,r.w,30);
    auto change=[&]{p.scroll=0;p.sorted.clear();};
    if(tab(bar.left(123),ic::Rows3,tr("Каналы","Channels"),!p.effects)){p.effects=false;change();}
    if(tab(bar.sub(128,0,134,30),ic::SlidersHorizontal,tr("Устройства","Devices"),p.effects)){p.effects=true;change();}
    const char* labels[]={tr("По проекту","Project order"),tr("По нагрузке","By load"),tr("По пику","By peak"),tr("По задержке","By latency")};
    auto choose=bar.sub(280,0,155,30);
    if(select(choose,labels[p.order],tr("Фиксирует порядок строк на момент выбора","Sorts once without moving rows during playback"))){
        options(choose,{labels[0],labels[1],labels[2],labels[3]},p.order,[this](int i){dsp.order=i;dsp.sorted.clear();dsp.scroll=0;});
    }
    if(icon(bar.sub(440,0,30,30),ic::ListOrdered,tr("Пересортировать","Sort again")))change();
    auto cpu=bar.end(429).left(201);
    text(cpu.left(77),tr("Потоки","Threads"),12.6f,pal.muted,Strong,Center);
    if(!recording())workerChoice(cpu.end(122),true);
    else text(cpu.end(122),fmt("DSP  ×  %d",p.workers),13,pal.mint,Mono,Center);
    if(button(bar.end(214).left(109),p.hold?ic::Play:ic::Pause,p.hold?tr("Замер","Resume"):tr("Удержать","Hold"),p.hold?Active:Fill)){
        p.hold=!p.hold;
    }
    if(button(bar.end(98),ic::RotateCcw,tr("Сброс","Reset"),Fill)){
        int order=p.order;bool effects=p.effects;p={};p.order=order;p.effects=effects;
    }
    struct Entry {Bus* bus{};Track* track{};Slot* device{};Id id{};C color{};DspCosts::Item amount;};
    vector<Entry> rows;
    float channelTime=0;
    auto addRow=[&](Bus& bus,Track* track,C color){
        if(auto it=p.rows.find(bus.id);it!=p.rows.end()&&it->second.frame==p.blocks)
            channelTime+=it->second.cost;
        auto add=[&](Slot* fx){
            Entry e{&bus,track,fx,fx?fx->id:bus.id,color};
            if(auto it=p.rows.find(e.id);it!=p.rows.end()){
                e.amount=it->second;
                if(e.amount.frame!=p.blocks)e.amount.mean=e.amount.cost=0;
            }
            rows.push_back(e);
        };
        if(p.effects){for(auto& fx:bus.fx)add(&fx);}
        else add(nullptr);
    };
    for(auto& t:doc.tracks)addRow(t,&t,colors[t.color%8]);
    for(auto& b:doc.groups)addRow(b,nullptr,pal.accent);
    for(auto& b:doc.returns)addRow(b,nullptr,pal.blue);
    addRow(doc.master,nullptr,pal.mint);
    if(p.order&&p.blocks){
        if(p.sorted.size()!=rows.size()){
            auto score=[&](const Entry& e){return p.order==1?e.amount.mean:p.order==2?e.amount.peak:float(e.amount.latency);};
            std::stable_sort(rows.begin(),rows.end(),[&](const Entry& a,const Entry& b){return score(a)>score(b);});
            p.sorted.clear();for(auto& row:rows)p.sorted.push_back(row.id);
        }else{
            std::map<Id,size_t> indices;
            for(size_t i=0;i<rows.size();++i)indices[rows[i].id]=i;
            vector<Entry> sorted;sorted.reserve(rows.size());
            for(auto id:p.sorted)if(auto it=indices.find(id);it!=indices.end())sorted.push_back(rows[it->second]);
            if(sorted.size()==rows.size())rows.swap(sorted);else p.sorted.clear();
        }
    }
    auto foot=r.foot(34);
    auto header=R{r.x,bar.bottom()+9,r.w,26};
    auto body=R{r.x,header.bottom(),r.w,foot.y-header.bottom()-11};
    box(header,pal.control,4);box(body,pal.graph,4);
    int visible=std::max(1,int(body.h/32));
    float height=std::min(38.f,body.h/visible);
    int count=int(rows.size());
    scroll(body,p.scroll,count,visible);
    scrollbar(body.end(5),p.scroll,count,visible);
    float name=std::min(258.f,r.w*.287f);
    auto columns=[&](R b,int n){
        if(n==0)return b.left(name-6).pad(8,0);
        if(n==1)return b.sub(name,0,r.w-name-374,b.h);
        return b.end(367-(n-2)*91).left(84);
    };
    const char* titles[]={p.effects?tr("Устройство и канал","Device and channel"):tr("Канал","Channel"),
        tr("Доля времени каналов","Share of channel time"),tr("Блок","Block"),tr("Пик","Peak"),tr("Задержка","Latency")};
    for(int i=0;i<5;++i)text(columns(header,i),titles[i],11.5f,pal.muted,Strong,i>1?Right:Left);
    hint(columns(header,1),tr("Доля от суммы затрат всех каналов. Параллельные участки учитываются отдельно.",
                              "Share of all channel processing time. Concurrent work is counted separately."));
    if(!count)text(body,tr("В проекте пока нет устройств","There are no devices in this project"),14,pal.muted,Regular,Center);
    for(int k=0;k<visible&&k+p.scroll<count;++k){
        auto& e=rows[p.scroll+k];
        R row=body.sub(0,k*height,body.w-9,height);
        bool frozen=e.track&&e.track->frozen;
        bool off=e.device&&(!e.device->enabled||frozen||(e.bus->bypass&&e.device->type!=Fx::Poly));
        bool hitRow=hot(row.left(row.w-86));
        if(hitRow||k%2)box(row,hitRow?pal.hot:pal.panel);
        box(row.left(3).pad(0,4),e.color,1);
        string label=e.device?e.device->name()+"   ·   "+e.bus->name:e.bus->name;
        auto nameCol=columns(row,0);
        glyph(nameCol.left(20),e.device?ic::SlidersHorizontal:frozen?ic::Snowflake:e.track?ic::AudioLines:e.bus==&doc.master?ic::Gauge:ic::Network,off?pal.faint:e.color,14);
        text(nameCol.end(nameCol.w-26),label,12.7f,off?pal.faint:pal.text,Strong);
        float share=channelTime>0?e.amount.cost/channelTime:0;
        auto rule=columns(row,1);
        auto lineRect=rule.left(rule.w-69).top(6).shift(0,row.h*.5f-3);
        box(lineRect,pal.control,2);
        if(share>0)box(lineRect.left(lineRect.w*std::min(share,1.f)),e.color,2);
        text(rule.end(65),p.blocks?loadFraction(share):"—",12.5f,p.blocks?pal.text:pal.faint,Mono,Right);
        auto present=e.amount.frame==p.blocks&&p.blocks;
        text(columns(row,2),present?fmt("%.3f ms",e.amount.cost):"—",12,off?pal.faint:pal.text,Mono,Right);
        text(columns(row,3),e.amount.frame?loadFraction(e.amount.peak):"—",12,tone(e.amount.peak),Mono,Right);
        text(columns(row,4),present?fmt("%.2f ms",e.amount.latency*1000./doc.rate):"—",12,e.amount.latency?pal.gold:pal.muted,Mono,Right);
        if(hitRow){
            hint(row,label+fmt(tr("   ·   %d отсчётов   ·   Открыть цепочку","   ·   %d samples   ·   Open device rack"),e.amount.latency));
            pointer();
            if(pressed){auto id=e.bus->id,slot=e.device?e.id:0;close();focusBus(id,true);if(slot)focusFx(slot);return;}
        }
        auto actions=row.end(76).pad(0,2);
        if(!p.effects&&e.track&&!recording()&&(frozen||e.track->end()>0)){
            if(icon(actions.left(30),ic::Snowflake,frozen?tr("Разморозить","Unfreeze"):tr("Заморозить дорожку","Freeze track"),frozen)){
                Id id=e.id;close();defer([this,id]{toggleFreeze(id);});return;
            }
        }
        if(icon(actions.end(32),ic::ArrowUpRight,tr("Цепочка обработки","Open device rack"))){
            auto id=e.bus->id,slot=e.device?e.id:0;close();focusBus(id,true);if(slot)focusFx(slot);return;
        }
    }
    bool running=transport.playing();
    if(!recording()&&(button(foot.left(116),running?ic::Pause:ic::Play,running?tr("Пауза","Pause"):tr("Слушать","Play"),Active,"Space")
         ||(live&&ImGui::IsKeyPressed(ImGuiKey_Space,false)))){
        if(running)pause();else play();
    }
    auto status=fmt("%.1f kHz   ·   %d smp   ·   %.2f ms",doc.rate*.001,prefs.audio.block,prefs.audio.block*1000./doc.rate);
    if(p.truncated)status=tr("Показаны первые 768 измерений","Showing the first 768 measurements");
    text(foot.sub(131,0,foot.w-443,34),status,12.6f,p.truncated?pal.gold:pal.muted,Mono);
    if(button(foot.end(294).left(128),ic::Leaf,tr("Экономия","Low power"),prefs.eco?Active:Fill))prefs.eco=!prefs.eco;
    if(button(foot.end(159),ic::Settings2,tr("Аудиобуфер","Audio buffer"),recording()?Disabled:Fill)){
        close();settingsPage=1;show(Window::Settings);
    }
}
}

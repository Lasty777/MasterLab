#include "studio.hpp"
namespace ml::ui {
void Studio::riderPanel(R r){
    auto& d=rider;auto& o=d.options;
    auto* channel=doc.bus(d.channel);
    if(!channel){close();return;}
    auto menu=[&](R rect,bool guide){
        Choices rows;
        auto append=[&](Bus& b,bool group,C tint){
            if(guide&&(b.id==d.channel||doc.memberOf(b.id,d.channel)||doc.memberOf(d.channel,b.id)))return;
            rows.emplace_back(b.name,[this,id=b.id,guide]{
                auto& d=rider;
                if(guide)riderSource(d.channel,id,d.scope);
                else riderSource(id,d.guide,d.scope);
            },group?ic::FolderTree:ic::AudioLines,b.mute?"M":"",b.id==(guide?d.guide:d.channel),false,tint);
        };
        for(auto& t:doc.tracks)append(t,false,colors[t.color%8]);
        if(!doc.groups.empty())rows.emplace_back();
        for(auto& b:doc.groups)append(b,true,pal.gold);
        if(!rows.empty())pop(std::move(rows),rect,240);
    };
    R top=r.top(34),sidebar=r.sub(r.w-260,49,260,r.h-112);
    auto target=top.left((r.w-226)*.39f);
    if(select(target,channel->name,tr("Канал для выравнивания","Channel to adjust"),pal.mint))menu(target,false);
    R kind={target.right()+10,top.y,(r.w-226)*.32f,34};
    vector<string> names={tr("Вокал","Vocals"),tr("Речь и подкасты","Dialogue and podcasts"),tr("Инструмент","Instrument"),
        tr("Длинные фразы","Long phrases"),tr("Вокал под музыку","Vocal over backing"),tr("Музыка под речь","Music under speech")};
    if(select(kind,names[d.preset],tr("Выбрать начальные настройки","Choose starting settings"))){
        options(kind,names,d.preset,[this](int i){
            rider.preset=i;rider.options.preset(i);riderRebuild();
        });
    }
    R range={kind.right()+10,top.y,top.right()-kind.right()-212,34};
    const char* spans[]={tr("Весь проект","Full project"),tr("Выделение","Selection"),tr("Петля","Loop region")};
    if(select(range,spans[d.scope],tr("Участок аранжировки для анализа","Arrangement region for analysis"))){
        Choices rows;
        for(int i=0;i<3;++i)rows.emplace_back(spans[i],[this,i]{riderSource(rider.channel,rider.guide,i);},
            i==0?ic::AudioLines:i==1?ic::Scan:ic::Repeat,"",i==d.scope,i==1?!edit.range():i==2?doc.loopEnd-doc.loopStart<.10:false);
        pop(std::move(rows),range);
    }
    auto analyze=top.end(192);
    bool guide=o.mode!=ride::Mode::Balance,duck=o.mode==ride::Mode::Duck;
    bool ok=d.end-d.start>=.1&&(!guide||d.guide);
    if(button(analyze,ic::AudioLines,d.scan?tr("Измерить заново","Analyze again"):tr("Измерить","Analyze"),ok?d.scan?Fill:Primary:Disabled,
        tr("Учитывает эффекты, панораму, основной фейдер и его автоматизацию","Includes devices, pan, volume and fader automation"),14)){
        riderAnalyze();return;
    }
    box(sidebar,pal.head,7);
    auto controls=sidebar.pad(14,12);
    auto lineAt=[&](float start,float height){return controls.sub(0,start,controls.w,height);};
    text(lineAt(0,20),tr("РЕЖИМ","MODE"),11.5f,pal.muted,Strong);
    const char* modes[]={tr("Ровнее","Level"),tr("За фоном","Follow"),tr("Даккинг","Duck")};
    const char* hints[]={tr("Выравнивать только этот канал","Level this channel by itself"),
        tr("Учитывать громкость другого канала","Adapt to a separate backing track"),
        tr("Приглушать канал, пока звучит голос","Lower this channel while the voice is present")};
    for(int k=0;k<3;++k){
        float w=(controls.w-8)/3;
        if(button(controls.sub(k*(w+4),25,w,31),nullptr,modes[k],int(o.mode)==k?Active:Subtle,hints[k],12.2f)){
            o.mode=ride::Mode(k);riderRebuild();return;
        }
    }
    if(guide){
        text(lineAt(66,20),duck?tr("Дорожка голоса","Voice source"):tr("Аккомпанемент","Backing channel"),12.6f,pal.muted,Strong);
        auto pick=lineAt(89,31);
        auto* b=doc.bus(d.guide);
        if(select(pick,d.guide&&b?b->name:tr("Добавьте канал","Add another channel"),{},pal.gold))menu(pick,true);
    }else{
        paragraph(lineAt(68,56),tr("Тихие фразы станут громче, громкие — мягче. Паузы определяются порогом.",
            "Lift quiet phrases and soften loud ones. The threshold separates speech from pauses."),13,pal.text);
    }
    auto setting=[&](float y,const char* name,float& v,float min,float max,float def,C col,Unit unit,const char* info,float step=.1f){
        auto row=lineAt(y,28);
        text(row.left(106),name,12.5f,pal.text,Strong);
        auto p=valueParam(name,min,max,def,step,unit);
        fader(row.sub(105,0,row.w-189,28),v,p,col,false,false);
        if(step<.1f){
            auto number=row.end(73);
            modify(number,v,p,false);
            box(number,hot(number)?pal.hot:pal.graph,4);
            text(number,fmt("%.2f dB",v),12.8f,col,Mono,Center);
        }else field(row.end(73),v,p,false,info,col);
        hint(row,info);
    };
    box(lineAt(128,1),pal.border);
    if(!duck){
        R row=lineAt(138,29);
        if(button(row.left(119),nullptr,tr("Автоцель","Auto target"),o.automatic?Active:Fill,
                tr("Медианный уровень активных фраз по K-взвешенному сигналу","Median active K-weighted level"),12.8f,o.automatic?pal.mint:pal.text))
            o.automatic=!o.automatic;
        if(o.automatic)text(row.end(111),d.draft&&!d.draft->silent?fmt("%.1f dB",d.draft->target):"—",13.5f,pal.mint,Mono,Right);
        else field(row.end(102),o.target,valueParam(tr("Цель","Target"),-48,-6,-22,.1f,Unit::dB),false,{},pal.mint);
        setting(177,tr("Запас пика","Peak margin"),o.headroom,-12,0,-2,pal.blue,Unit::dB,
            tr("Ограничивает подъём по пикам сэмплов. Окончательный потолок задаёт лимитер.","Restricts boost using sample peaks. Set the final ceiling on a limiter."));
        setting(214,tr("Защита вдохов","Breath guard"),o.protect,0,100,70,pal.blue,Unit::Percent,
            tr("Меньше подъёма на высокочастотных и очень тихих фрагментах","Reduce boosts on bright or very soft intervals"));
    }else{
        paragraph(lineAt(142,96),tr("Регулятор «Снижение» задаёт глубину приглушения. Порог относится к дорожке голоса. Удержание не даёт музыке возвращаться в коротких паузах.",
            "Cut sets the ducking depth. Threshold applies to the voice. Hold keeps the level down across short pauses."),13.3f,pal.text);
    }
    setting(251,tr("Точность","Tolerance"),o.precision,.02f,1,.1f,pal.accent,Unit::dB,
        tr("Меньшее значение оставляет больше точек автоматизации","Lower tolerance retains more automation points"),.01f);
    if(o.mode==ride::Mode::Follow)setting(288,tr("Влияние","Influence"),o.guide,0,100,55,pal.gold,Unit::Percent,
        tr("Сила реакции на аккомпанемент","How strongly to follow the backing"));
    auto stats=controls.foot(std::min(104.f,controls.h-322));
    box(stats,pal.graph,5);
    if(d.draft&&d.draft->ready()){
        auto& m=*d.draft;
        text(stats.top(stats.h*.5f),fmt("%+.1f  …  %+.1f dB",m.cut,m.boost),14,pal.mint,Mono,Center);
        text(stats.foot(stats.h*.5f),fmt(tr("%.1f с  ·  точек %d","%.1f s  ·  %d points"),m.activeSeconds,int(m.correction.points.size())),12.5f,pal.muted,Mono,Center);
    }else text(stats,tr("Пока нет коррекции","No correction yet"),13,pal.muted,Strong,Center);
    R work=r.sub(0,49,r.w-275,r.h-112);
    R dials=work.foot(104);
    box(dials,pal.head,7);
    dials=dials.pad(5,6);
    int count=duck?5:6;
    float width=dials.w/count;
    int index=0;
    auto dial=[&](float& v,const char* title,float min,float max,float def,C color,Unit unit,bool log=false){
        auto area=dials.sub(width*index,0,width,dials.h);++index;
        knob(area,v,valueParam(title,min,max,def,max>=100?1.f:.1f,unit,log),color,false);
    };
    dial(o.amount,tr("Глубина","Amount"),0,100,78,pal.mint,Unit::Percent);
    if(!duck)dial(o.up,tr("Подъём","Boost"),0,24,7,pal.accent,Unit::dB);
    dial(o.down,tr("Снижение","Cut"),0,24,10,pal.gold,Unit::dB);
    dial(o.speed,tr("Плавность","Smoothing"),40,4000,340,pal.blue,Unit::Ms,true);
    dial(o.hold,tr("Удержание","Hold"),0,2000,180,pal.blue,Unit::Ms);
    dial(o.floor,tr("Порог","Threshold"),-84,-18,-52,pal.gold,Unit::dB);
    riderRebuild();
    riderGraph(work.top(work.h-114));
    auto foot=r.foot(38);
    box(foot.shift(0,-12).top(1),pal.line);
    bool ready=d.scan&&d.draft&&d.draft->ready();
    auto play=foot.left(108);
    if(button(play,cuePlay?ic::Pause:ic::Play,cuePlay?tr("Пауза","Pause"):tr("Старт","Play"),!ready?Disabled:cuePlay?Active:Fill,
       tr("Слушать участок по кругу · Пробел","Loop the region · Space"))||
       (ready&&live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Space,false))){
        if(cuePlay){d.head=transport.position();stopCue();}
        else riderPlay();
    }
    for(int i=0;i<2;++i){
        auto area=foot.sub(120+92*i,0,88,38);
        if(button(area,nullptr,i?tr("B  После","B  After"):tr("A  До","A  Before"),
            !ready?Disabled:d.after==bool(i)?Active:Fill,{},13,i?pal.mint:pal.blue)){
            d.after=i;if(cuePlay)riderPlay();
        }
    }
    if(button(foot.sub(312,0,92,38),ic::Headphones,tr("Соло","Solo"),!ready?Disabled:d.solo?Active:Fill,
        tr("Слушать только выбранный канал с возвратами","Solo the selected channel and its returns"),13,d.solo?pal.gold:pal.text)){
        d.solo=!d.solo;if(cuePlay)riderPlay();
    }
    auto* old=channel->lane(Target::Trim);
    string note;
    if(!ok)note=d.end-d.start<.1?tr("Нужен участок от 100 мс","Choose at least 100 ms"):tr("Укажите другой канал","Choose a guide");
    else if(d.draft&&d.draft->noGuide)note=tr("Второй канал тише порога","Guide below threshold");
    else if(d.draft&&d.draft->silent)note=tr("Сигнал ниже порога","Channel below threshold");
    else if(old&&!old->points.empty())note=old->enabled?tr("Заменит коррекцию в диапазоне","Replaces trim in this range"):
        tr("Заменит выключенную кривую целиком","Replaces the entire disabled trim lane");
    else note=tr("Основной фейдер сохранится","Main fader is preserved");
    text(foot.sub(415,0,foot.w-655,38),note,12.7f,old||!ok||(d.draft&&!ready)?pal.gold:pal.muted,Strong,Center);
    if(button(foot.end(224),ic::Spline,tr("Записать кривую","Write automation"),ready&&!d.dirty?Primary:Disabled,
              tr("Создать кривую «Коррекция уровня» · Ctrl + Z для отмены","Write gain trim · Ctrl + Z to undo"),14))riderCommit();
}
}

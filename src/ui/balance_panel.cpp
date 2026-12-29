#include "studio.hpp"
namespace ml::ui {
void Studio::balancePanel(R r){
    auto& d=balancing;
    if(!d.study||d.study->channels.empty()){close();return;}
    auto& scan=*d.study;
    bool stale=d.serial!=revision;
    if(stale)stopCue();
    auto top=r.top(36);
    auto pick=top.left(161);
    const char* spans[]={tr("Весь проект","Full project"),tr("Выделение","Selection"),tr("Петля","Loop region")};
    if(select(pick,spans[d.scope],tr("Область замера. Изменение Trim действует на канал целиком.",
        "Analysis region. Trim affects the entire channel."))){
        Choices rows;
        for(int i=0;i<3;++i)rows.emplace_back(spans[i],[this,i]{balancing.scope=i;balanceMeasure();},
            i==0?ic::AudioLines:i==1?ic::Scan:ic::Repeat,"",i==d.scope,
            i==1?(!edit.range()||std::min(edit.b,doc.duration())-edit.a<.01):i==2?std::min(doc.loopEnd,doc.duration())-doc.loopStart<.01:false);
        pop(std::move(rows),pick);
    }
    if(button(top.sub(169,0,38,36),ic::RefreshCw,{},stale?Primary:Fill,tr("Повторить измерение","Analyze again"))){balanceMeasure();return;}
    auto csv=top.end(87);
    if(button(csv,ic::FileSpreadsheet,"CSV",Fill,tr("Сохранить измерения и поправки в таблицу","Export measurements and adjustments"))){balanceCsv();return;}
    bool changes=!stale&&d.plan.count;
    auto verify=top.sub(top.w-256,0,159,36);
    if(button(verify,ic::AudioLines,tr("Проверить B","Measure B"),changes?Fill:Disabled,
        tr("Просчитать весь мастер с новыми уровнями и эффектами","Render the adjusted mix including its full master chain"),13,pal.mint)){
        balanceMeasure(true);return;
    }
    auto stats=top.sub(222,0,top.w-492,36);
    box(stats,pal.graph,6);
    auto reading=[&](R area,const Report* report,bool after){
        C color=after?pal.mint:pal.blue;
        box(area.left(26).pad(1,5),alpha(color,30),4);
        text(area.left(26),after?"B":"A",13.5f,color,Bold,Center);
        auto slot=area.end(area.w-29);
        if(!report){
            text(slot,tr("После проверки","After measurement"),12.6f,pal.muted,Regular,Center);return;
        }
        auto lufs=slot.left(slot.w*.52f);
        auto peak=slot.end(slot.w*.48f);
        text(lufs,level(report->integrated)+" LUFS",12.9f,pal.ink,Mono,Center);
        text(peak,level(report->truePeak)+" dBTP",12.9f,report->truePeak>0?pal.red:color,Mono,Center);
    };
    float half=stats.w*.5f;
    reading(stats.left(half).pad(7,0),&scan.master.wet,false);
    reading(stats.end(half).pad(7,0),d.verified?&*d.verified:nullptr,true);
    box(stats.sub(half,8,1,20),pal.line);
    hint(stats,tr("Громкость и истинный пик всего мастера на участке замера","Full master loudness and true peak across the region"));
    auto main=r.sub(0,49,r.w-282,r.h-104);
    float h=std::min(203.f,main.h*.402f);
    balanceTable(main.top(main.h-h-12));
    balanceDetail(main.foot(h));
    balanceSettings(r.end(268).sub(0,49,268,main.h));
    balancePlan();
    auto foot=r.foot(37);
    changes=!stale&&d.plan.count;
    box(foot.shift(0,-10).top(1),pal.line);
    if(button(foot.left(108),cuePlay?ic::Pause:ic::Play,cuePlay?tr("Пауза","Pause"):tr("Старт","Play"),
       stale?Disabled:cuePlay?Active:Fill,tr("Слушать участок по кругу · Пробел","Loop the region · Space"))||
       (!stale&&live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Space,false))){
        if(cuePlay){d.head=transport.position();stopCue();}
        else balancePlay();
    }
    for(int i=0;i<2;++i){
        auto area=foot.sub(118+92*i,0,88,37);
        if(button(area,nullptr,i?tr("B  После","B  After"):tr("A  До","A  Before"),
            stale?Disabled:d.after==bool(i)?Active:Fill,{},13,i?pal.mint:pal.blue)){
            d.after=i;if(cuePlay)balancePlay();
        }
    }
    const auto& channel=scan.channels.at(d.selected);
    bool solo=channel.audible&&channel.role!=ChannelRole::Return;
    if(button(foot.sub(310,0,92,37),ic::Headphones,tr("Соло","Solo"),!solo||stale?Disabled:d.solo?Active:Fill,
        tr("Слушать выбранный канал с возвратами","Solo the selected channel and its returns"),13,d.solo?pal.gold:pal.text)){
        d.solo=!d.solo;if(cuePlay)balancePlay();
    }
    bool canMatch=d.verified&&d.verified->valid()&&scan.master.wet.valid()&&!d.solo;
    if(button(foot.sub(410,0,94,37),nullptr,"= LUFS",!canMatch||stale?Disabled:d.match?Active:Fill,
       tr("После проверки B выравнивает громкость A и B только в наушниках или мониторах",
       "Once B is measured, match A and B loudness for monitoring only"),13)){
        d.match=!d.match;if(cuePlay)balancePlay();
    }
    string tip=stale?tr("Микс изменён. Повторите замер","Mix changed. Analyze again"):
        d.verified&&d.verified->truePeak>0?tr("Пик мастера выше 0 dBTP","Master exceeds 0 dBTP"):
        changes?tr("Trim на всём канале · Фейдеры сохранятся","Whole-channel trim · Faders preserved"):
        tr("Нет поправок","No adjustments");
    text(foot.sub(511,0,foot.w-738,37),tip,12.5f,stale||(d.verified&&d.verified->truePeak>0)?pal.gold:pal.muted,Strong,Center);
    if(button(foot.end(217),ic::Check,fmt(tr("Применить  ·  %d","Apply  ·  %d"),d.plan.count),changes?Primary:Disabled,
        tr("Применить все поправки. Отменить можно одним Ctrl + Z.","Apply adjustments. Undo them together with Ctrl + Z."),14))balanceCommit();
}
void Studio::balanceSettings(R panel){
    auto& d=balancing;auto& c=d.config;
    box(panel,pal.head,7);
    auto r=panel.pad(13,11);
    auto at=[&](float y,float h=29){return r.sub(0,y,r.w,h);};
    text(at(0,20).left(200),tr("КОРРЕКЦИЯ УРОВНЕЙ","LEVEL ADJUSTMENT"),11.6f,pal.muted,Strong);
    if(icon(at(-3,24).end(24),ic::RotateCcw,tr("Сбросить все настройки","Reset all settings")))c={};
    const char* modes[]={tr("Баланс","Relative"),"LUFS","Peak"};
    const char* hints[]={tr("Баланс относительно медианы или выбранного канала","Match the median or a focus channel"),
        tr("Задать громкость каждого канала","Set a target loudness for each channel"),
        tr("Задать истинный пик каждого канала","Set a target true peak for each channel")};
    for(int i=0;i<3;++i){
        float w=(r.w-8)/3;
        if(button(at(27,31).sub(i*(w+4),0,w,31),nullptr,modes[i],int(c.mode)==i?Active:Subtle,hints[i],13.1f))c.mode=BalanceMode(i);
    }
    auto scope=at(68,31);
    vector<string> scopes={tr("Все дорожки","Individual tracks"),tr("На входе мастера","Direct to master")};
    if(select(scope,scopes[int(c.scope)],tr("Изменить дорожки или только каналы, идущие прямо на мастер. Возвраты не меняются.",
       "Adjust tracks or only channels routed directly to the master. Returns are preserved.")))
        options(scope,scopes,int(c.scope),[this](int i){balancing.config.scope=BalanceScope(i);});
    auto setting=[&](float y,const char* name,float& v,float min,float max,float def,C col,const char* help,bool percent=false){
        auto row=at(y,28);
        auto unit=&v==&c.target?Unit::LUFS:&v==&c.headroom?Unit::TruePeak:percent?Unit::Percent:Unit::dB;
        auto p=valueParam(name,min,max,def,percent?1.f:.1f,unit);
        text(row.left(95),name,12.8f,pal.text,Strong);
        fader(row.sub(98,0,row.w-184,28),v,p,col,false,false);
        field(row.end(79),v,p,false,help,col);
        hint(row,help);
    };
    bool relative=c.mode==BalanceMode::Relative,peak=c.mode==BalanceMode::Peak;
    if(relative){
        auto pick=at(108,31);
        auto* focus=d.study->find(c.focus);
        auto label=tr("Медиана каналов","Channel median");
        if(select(pick,focus?focus->name:label,tr("Ориентир остаётся с исходной громкостью","The focus channel keeps its original level"),pal.gold)){
            Choices rows;
            rows.emplace_back(label,[this]{balancing.config.focus=0;},ic::SlidersVertical,"",!focus);
            rows.emplace_back();
            for(auto& m:d.study->channels)if(m.role!=ChannelRole::Return){
                rows.emplace_back(m.name,[this,id=m.id]{balancing.config.focus=id;},
                    m.role==ChannelRole::Group?ic::FolderTree:ic::AudioLines,level(m.sound.integrated),c.focus==m.id,
                    !m.audible||!m.sound.valid()||m.sound.samplePeak<c.floor,colors[m.color%8]);
            }
            pop(std::move(rows),pick,260);
        }
        if(focus)setting(147,tr("Отступ","Offset"),c.gap,-12,18,3,pal.gold,
          tr("На сколько дБ остальные каналы должны быть тише ориентира","How far below the focus to place the other channels"));
        else paragraph(at(147,34),tr("Предложение учитывает громкость активных дорожек.",
            "The suggestion follows the loudness of the included channels."),12.4f,pal.muted);
    }else{
        if(!peak)setting(108,tr("Громкость","Loudness"),c.target,-48,-8,-22,pal.gold,
            tr("Целевая интегральная громкость канала","Target integrated loudness per channel"));
        paragraph(at(peak?109:143,peak?66:39),peak?
            tr("Задайте пик каждого канала. Лимит изменения и сила коррекции могут оставить часть разницы.",
               "Set the true peak per channel. Amount and range may leave a residual difference."):
            tr("Пики и предел изменения могут ограничить подъём.","Peak margin and range may limit boosts."),12.4f,pal.muted);
    }
    box(at(184,1),pal.border);
    float dy=std::min(44.f,(r.h-256)/3);
    setting(195,tr("Сила","Amount"),c.strength,0,100,55,pal.mint,
        tr("Доля автоматической поправки","Fraction of the suggested correction"),true);
    setting(195+dy,tr("Предел","Max change"),c.limit,0,18,6,pal.accent,
        tr("Максимальное изменение Trim с учётом ручной поправки","Maximum change in trim including the manual offset"));
    setting(195+dy*2,tr("Пик канала","True peak"),c.headroom,-24,0,-3,pal.blue,
        tr("Ориентир для пика каждого канала. Проверьте сумму на мастере.","Per-channel true peak goal. Measure the sum on the master."));
    setting(195+dy*3,tr("Порог","Threshold"),c.floor,-70,-30,-55,pal.blue,
        tr("Пропустить каналы с пиком сэмплов ниже порога","Ignore channels whose sample peak is below this level"));
    auto summary=r.foot(r.h-231-3*dy);
    box(summary,pal.graph,5);
    auto count=std::count_if(d.plan.moves.begin(),d.plan.moves.end(),[](auto& m){return m.capped;});
    int rows=summary.h>=98?3:summary.h>=64?2:1;
    auto item=[&](int i,const char* label,const string& value,C col){
        auto row=summary.pad(11,4).sub(0,i*(summary.h-8)/rows,summary.w-22,(summary.h-8)/rows);
        text(row.left(row.w-96),label,12.7f,pal.muted,Strong);
        text(row.end(95),value,13.2f,col,Mono,Right);
        if(i)box(row.top(1),pal.line);
    };
    item(0,tr("Цель","Target"),fmt(peak?"%.1f dBTP":"%.1f LUFS",d.plan.target),pal.mint);
    if(rows>=2)item(1,tr("Макс. пик","Highest peak"),level(d.plan.maxPeak)+" dBTP",d.plan.maxPeak>0?pal.red:pal.blue);
    if(rows>=3)item(2,tr("Ограничено","Limited"),std::to_string(count),count?pal.gold:pal.muted);
    hint(summary,tr("Самый высокий ожидаемый пик в выбранной группе каналов. Золотая точка у поправки означает ограничение.",
        "Highest projected peak among the target channels. An amber dot marks a limited adjustment."));
}
}

#include "studio.hpp"

namespace ml::ui {
void Studio::assistantMonitor(R area,bool ready){
    auto& v=assistant;
    auto& a=*v.study;
    auto& b=*v.result;
    if(!ready&&cuePlay)stopCue();
    if(cuePlay)v.head=transport.position();
    const double duration=a.before->duration();
    auto g=area.top(area.h-42);
    box(g,pal.graph,5);
    g=g.pad(10,4);
    auto field=g.sub(24,0,g.w-34,g.h);
    int w=std::max(1,int(field.w));
    if(int(v.wave.size())!=w){
        v.wave.resize(w);
        auto peak=[&](const Source& s,int i){
            auto p=s.overview(i*s.count/w,(i+1)*s.count/w);
            return std::max(p.hi,-p.lo);
        };
        for(int i=0;i<w;++i)v.wave[i]={peak(*a.before,i),peak(*b.after,i)};
    }
    auto x=[&](double t){return field.x+field.w*float(t/duration);};
    auto sec=[&]{return field.nx(mouse.x)*duration;};
    constexpr Id loopDrag=88010;
    if(hit(field)){
        startDrag(loopDrag,0);
        v.anchor=sec();
    }
    bool moving=active(loopDrag)&&std::abs(mouse.x-drag.from.x)>=3&&std::abs(sec()-v.anchor)>=.1;
    double from=moving?std::min(v.anchor,sec()):v.from;
    double to=moving?std::max(v.anchor,sec()):v.to;
    if(released&&active(loopDrag)){
        if(moving){v.from=from;v.to=to;v.head=from;v.autoLoop=false;}
        else{
            v.head=std::min(sec(),std::max(0.,duration-.01));
            if(v.head<v.from||v.head>=v.to){v.from=0;v.to=duration;v.autoLoop=false;}
        }
        if(cuePlay){assistantPlay();transport.seek(v.head);}
    }
    if(hot(field)){
        pointer(ImGuiMouseCursor_ResizeEW);
        hint(field,timecode(sec())+tr(" · Щелчок — перейти, протянуть — зациклить фрагмент"," · Click to seek or drag to loop a section"));
    }
    auto scale=.48f*g.h/std::max({.05f,a.before->peak,b.after->peak});
    box({x(from),g.y,x(to)-x(from),g.h},alpha(pal.mint,20),2);
    for(int k=0;k<2;++k){
        C color=k?pal.mint:pal.accent;
        float center=g.y+g.h*(k?.75f:.25f);
        text({g.x,center-10,23,20},k?"B":"A",13,color,Bold);
        line(field.x,center,field.right(),center,alpha(color,58));
        for(int i=0;i<w;++i){
            float j=field.x+i;
            float size=clamp(v.wave[i][k]*scale,.7f,field.h*.475f);
            box({j,center-size*.5f,1,size},alpha(color,j<x(from)||j>x(to)?99:222));
        }
    }
    line(x(from),g.y,x(from),g.bottom(),pal.mint);
    line(x(to),g.y,x(to),g.bottom(),pal.mint);
    line(x(v.head),g.y,x(v.head),g.bottom(),pal.ink,1.5f);
    if(hot(field))line(mouse.x,g.y,mouse.x,g.bottom(),alpha(pal.ink,133));
    auto r=area.foot(32);
    if(button(r.left(42),cuePlay?ic::Pause:ic::Play,{},ready?Primary:Disabled,tr("Прослушать · Пробел","Audition · Space"),16)||
       (ready&&live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Space,false))){
        if(cuePlay)stopCue();else assistantPlay();
    }
    text(r.sub(51,0,89,32),timecode(v.head),12.8f,pal.text,Mono,Center);
    auto mode=[&](int i,R box,const char* label,const char* help){
        const auto key=i==0?ImGuiKey_A:i==1?ImGuiKey_B:ImGuiKey_D;
        auto shortcut=string(help)+(i==0?" · A":i==1?" · B":" · D");
        if(button(box,nullptr,label,v.mode==i?Active:Fill,shortcut,12.5f,v.mode!=i?pal.text:i==0?pal.accent:i==1?pal.mint:pal.gold)||
           (live&&!nextFocus&&!ctrl&&ImGui::IsKeyPressed(key,false))){
            v.mode=i;if(cuePlay)assistantPlay();
        }
    };
    mode(0,r.sub(148,0,112,32),tr("A  Исходник","A  Original"),tr("Текущая цепочка мастера","Current master rack"));
    mode(1,r.sub(264,0,107,32),tr("B  Мастер","B  Master"),tr("Вариант ассистента","Proposed master"));
    mode(2,r.sub(375,0,98,32),tr("Разница","Difference"),tr("Разность сигналов A и B","Difference between A and B"));
    if(toggle(r.sub(491,0,185,32),tr("Равная громкость","Level match"),v.match,
        tr("Выровнять LUFS при сравнении. Громкость файла не меняется.","Match LUFS during comparison only."))&&cuePlay)assistantPlay();
    auto switchLoop=[&](R btn,bool selected,const char* title,double start,double end,bool automatic){
        if(button(btn,ic::Repeat,title,selected?Active:Fill,timecode(start)+" – "+timecode(end),12.3f)){
            v.from=start;v.to=end;v.autoLoop=automatic;v.head=start;
            if(cuePlay){assistantPlay();transport.seek(start);}
        }
    };
    double peak=clamp(a.loudest-7.,0.,std::max(0.,duration-12.));
    switchLoop(r.end(278).left(163),v.autoLoop,tr("Громкий участок","Loud section"),peak,std::min(duration,peak+12),true);
    switchLoop(r.end(108),!v.autoLoop&&v.from==0&&v.to==duration,tr("Весь микс","Full mix"),0,duration,false);
}
void Studio::assistantPanel(R b){
    auto& v=assistant;
    if(!v.study||!v.result){close();return;}
    auto& d=*v.study;
    auto& y=*v.result;
    auto& x=v.config;
    auto top=b.top(34);
    auto profile=top.left(218);
    if(select(profile,masterStyleName(x.style).get(),tr("Профиль обработки. Для подбора по образцу измерьте референс в F5.","Processing profile. Analyze a reference in F5 for reference matching."),pal.mint)){
        Choices rows;
        for(int i=0;i<int(MasterStyle::Count);++i){
            auto style=MasterStyle(i);
            bool off=(style==MasterStyle::Reference&&!d.reference)||(style==MasterStyle::Combined&&!d.combined);
            rows.emplace_back(masterStyleName(style),[this,style]{assistant.config.preset(style);},nullptr,off?"F5":"",style==x.style,off);
        }
        pop(std::move(rows),profile,244);
    }
    auto setting=[&](R g,float& num,Param p,const char* desc){
        text(g.left(g.w-123),p.title.get(),13,pal.muted,Strong,Right);
        field(g.end(112),num,p,false,desc,pal.ink);
    };
    setting(top.sub(235,0,191,34),x.target,valueParam(tr("Цель","Target"),-36,-5,-14,.1f,Unit::LUFS),
            tr("Целевая громкость всего трека","Integrated loudness target"));
    setting(top.sub(443,0,224,34),x.ceiling,valueParam(tr("Потолок","Ceiling"),-12,0,-1,.1f,Unit::TruePeak),
            tr("Максимальный истинный пик","True peak ceiling"));
    setting(top.end(267),x.budget,valueParam(tr("Предел сжатия","GR budget"),0,12,4,.1f,Unit::dB),
            tr("Ограничивает усиление перед лимитером по пикам микса","Limits drive into the limiter based on the measured peaks"));
    auto body=b.sub(0,47,b.w,262);
    auto controls=body.left(218);
    box(controls,pal.graph,6);controls=controls.pad(14,10);
    auto dial=[&](int i,float& num,Param p,const char* tip){
        auto row=controls.sub(0,52*i,controls.w,49);
        text(row.top(24).left(row.w-64),p.title.get(),12.8f,pal.text,Strong);
        field(row.top(24).end(63),num,p,false,tip,pal.mint);
        fader(row.foot(24),num,p,pal.mint,false,false);hint(row.foot(24),tip);
    };
    dial(0,x.tone,valueParam(tr("Баланс частот","Tone"),0,100,45,1,Unit::Percent),
         tr("Сила коррекции эквалайзером по 20 полосам","Strength of 20-band equalization"));
    dial(1,x.compression,valueParam(tr("Компрессия","Compression"),0,100,35,1,Unit::Percent),
         tr("Плотность динамической обработки","Strength of dynamics processing"));
    dial(2,x.center,valueParam(tr("Бас в центре","Center bass"),0,100,45,1,Unit::Percent),
         tr("Сужает стереобазу на низких частотах с учётом их корреляции","Narrow stereo bass based on low-end correlation"));
    dial(3,x.width,valueParam(tr("Стереобаза","Stereo width"),70,130,100,1,Unit::Percent),
         tr("Ширина стереосигнала","Stereo image width"));
    toggle(controls.foot(27),tr("Удалять DC","Remove DC"),x.cleanDC,tr("Фильтр при обнаружении постоянного смещения","Filter when a DC offset is detected"));
    assistantChart(body.sub(230,0,body.w-471,body.h));
    assistantNumbers(body.end(229));
    bool ready=x==y.options&&v.serial==revision;
    auto foot=b.foot(37);
    assistantMonitor(b.sub(0,322,b.w,foot.y-b.y-341),ready);
    box({b.x,foot.y-10,b.w,1},pal.line);
    string status;
    C tint=pal.muted;
    if(!ready){
        status=tr("Настройки изменились. На графике предыдущий расчёт.","Settings changed. Charts show the previous result.");tint=pal.gold;
    }else if(y.over){
        status=tr("Выше потолка. Проверьте автоматизацию мастер-канала.","Above ceiling. Check master automation.");tint=pal.red;
    }else if(y.limited){
        status=fmt(tr("Получилось %.1f LUFS при цели %.1f. Проверьте сжатие.","Achieved %.1f LUFS for a %.1f target. Check gain reduction."),y.report.wet.integrated,x.target);tint=pal.gold;
    }else status=d.refresh?tr("Предыдущий вариант ассистента будет обновлён.","The previous assistant rack will be updated."):
        d.reuseLimiter?tr("Ваши эффекты сохранятся. Финальный лимитер обновится.","Existing effects stay in place. The final limiter will be updated."):
        tr("Обработка добавится в конец мастер-цепи.","Processing will be added to the end of the master rack.");
    glyph(foot.left(23),tint==pal.muted?ic::CircleCheck:ic::TriangleAlert,tint==pal.muted?pal.mint:tint,16);
    text(foot.sub(33,0,foot.w-414,foot.h),status,12.8f,tint,Strong);
    if(button(foot.end(370).left(155),ic::RefreshCw,tr("Пересчитать","Recalculate"),ready?Fill:Bright,"Enter")||
       (live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Enter,false))){
        calculateMaster(false);return;
    }
    if(button(foot.end(204),ic::Check,tr("Применить к мастеру","Apply to master"),ready&&!y.over?Primary:Disabled,
        tr("Обновить мастер-цепь · Отмена одним Ctrl + Z","Update master rack · Undo with Ctrl + Z")))assistantApply();
}
}

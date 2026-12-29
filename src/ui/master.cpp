#include "studio.hpp"
namespace ml::ui {
void Studio::meter(R r,float db,float hold,bool ticks){
    auto y=[&](float v){return r.y+r.h*(1-std::pow(clamp((v+60)/63.f,0.f,1.f),1.75f));};
    box(r,pal.graph,3);
    float h=std::max(3.f,std::round(r.h/75));
    for(float a=r.bottom()-h;a>=r.y-1;a-=h){
        C c=a<y(-.1f)?pal.red:a<y(-6.f)?pal.gold:blend(rgb(0x33aab1),pal.mint,(r.bottom()-a)/r.h);
        bool active=a+h>y(db)&&db>-60;
        box({r.x+1,a,r.w-2,h-.8f},active?c:alpha(c,25),.8f);
    }
    if(hold>-60)box({r.x,y(hold),r.w,2},hold>0?pal.red:pal.ink,1);
    if(ticks)for(float v:{0,-3,-6,-9,-12,-18,-24,-36,-48,-60}){
        if(r.h<195&&(v==-3||v==-9||v==-48))continue;
        float pos=y(v);
        line(r.x-5,pos,r.x-2,pos,pal.faint);
        text({r.x-32,pos-7,24,14},fmt("%.0f",v),11,pal.muted,Mono,Right);
    }
}
void Studio::scope(R r,bool device){
    box(r,pal.graph,6);
    float x=r.cx(),y=r.cy(),a=std::min(r.h,r.w)*.415f;
    circ(x,y,a,pal.line,1);
    circ(x,y,a*.5f,pal.control,1);
    line(x-a,y,x+a,y,pal.line);line(x,y-a,x,y+a,pal.line);
    float d=a*.76f;
    line(x-d,y-d,x+d,y+d,pal.border);
    line(x+d,y-d,x-d,y+d,pal.border);
    text({x-d-18,y-d-10,15,16},"L",11,pal.muted,Mono,Center);
    text({x+d+3,y-d-10,15,16},"R",11,pal.muted,Mono,Center);
    if(device?meters.traceData:meters.hasData){
        int count=prefs.eco?500:1200;
        if(device)count=std::min(count,meters.analyzer.filled());
        auto sample=[&](int i){
            return device?meters.analyzer.recent(count-i-1):meters.right[(meters.cursor+Spectrum::size-count+i)%Spectrum::size];
        };
        float peak=.001f;
        for(int i=0;i<count;++i)peak=std::max(peak,sample(i).peak());
        if(peak>.0015f){
            clip(r.inset(2));
            const float s=a*1.12f/peak;
            V prev{x,y};
            for(int i=0;i<count;++i){
                auto v=sample(i);
                V p{x-v.side()*s,y-v.mid()*s};
                if(i)dl->AddLine(prev,p,alpha(pal.mint,10+int(40*i/count)),1.1f);
                prev=p;
            }
            unclip();
        }
    }
}
void Studio::master(R r){
    panel(r);
    const bool tight=r.h<654;
    auto b=r.pad(12,0);
    float header=compact?36:41;
    auto title=b.top(header);
    glyph(title.left(19),ic::AudioWaveform,pal.mint,18);
    text(title.sub(28,0,title.w-91,title.h),tr("Мастер","Master"),16,pal.ink,Strong);
    if(hit(title.left(title.w-64)))focusBus(0,true);
    if(hot(title.left(title.w-64)))pointer();
    auto listen=title.end(57).left(26).pad(0,6);
    auto mode=prefs.audio.room.profile;
    bool on=prefs.audio.dual()||mode!=ListenProfile::Flat;
    if(icon(listen,ic::Headphones,string(profileName(mode))+tr(" · Мониторинг · Ctrl Shift H"," · Monitoring · Ctrl Shift H"),on,on?pal.gold:pal.muted))listenMenu(listen);
    if(context(listen)){settingsPage=6;show(Window::Settings);}
    if(icon({b.right()-26,title.cy()-13,26,26},ic::RotateCcw,tr("Сбросить измерения","Reset meters"),false,pal.muted))meters.reset(doc.rate);
    box({r.x+1,title.bottom(),r.w-2,1},pal.line);
    float monitorH=tight?119:142,targetH=tight?68:82;
    float free=r.h-header-monitorH-targetH;
    float h=std::round(free*.55f);
    R readout{b.x,b.y+header+10,b.w,h-14};
    R meterArea=readout.end(clamp(readout.w*.175f,31.f,44.f)).pad(0,14);
    float width=meterArea.w*.5f-2;
    auto l=meterArea.left(width),rr=meterArea.end(width);
    l.y+=3;rr.y+=3;l.h-=6;rr.h-=6;
    meter(l,meters.peakL,meters.holdL,true);
    meter(rr,meters.peakR,meters.holdR,false);
    text(l.foot(15).shift(0,16),"L",11,pal.muted,Mono,Center);
    text(rr.foot(15).shift(0,16),"R",11,pal.muted,Mono,Center);
    const auto& m=meters.report;
    auto values=readout.left(readout.w-meterArea.w-35);
    R main=values.top(clamp(values.h*.275f,46.f,88.f));
    text(main.top(18),"LUFS-I",12,pal.muted,Strong);
    text(main.foot(main.h-14),level(m.integrated),clamp(values.w*.34f,29.f,43.f),pal.mint,Mono);
    hint(main,tr("Интегральная громкость с последнего сброса","Integrated loudness since reset"));
    float y=main.bottom()+6;
    float step=(values.bottom()-y)/(tight?4:6);
    auto item=[&](const char* title,const char* desc,float v,C col=0){
        R a{values.x,y,values.w,step};
        text(a.left(a.w*.51f),title,11.8f,pal.muted,Strong);
        text(a.end(a.w*.53f),level(v),tight?14:15,col?col:pal.ink,Mono,Right);
        y+=step;hint(a,desc);
    };
    item("LUFS-S",tr("Среднее за три секунды","Short-term, 3 seconds"),m.shortTerm);
    if(!tight)item("LUFS-M",tr("Среднее за 400 мс","Momentary, 400 ms"),m.momentary);
    item("dBTP",tr("Пиковый уровень с учётом межсемпловых пиков · 4×","True peak estimate · 4×"),m.truePeak,m.truePeak>doc.ceiling+.01f?pal.red:pal.gold);
    item("LRA",tr("Диапазон громкости, LU","Loudness range in LU"),m.samples?m.loudnessRange:-160);
    if(!tight)item("RMS",tr("Среднеквадратичный уровень","Root mean square level"),m.rms);
    item("GR",tr("Ослабление в мастер-цепи, дБ","Master gain reduction in dB"),meters.reduction>.04?-meters.reduction:0,pal.accent);
    R stereo{b.x,r.y+header+h+6,b.w,free-h-12};
    scope(stereo.top(stereo.h-30));
    auto correlation=stereo.foot(26);
    text(correlation.left(22),"−1",11,pal.muted,Regular);
    text(correlation.end(22),"+1",11,pal.muted,Regular,Right);
    R rail{correlation.x+22,correlation.cy()-2,correlation.w-44,4};
    horizontal(rail.left(rail.w*.5f),alpha(pal.red,176),pal.border);
    horizontal(rail.end(rail.w*.5f),pal.border,alpha(pal.mint,176));
    box({rail.cx(),rail.y-3,1,10},pal.faint);
    if(m.samples){
        float pos=rail.x+rail.w*clamp((meters.correlation+1)*.5f,0.f,1.f);
        box({pos-1.6f,rail.cy()-6,3.2f,12},pal.ink,2);
    }
    if(hot(stereo)){
        pointer();
        glyph(stereo.top(26).end(25),ic::Expand,pal.muted,14);
        if(pressed)openImaging();
    }
    hint(stereo,fmt(tr("Корреляция %+.2f   ·   Стереоанализ   ·   Ctrl Alt I","Correlation %+.2f   ·   Stereo field   ·   Ctrl Alt I"),meters.correlation));
    R target=r.foot(monitorH+targetH).top(targetH);
    box(target.top(1),pal.line);
    R group=target.pad(12,tight?5:9);
    auto tg=group.top(tight?24:28);
    text(tg.left(tg.w-75),tr("Цель LUFS","Target LUFS"),13,pal.muted,Strong);
    R control=tg.end(70);
    if(button(control,nullptr,level(doc.target),Fill,tr("Целевая громкость мастера","Loudness target"),14,pal.accent)){
        Choices rows;
        for(auto n:{-9,-10,-12,-14,-16,-18,-20,-23,-24})rows.emplace_back(fmt("%d LUFS",n),[this,n]{rememberChange("LUFS");doc.target=n;},nullptr,"",doc.target==n);
        rows.emplace_back(tr("Своё значение…","Custom…"),[this]{
            exact(tr("Цель LUFS","Target LUFS"),doc.target,[this](float v){rememberChange("LUFS");doc.target=clamp(v,-36.f,-5.f);});
        });
        pop(std::move(rows),control,166);
    }
    auto actions=group.foot(tight?29:31);
    if(button(actions.end(35),ic::WandSparkles,{},Active,tr("Ассистент мастеринга · Ctrl + Shift + L","Mastering assistant · Ctrl + Shift + L"),16))openAssistant();
    if(button(actions.left(actions.w-40),ic::Activity,tr("Автоуровень","Auto level"),Active,tr("Измерить весь микс, настроить лимитер и проверить результат","Measure the mix, adjust the limiter and verify the result"),13))analyzeMix(true);
    box(r.foot(monitorH).top(1),pal.line);
    monitorButtons(b.foot(monitorH).pad(0,tight?6:11));
}
void Studio::monitorButtons(R r){
    using Mode=Monitor::Mode;using Channel=Monitor::Channel;
    float step=r.h/4;
    auto row=[&](int i){return r.sub(0,i*step,r.w,step-4);};
    R top=row(0);
    if(icon(top.left(26),monitor.mute?ic::VolumeX:ic::Volume2,tr("Заглушить мониторинг","Mute monitoring"),false,monitor.mute?pal.red:pal.muted)){
        monitor.mute=!monitor.mute;graphDirty=true;
    }
    auto gain=valueParam(tr("Мониторинг","Monitor"),-80,6,-6,.1f,Unit::dB);
    if(fader(top.sub(36,0,r.w-103,top.h),monitor.gainDb,gain,pal.mint,false,false))graphDirty=true;
    hint(top,tr("Громкость прослушивания. На рендер не влияет.","Listening level. Export is unaffected."));
    if(field(top.end(61),monitor.gainDb,gain,false,{},pal.text))graphDirty=true;
    R channel=row(1);
    float half=(channel.w-5)*.5f;
    const char* names[]={"Stereo","Mono","Side","Left","Right","R ⇄ L"};
    if(select(channel.left(half+16),names[int(monitor.channel)],tr("Слушать каналы","Monitor channels"))){
        Choices opts;
        for(int i=0;i<6;++i)opts.emplace_back(names[i],[this,i]{monitor.channel=Channel(i);graphDirty=true;},nullptr,"",i==int(monitor.channel));
        pop(std::move(opts),channel.left(half+16),122);
    }
    if(button(channel.end(half-16),nullptr,"DIM",monitor.dim?Active:Fill,tr("Приглушить на 18 дБ","Dim by 18 dB"),12)){monitor.dim=!monitor.dim;graphDirty=true;}
    auto mode=[&](R b,Mode t,const char* title,const char* tip){
        bool on=monitor.mode==t;
        if(button(b,nullptr,title,on?Active:Fill,tip,12.5f,on?pal.mint:pal.text)){
            if(t==Mode::Reference&&!doc.ref().src)importReference();
            else{monitor.mode=on?Mode::Master:t;graphDirty=true;}
        }
        if(context(b)&&t==Mode::Reference)show(Window::Reference);
    };
    auto compare=row(2);
    mode(compare.left(half),Mode::Bypass,tr("До","Before"),tr("До обработки мастер-цепью","Before the master rack"));
    mode(compare.end(half),Mode::Master,tr("После","After"),tr("Мастер после обработки","Mastered signal"));
    R alt=row(3);float w=(r.w-10)/3;
    mode(alt.left(w),Mode::Diff,"Δ",tr("Разница между «до» и «после»","Difference between dry and processed"));
    mode(alt.sub(w+5,0,w,alt.h),Mode::Reference,"REF",tr("Референс · Правая кнопка — настройки","Reference · Right-click for options"));
    if(button(alt.end(w),ic::SlidersHorizontal,{},Fill,tr("Референс, сравнение и Match EQ","Reference, A/B and Match EQ"),16))show(Window::Reference);
}
}

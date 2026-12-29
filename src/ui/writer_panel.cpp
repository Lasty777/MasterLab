#include "studio.hpp"
namespace ml::ui {
void Studio::openWriter(){
    closeWriting();
    show(Window::Writer);
}
void Studio::writerBadge(R r){
    auto mode=writer.settings.mode;
    bool off=mode==WriteMode::Read;
    bool moving=!writer.active.empty();
    auto label=off?"Read":mode==WriteMode::Touch?"Touch":"Latch";
    auto tip=tr("Запись автоматизации · Ctrl + Alt + A    /    ПКМ — сменить режим",
                "Automation recording · Ctrl + Alt + A    /    Right click for mode");
    if(button(r,moving?ic::CircleDot:ic::PenLine,r.w<50?"":label,off?Fill:Active,tip,12.4f,off?pal.muted:pal.red)){
        openWriter();return;
    }
    if(!off){
        outline(r,pal.red,4);
        if(moving)circ(r.x+5,r.y+4,3.8f,pal.red);
    }
    if(context(r)){
        Choices rows;
        rows.emplace_back(tr("Чтение","Read"),[this]{setWriteMode(WriteMode::Read);},ic::Play,"",off);
        rows.emplace_back(tr("Касание · Touch","Touch"),[this]{setWriteMode(WriteMode::Touch);},ic::Hand,"",mode==WriteMode::Touch);
        rows.emplace_back(tr("Удержание · Latch","Latch"),[this]{setWriteMode(WriteMode::Latch);},ic::PenLine,"",mode==WriteMode::Latch);
        pop(std::move(rows),r,232);
    }
}
void Studio::writerPanel(R r){
    auto& w=writer;
    auto& opt=w.settings;
    bool tight=r.h<476;
    float height=tight?99:113;
    auto cards=r.top(height);
    float gap=10,width=(r.w-2*gap)/3;
    auto option=[&](WriteMode mode,const char* name,const char* symbol,const char* note,C color){
        auto a=cards.sub((width+gap)*int(mode),0,width,height);
        bool on=opt.mode==mode;
        box(a,on?blend(pal.graph,color,.085f):hot(a)?pal.hot:pal.control,7);outline(a,on?color:pal.line,7,on?1.4f:1.f);
        auto h=a.pad(13,10).top(25);
        glyph(h.left(21),symbol,on?color:pal.muted,17);
        text(h.sub(31,0,h.w-60,h.h),name,14.4f,on?color:pal.ink,Strong);
        circ(h.right()-10,h.cy(),7,on?color:pal.faint,1.3f);
        if(on)circ(h.right()-10,h.cy(),3.4f,color);
        paragraph(a.sub(15,42,width-30,height-47),note,tight?12.4f:13.1f,pal.text);
        if(hot(a))pointer();
        if(hit(a))setWriteMode(mode);
    };
    option(WriteMode::Read,tr("Чтение · Read","Read"),ic::Play,
           tr("Воспроизводить огибающие. Движения мыши сохраняются как обычные правки.",
              "Play existing envelopes. Mouse movements make ordinary edits."),pal.mint);
    option(WriteMode::Touch,tr("Касание · Touch","Touch"),ic::Hand,
           tr("Писать, пока вы двигаете ручку. После отпускания вернуться к прежней кривой.",
              "Write while you move a control. Release to return to the previous curve."),pal.accent);
    option(WriteMode::Latch,tr("Удержание · Latch","Latch"),ic::PenLine,
           tr("Писать с первого движения. Держать уровень до остановки или конца цикла.",
              "Start on the first move. Hold the value until stop or the end of the loop."),pal.gold);
    auto foot=r.foot(34);
    auto middle=r.sub(0,height+13,r.w,r.h-height-65);
    auto optionsBox=middle.left(std::min(360.f,middle.w*.39f));
    auto panel=middle.end(middle.w-optionsBox.w-12);
    box(optionsBox,pal.graph,7);box(panel,pal.graph,7);
    outline(optionsBox,pal.line,7);outline(panel,pal.line,7);
    auto settings=optionsBox.pad(15,10);
    auto lineH=settings.h/7.f;
    auto row=[&](int i){return settings.sub(0,i*lineH,settings.w,lineH-3);};
    toggle(row(0),tr("Микшер и посылы","Mixer and sends"),opt.mixer);
    toggle(row(1),tr("Устройства и макросы","Devices and macros"),opt.devices);
    toggle(row(2),tr("Принимать MIDI CC","Include MIDI CC"),opt.hardware,
           tr("Привязки MIDI Learn и назначения контроллеров","MIDI Learn and mapped hardware controls"));
    toggle(row(3),tr("Только в выделении","Selection only"),opt.punch,
           tr("Ограничить запись выделенным участком","Limit recording to the selected time interval"));
    toggle(row(4),tr("Упростить после записи","Thin after recording"),opt.thin);
    auto chooseTime=[&](int i,int& value,const char* label,const char* note,std::initializer_list<int> values){
        auto b=row(i);
        text(b.left(b.w-121),label,13.3f,pal.text);
        auto pick=b.end(114).pad(0,std::max(0.f,(b.h-32)*.5f));
        if(select(pick,fmt("%d ms",value),note)){
            Choices rows;
            for(int n:values)rows.emplace_back(fmt("%d ms",n),[&value,n]{value=n;},nullptr,"",value==n);
            pop(std::move(rows),pick,142);
        }
    };
    chooseTime(5,opt.returnMs,tr("Возврат к кривой","Return to curve"),
               tr("Длина плавного возврата после записи","Transition back to the original curve"),{0,10,30,60,100,160,250,500,1000,2000});
    chooseTime(6,opt.releaseMs,tr("Отпускание MIDI","MIDI release"),
               tr("Пауза между сообщениями до завершения Touch","MIDI inactivity timeout in Touch mode"),{50,100,150,230,350,500,800,1200});
    auto section=panel.pad(15,11);
    auto* b=doc.bus(w.lastBus);
    auto target=w.last;
    if(!b||!w.lastBus){
        b=doc.track(edit.track);
        if(!b)b=&doc.master;
        if(auto it=envelopes.find(b->id);it!=envelopes.end())target=it->second;
        else target={Target::Volume};
    }
    auto* l=b->lane(target.target,target.slot,target.arg);
    string title=b->name+"    ·    "+target.name(*b);
    text(section.top(28).left(section.w-130),title,14,pal.ink,Strong);
    auto jump=section.top(28).end(123);
    if(button(jump,ic::Spline,tr("К кривой","Show lane"),l?Fill:Disabled,{},12.5f)){
        close();setAutomation(b->id,target);return;
    }
    auto footer=section.foot(42);
    auto chart=section.sub(1,49,section.w-2,section.h-99);
    float left=chart.x;
    double start=0,end=std::max(1.,doc.duration());
    if(w.lastBus==b->id&&w.after>=w.before){
        double pad=std::max(.45,(w.after-w.before)*.28);
        start=std::max(0.,w.before-pad);end=std::max(start+.8,w.after+pad);
    }else if(edit.range()&&edit.b-edit.a>.05){start=edit.a;end=edit.b;}
    auto x=[&](double t){return left+float((t-start)/(end-start))*chart.w;};
    bool marked=l&&w.lastBus==b->id&&w.after>w.before;
    if(marked)box({x(w.before),chart.y,x(w.after)-x(w.before),chart.h},alpha(pal.accent,26),3);
    auto param=target.range(*b);
    auto y=[&](float v){return chart.bottom()-chart.h*param.normalized(v);};
    for(int i=0;i<=4;++i){
        float pos=left+chart.w*i/4;
        line(pos,chart.y,pos,chart.bottom(),pal.line);
        float at=chart.y+chart.h*i/4;
        line(left,at,chart.right(),at,pal.line);
    }
    if(l&&!l->points.empty()){
        auto previous=y(l->rawAt(start));
        for(int i=1;i<=int(chart.w);++i){
            auto time=std::lerp(start,end,double(i)/chart.w);
            auto level=y(l->rawAt(time));
            line(left+i-1,previous,left+i,level,marked&&time>=w.before&&time<=w.after?pal.accent:pal.mint,1.9f);
            previous=level;
        }
        auto it=std::lower_bound(l->points.begin(),l->points.end(),start,[](auto& p,double t){return p.t<t;});
        float old=-100;
        for(int count=0;it!=l->points.end()&&it->t<=end&&count<4096;++it,++count){
            float pos=x(it->t);if(pos-old<7)continue;old=pos;
            circ(pos,y(it->value),3,pal.graph);circ(pos,y(it->value),2.3f,pal.ink);
        }
        if(hot(chart)){
            double at=std::lerp(start,end,double(chart.nx(mouse.x)));
            line(mouse.x,chart.y,mouse.x,chart.bottom(),pal.text);
            hint(chart,timecode(at)+"    ·    "+param.value(l->rawAt(at)));
        }
    }else{
        box({left+8,chart.cy()-22,chart.w-16,44},pal.graph,4);
        text(chart,tr("Передвиньте фейдер при воспроизведении","Move a fader during playback"),13.4f,pal.muted,Regular,Center);
    }
    text(footer.top(20),timecode(start),11.5f,pal.muted,Mono);
    text(footer.top(20),timecode(end),11.5f,pal.muted,Mono,Right);
    text(footer.foot(19),fmt(tr("Движений %d   ·   Точек в линии %d","Gestures %d   ·   Lane points %d"),w.count,l?int(l->points.size()):0),12.4f,pal.text);
    bool write=opt.mode!=WriteMode::Read;
    bool blocked=write&&((opt.punch&&!edit.range())||(!opt.mixer&&!opt.devices));
    auto caption=opt.punch&&!edit.range()?tr("Выделите участок или отключите ограничение.","Select a time range or turn off Selection only."):
        !opt.mixer&&!opt.devices?tr("Выберите микшер или устройства.","Select Mixer or Devices."):
        tr("Запись ручек работает во время воспроизведения. Микрофон не включается.",
           "Record control moves during playback. The microphone stays off.");
    text(foot.left(foot.w-344),caption,12.4f,blocked?pal.gold:pal.muted);
    if(button(foot.end(327).left(129),ic::Check,tr("Готово","Done"),Fill)){close();return;}
    bool playing=transport.playing()&&!monitor.audition;
    if(button(foot.end(188),write?ic::PenLine:ic::Play,playing?tr("К проекту","Back to project"):tr("Воспроизвести","Play"),
              blocked?Disabled:Primary)){
        close();if(!playing)play();
    }
}
}

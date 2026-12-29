#include "studio.hpp"
namespace ml::ui {
void Studio::phasePanel(R r){
    auto& q=alignment;
    auto* a=doc.track(q.reference);auto* b=doc.track(q.target);
    if(!b){close();return;}
    auto pick=[&](R bar,bool ref){
        C color=ref?pal.mint:pal.accent;
        auto tag=bar.left(30);
        box(tag,alpha(color,22),5);text(tag,ref?"A":"B",14,color,Strong,Center);
        auto where=bar.end(bar.w-36);
        auto* current=ref?a:b;
        if(select(where,current?current->name:tr("Нет второй дорожки","No second track"),ref?
           tr("Опорная дорожка","Reference track"):tr("Дорожка для сдвига","Track to adjust"),color)){
            Choices rows;
            for(auto& t:doc.tracks)rows.emplace_back(t.name,[this,id=t.id,ref]{
                auto a=alignment.reference,b=alignment.target;
                if(id==(ref?b:a))std::swap(a,b);
                else if(ref)a=id;else b=id;
                phasePair(a,b);
            },t.frozen?ic::Snowflake:ic::AudioLines,fmt("%+.2f ms",t.trackDelay),current==&t,doc.tracks.size()==1,colors[t.color%8]);
            pop(std::move(rows),where);
        }
    };
    float w=(r.w-223)*.5f;
    pick(r.top(31).left(w),true);
    pick(r.top(31).shift(w+12).left(w),false);
    auto range=r.top(31).end(203);
    text(range,a?timecode(q.range.start)+"  ·  "+fmt("%.2f s",q.range.end-q.range.start):tr("Ручной сдвиг","Manual delay"),12.6f,pal.text,Mono,Right);
    hint(range,tr("Выделите фрагмент на шкале до открытия окна. Замер до 12 секунд.","Select a range in the arrangement before opening this window. Up to 12 seconds."));
    auto body=r.sub(0,43,r.w,r.h-91);
    auto sidebar=body.end(294);
    auto plot=body.left(body.w-sidebar.w-12);
    phaseTraces(plot.top(plot.h*.544f));
    phaseCurve(plot.foot(plot.h*.456f-10));
    auto content=sidebar.pad(12,9);
    auto sampleMs=1000./doc.rate;
    auto area=[&](float start,float height){return content.sub(0,start,content.w,height);};
    box(sidebar,pal.head,6);outline(sidebar,pal.line,6);
    auto key=[&](ImGuiKey code){return live&&!nextFocus&&ImGui::IsKeyPressed(code,false);};
    auto invalidate=[&]{q.result.reset();q.warning.clear();};
    auto label=area(0,19);
    text(label.left(141),tr("Сигнал","Signal"),12,pal.muted,Strong);
    text(label.end(116),tr("Окно поиска","Search range"),12,pal.muted,Strong);
    const char* channel[]={tr("Авто","Auto"),"Mid","L","R","Side"};
    auto band=area(23,28).left(143);
    string name=channel[int(q.scan.channel)];
    if(q.result&&q.scan.channel==PhaseChannel::Auto)name+=" · "+string(channel[int(q.result->channel)]);
    if(select(band,name)){
        options(band,{channel[0],channel[1],channel[2],channel[3],channel[4]},int(q.scan.channel),[this](int i){
            alignment.scan.channel=PhaseChannel(i);
            alignment.result.reset();alignment.warning.clear();
        });
    }
    auto size=area(23,28).end(116);
    if(select(size,fmt("± %.0f ms",q.scan.window))){
        Choices rows;
        for(int ms:{1,5,10,25,50,100,250})rows.emplace_back(fmt("± %d ms",ms),[this,ms]{
            alignment.scan.window=ms;alignment.result.reset();alignment.warning.clear();
        },nullptr,"",ms==q.scan.window);
        pop(std::move(rows),size);
    }
    auto run=area(59,31);
    if(button(run.left(125),ic::ScanLine,tr("Измерить","Measure"),a&&q.range.end-q.range.start>=.04?Active:Disabled,
          tr("Сравнить сигналы после эффектов, до фейдеров","Compare post-effect signals before their faders"))){
        phaseRun();return;
    }
    if(toggle(run.end(135),tr("Доли сэмпла","Subsample"),q.scan.fractional)){
        invalidate();
        if(!q.scan.fractional)phaseEdit(std::round(q.delay/sampleMs)*sampleMs,q.flip);
    }
    auto info=area(101,76);
    box(info,pal.graph,5);
    if(!q.warning.empty()){
        clip(info);paragraph(info.pad(11,7),q.warning,12.5f,pal.gold);unclip();
    }else if(!q.result){
        paragraph(info.pad(11,8),tr("Совместите записи одного источника. Для разных партий настройте сдвиг вручную.",
           "Align recordings of the same source. Use manual timing for unrelated parts."),12.8f,pal.muted);
    }else{
        auto& m=*q.result;
        auto title=m.outside?tr("Вне ±250 мс","Beyond ±250 ms"):m.boundary?tr("Расширьте окно","Widen range"):
                   m.confident?tr("Найден сдвиг","Delay found"):tr("Неоднозначно","Ambiguous");
        C ink=m.confident?pal.mint:pal.gold;
        auto head=info.pad(10,6).top(17);
        text(head.left(head.w-87),title,12.7f,ink,Strong);
        text(head.end(87),fmt("r %+.3f",m.coefficient),12,pal.text,Mono,Right);
        auto use=info.pad(7,7).foot(30);
        text(use.left(use.w-74),fmt("%+.3f smp",m.delayMs/sampleMs)+(m.invert?"   Ø":""),13,pal.ink,Mono);
        if(button(use.end(72),ic::WandSparkles,tr("Взять","Use"),m.outside?Disabled:Fill,tr("Взять оценку задержки и полярности","Use estimated delay and polarity"),12))
            phaseEdit(m.delayMs,m.invert);
    }
    float gap=clamp((content.h-360)*.38f,8.f,23.f);
    float y=177+gap;
    auto title=area(y,26);
    text(title.left(140),tr("Сдвиг B","Track B delay"),14,pal.text,Strong);
    if(tab(title.end(122).left(50),nullptr,"ms",!q.samples))q.samples=false;
    if(tab(title.end(66),nullptr,"smp",q.samples))q.samples=true;
    auto dial=area(y+33,42);
    auto incr=sampleMs*(shift?.1:1);
    if(button(dial.left(37),ic::Minus,{},Fill,tr("На сэмпл раньше · Shift для шага 0,1","One sample earlier · Shift for 0.1"))||key(ImGuiKey_LeftArrow))
        phaseEdit(q.delay-incr,q.flip);
    if(button(dial.end(37),ic::Plus,{},Fill,tr("На сэмпл позже · Shift для шага 0,1","One sample later · Shift for 0.1"))||key(ImGuiKey_RightArrow))
        phaseEdit(q.delay+incr,q.flip);
    auto value=dial.pad(44,0);
    if(hot(value)){
        pointer(ImGuiMouseCursor_ResizeNS);
        if(pressed)startDrag(9030,float(q.delay));
        if(dbl)phaseEdit(0,q.flip);
        if(wheel){phaseEdit(q.delay+incr*wheel,q.flip);wheel=0;}
    }
    if(active(9030)){
        if(down&&!pressed){
            float d=drag.from.y-mouse.y+mouse.x-drag.from.x;
            if(std::abs(d)>1)phaseEdit(drag.value+d*sampleMs*(shift?.1:ctrl?20:1),q.flip);
        }
        if(released&&hot(value)&&std::hypot(drag.from.y-mouse.y,drag.from.x-mouse.x)<2){
            stopCue();
            auto unit=q.samples?sampleMs:1.;
            exact(q.samples?tr("Сдвиг в сэмплах","Delay in samples"):tr("Сдвиг в мс","Delay in ms"),float(q.delay/unit),
                [this,unit](float d){phaseEdit(d*unit,alignment.flip);});
        }
    }
    box(value,hot(value)?pal.hot:pal.graph,5);
    text(value,fmt(q.samples?"%+.3f":"%+.5f",q.samples?q.delay/sampleMs:q.delay),18,pal.accent,Mono,Center);
    hint(value,tr("Щелчок — ввести число · Потянуть — изменить · Ctrl ускоряет","Click to type · Drag to adjust · Ctrl for coarse changes"));
    auto finer=area(y+81,19);
    auto note=q.samples?fmt("%+.5f ms",q.delay):fmt("%+.3f smp",q.delay/sampleMs);
    text(finer,note+fmt("    ·    %+.1f cm",34.3*q.delay),12,pal.muted,Mono,Center);
    hint(finer,tr("Разность пути звука при 343 м/с","Acoustic path difference at 343 m/s"));
    auto controls=area(y+107,31);
    if(button(controls.left(154),nullptr,tr("Ø   Инверсия B","Ø   Flip polarity B"),q.flip?Active:Fill))phaseEdit(q.delay,!q.flip);
    if(button(controls.end(108),ic::RotateCcw,tr("Вернуть","Restore"),Fill))phaseEdit(b->trackDelay,b->invert);
    auto detail=content.foot(std::max(16.f,content.h-(y+146)));
    if(detail.h>=28)paragraph(detail,tr("Плюс задерживает B. Минус сдвигает её раньше. Клипы остаются на месте.",
        "Positive delays B. Negative plays it earlier. Clip positions stay intact."),12.3f,pal.muted);
    auto bottom=r.foot(34);
    bool listen=bool(q.signals);
    if(button(bottom.left(43),cuePlay?ic::Pause:ic::Play,{},listen?Active:Disabled,tr("Слушать пару с выровненными пиками · Пробел","Preview pair at matched peak levels · Space"))||(listen&&key(ImGuiKey_Space))){
        if(cuePlay){q.head=transport.position();stopCue();}
        else{phaseRun(true);return;}
    }
    for(int i=0;i<3;++i){
        auto caption=i==0?tr("До","Before"):i==1?tr("После","After"):tr("Δ  Разница","Δ  Delta");
        if(button(bottom.sub(53+94*i,0,89,34),nullptr,caption,!listen?Disabled:q.listen==i?Active:Fill,i==0?"A":i==1?"B":"D",12.4f)||
           (listen&&key(i==0?ImGuiKey_A:i==1?ImGuiKey_B:ImGuiKey_D))){
            q.listen=i;if(cuePlay)phasePlay();
        }
    }
    if(button(bottom.sub(342,0,79,34),nullptr,tr("Моно","Mono"),q.mono?Active:Fill)){
        q.mono=!q.mono;if(cuePlay)phasePlay();
    }
    if(listen)text(bottom.sub(437,0,bottom.w-714,34),tr("Предпрослушивание пары","Pair preview"),12,pal.muted);
    if(button(bottom.end(269).left(104),ic::X,tr("Отмена","Cancel"),Fill)){close();return;}
    bool changed=std::abs(q.delay-b->trackDelay)>1.e-7||q.flip!=b->invert;
    if(button(bottom.end(157),ic::Check,tr("Применить к B","Apply to B"),changed?Primary:Disabled)){
        auto ms=q.delay;bool inverted=q.flip;Id id=b->id;
        close();
        editTrack(id,tr("Сдвиг и фаза","Delay and phase"),[&](Track& t){t.trackDelay=ms;t.invert=inverted;});
        message(tr("Сдвиг сохранён на дорожке","Track delay applied"));
    }
}
}

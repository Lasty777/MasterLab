#include "studio.hpp"
namespace ml::ui {
using Edge=fade::Mode;
void Studio::fadePanel(R r){
    auto& d=fadeDraft;auto& o=d.opt;
    if(!down)d.changing=false;
    if(d.opt!=d.calculated)fadeRebuild();
    const auto key=[&](ImGuiKey k){return live&&!nextFocus&&ImGui::IsKeyPressed(k,false);};
    auto top=r.top(32);
    if(button(top.left(42),cuePlay?ic::Square:ic::Play,{},cuePlay?Active:Bright,tr("Прослушать · Пробел","Preview · Space"),16)||key(ImGuiKey_Space))fadePlay(true);
    for(int i=0;i<2;++i){
        auto tab=top.sub(51+i*85,0,80,32);
        if(button(tab,nullptr,i?tr("После","After"):tr("До","Before"),d.before==!i?Active:Subtle,
             i?tr("Прослушать текущую правку · B","Preview the edit · B"):tr("Как в проекте · A","As in the project · A"))||key(i?ImGuiKey_B:ImGuiKey_A)){
            d.before=!i;fadePlay(false);
        }
    }
    if(button(top.sub(230,0,106,32),ic::Headphones,d.solo?tr("Соло","Solo"):tr("В миксе","In mix"),
           d.solo?Active:Fill,tr("Слушать только выбранные клипы или весь фрагмент","Hear just the selected clips or the whole mix"),13,pal.mint)){
        d.solo=!d.solo;fadePlay(false);
    }
    auto modes=top.end(396);
    constexpr Text titles[]={{"Вход","Fade in"},{"Переход","Crossfade"},{"Выход","Fade out"}};
    bool adjacent=d.prior||d.next;
    for(int i=0;i<3;++i){
        auto rect=modes.sub(i*134,0,128,32);
        if(button(rect,nullptr,titles[i].get(),o.mode==Edge(i)?Active:i==1&&!adjacent?Disabled:Fill,
            i==1&&!adjacent?tr("Нужен соседний аудиоклип на этой дорожке","Add a neighboring audio clip to this track"):
            tr("Открыть этот участок из проекта · 1, 2, 3","Load this section from the project · 1, 2, 3"))||key(ImGuiKey(int(ImGuiKey_1)+i))){
            if(Edge(i)!=o.mode&&(i!=1||adjacent))fadeStart(Edge(i),i==1&&(!d.next||d.left));
        }
    }
    if(auto* t=doc.track(d.track)){
        auto center=top.sub(351,0,modes.x-top.x-368,32);
        circ(center.x+3,center.cy(),3.4f,colors[t->color%8]);
        auto* group=linked::group(doc,t->id,linked::Scope::Edges);
        if(group){
            glyph(center.sub(14,0,22,32),ic::Link2,pal.mint,16);
            text(center.sub(42,0,center.w-42,32),fmt("%s  ×%d",group->name.c_str(),int(group->tracks.size())),13,pal.mint,Strong);
            hint(center,tr("Фейды применятся ко всем связанным дорожкам","Fades apply to all linked tracks"));
        }else text(center.sub(14,0,center.w-14,32),t->name,13.3f,pal.text,Strong);
    }
    if(ctrl&&key(ImGuiKey_Enter)){fadeApply();return;}
    bool join=o.mode==Edge::Join;
    auto body=r.sub(0,46,r.w,r.h-99);
    auto left=body.left(body.w-272);
    fadeGraph(left.top(left.h-86));
    fadeShapes(left.foot(76));
    fadeInspector(body.end(259));
    if(o!=d.calculated)fadeRebuild();
    auto foot=r.foot(37);
    if(d.warning.size())text(foot.left(foot.w-386),d.warning,13,pal.gold);
    else if(join&&o.slide&&std::abs(d.preview.b.start-d.b.start)>.00001){
        auto delta=fmt(tr("Сдвиг B на %+.2f мс. Остальные клипы останутся на месте.","B moves by %+.2f ms. Other clips stay in place."),(d.preview.b.start-d.b.start)*1000);
        glyph(foot.left(21),ic::ArrowRightLeft,pal.gold,16);
        text(foot.sub(27,0,foot.w-415,37),delta,13,pal.gold,Strong);
    }else if(d.preview.measured&&d.preview.correlation<-.5f){
        text(foot.left(foot.w-386),tr("Сигналы в противофазе. Проверьте сумму в моно.","Negative correlation. Check the transition in mono."),13,pal.gold);
    }else text(foot.left(foot.w-386),tr("Точки задают изгиб   ·   Края меняют длину   ·   Колесо меняет масштаб",
                  "Drag dots to bend   ·   Drag edges to resize   ·   Scroll to zoom"),12.6f,pal.muted);
    auto goBack=button(foot.end(379).left(32),ic::Undo2,{},d.back.empty()?Disabled:Plain,tr("Отменить правку · Ctrl + Z","Undo edit · Ctrl + Z"),16);
    auto forward=button(foot.end(340).left(32),ic::Redo2,{},d.forward.empty()?Disabled:Plain,tr("Повторить · Ctrl + Y","Redo edit · Ctrl + Y"),16);
    if(ctrl&&key(ImGuiKey_Z)){if(shift)forward=true;else goBack=true;}
    if(ctrl&&key(ImGuiKey_Y))forward=true;
    if(goBack||forward){
        auto& src=forward?d.forward:d.back;auto& dst=forward?d.back:d.forward;
        if(!src.empty()){
            dst.push_back(o);o=src.back();src.pop_back();d.restore=true;fadeRebuild();
        }
    }
    if(icon(foot.end(299).left(32),ic::RotateCcw,tr("Вернуть начальные настройки","Restore initial settings"))){
        d.opt=d.saved;d.breadth=1.65f;fadeRebuild();
    }
    if(button(foot.end(256).left(100),nullptr,tr("Отмена","Cancel"),Fill)){close();return;}
    if(button(foot.end(145),ic::Check,tr("Применить","Apply"),d.preview.valid?Primary:Disabled,"Ctrl + Enter")){
        fadeApply();return;
    }
    if(d.refresh&&cuePlay&&(!down||clock-d.lastPublish>(prefs.eco?.19:.083)))fadePlay(false);
}
void Studio::fadeShapes(R r){
    auto& d=fadeDraft;auto& o=d.opt;
    bool join=o.mode==Edge::Join;
    bool editB=join&&!o.linked&&d.activeB;
    float w=(r.w+6)/fadeCurves;
    for(int i=0;i<fadeCurves;++i){
        auto area=r.sub(i*w,0,w-6,r.h);auto g=area.pad(14,9).top(r.h-36);
        bool chosen=(editB?o.b:o.a)==Curve(i);
        auto col=chosen?(editB?pal.accent:pal.mint):pal.muted;
        box(area,chosen?blend(pal.graph,col,.11f):hot(area)?pal.control:pal.head,5);
        outline(area,chosen?alpha(col,155):pal.line,5);
        auto lineAt=[&](bool in,C ink){
            V prev;
            for(int j=0;j<=32;++j){
                float phase=j/32.f;
                auto v=fadeLevel(Curve(i),in?phase:1-phase);
                V at{g.x+g.w*phase,g.bottom()-g.h*v};
                if(j)dl->AddLine(prev,at,ink,1.7f);
                prev=at;
            }
        };
        if(!editB)lineAt(o.mode==Edge::In,chosen?pal.mint:alpha(pal.mint,148));
        if(join&&(editB||o.linked))lineAt(true,chosen?pal.accent:alpha(pal.accent,155));
        text(area.foot(26).pad(3,0),fadeName(Curve(i)),12.1f,chosen?pal.ink:pal.text,Strong,Center);
        if(hot(area)){
            pointer();hint(area,tr("Выбрать форму и сбросить изгиб","Choose shape and reset bend"));
            if(pressed){
                (editB?o.b:o.a)=Curve(i);
                (editB?o.bendB:o.bendA)=0;
            }
        }
    }
}
void Studio::fadeInspector(R r){
    auto& d=fadeDraft;auto& o=d.opt;
    bool join=o.mode==Edge::Join;
    auto& p=d.preview;
    box(r,pal.head,6);outline(r,pal.line,6);
    r=r.pad(12,11);
    auto row=[&](float y){return r.sub(0,y,r.w,30);};
    if(join){
        const bool canTrim=fade::bounds(d.a,d.b,fade::Options{},doc.rate).maximum()>=std::max(minSpan,1./doc.rate);
        if(button(row(0).left(117),nullptr,tr("Фиксация","Anchored"),!canTrim?Disabled:!o.slide?Active:Fill,
             canTrim?tr("Сохраняет внешние границы клипов и позицию звука","Keep outside edges and audio timing"):
                tr("Нужен запас за краями исходников","Insufficient material beyond the clip edges")))o.slide=false;
        if(button(row(0).end(111),ic::MoveHorizontal,tr("Сдвиг B","Slide B"),o.slide?Active:Fill,
           tr("Переместить второй клип целиком","Move the second clip as a whole")))o.slide=true;
    }else{
        auto name=o.mode==Edge::In?tr("Нарастание","Fade in"):tr("Затухание","Fade out");
        text(row(0).left(115),name,14,pal.ink,Strong);
        if(button(row(0).end(111),ic::X,tr("Убрать","Clear"),Fill))o.lengthMs=0;
    }
    auto limits=fade::bounds(d.a,d.b,o,doc.rate);
    float maxMs=std::max(.025f,float(limits.maximum()*1000)),minMs=join?std::min(maxMs,std::max(.025f,1000.f/doc.rate)):0.f;
    auto number=[&](float y,float& value,const Param& par,C tint){
        text(row(y).left(115),par.title.get(),13,pal.text);
        return field(row(y).end(119),value,par,false,{},tint);
    };
    number(41,o.lengthMs,valueParam(tr("Длина","Length"),minMs,maxMs,std::min(50.f,maxMs),.01f,Unit::Ms,true),pal.ink);
    for(int i=0;i<5;++i){
        constexpr int ms[]={4,20,80,250,1000};
        auto small=row(78).sub(i*48,0,43,24);
        if(button(small,nullptr,std::to_string(ms[i]),ms[i]>maxMs+.0001f?Disabled:std::abs(ms[i]-o.lengthMs)<.0001f?Active:Fill,
             fmt(tr("%d мс","%d ms"),ms[i]),11.9f))o.lengthMs=float(ms[i]);
    }
    double room=std::max(0.,limits.maximum()*.5-.0005*o.lengthMs);
    if(join&&!o.slide&&room>.00001){
        auto mid=(limits.left+limits.right)*.5-limits.middle;
        number(110,o.shiftMs,valueParam(tr("Сдвиг центра","Center offset"),float((mid-room)*1000),float((mid+room)*1000),0,.01f,Unit::Ms),pal.gold);
    }else{
        auto label=join?tr("Сдвиг B","Move B"):tr("Доля клипа","Clip share");
        text(row(110).left(105),label,13,pal.text);
        text(row(110).end(129),join?fmt(tr("%+.2f мс","%+.2f ms"),(p.b.start-d.b.start)*1000):
            fmt("%.2f%%",o.lengthMs*.1f/d.a.duration),13,pal.gold,Mono,Right);
    }
    box(row(150).top(1),pal.line);
    auto curve=row(159);
    if(join){
        if(button(curve.left(42),nullptr,"A",!d.activeB||o.linked?Active:Fill,d.a.name,13,pal.mint)){
            d.activeB=false;
        }
        if(button(curve.sub(47,0,37,30),o.linked?ic::Link2:ic::Link2Off,{},o.linked?Active:Fill,
            tr("Связать формы и зеркально отразить изгиб","Link shapes and mirror bends"),16)){
            o.linked=!o.linked;
            if(o.linked&&d.activeB){o.a=o.b;o.bendA=-o.bendB;}
        }
        if(button(curve.sub(89,0,42,30),nullptr,"B",d.activeB||o.linked?Active:Fill,d.b.name,13,pal.accent)){
            d.activeB=true;
        }
        if(button(curve.end(98),ic::WandSparkles,tr("Авто","Auto"),Fill,tr("Выбрать S-кривую по корреляции звука до эффектов",
            "Choose a paired S curve based on pre-FX correlation"))){
            o.a=fade::suggest(p);o.bendA=0;o.linked=true;d.activeB=false;
        }
    }else text(curve,fadeName(o.a),14,pal.ink,Strong);
    bool editB=join&&d.activeB&&!o.linked;
    number(197,editB?o.bendB:o.bendA,valueParam(tr("Изгиб","Bend"),-.98f,.98f,0,.01f),editB?pal.accent:pal.mint);
    if(number(236,d.context,valueParam(tr("До и после","Pre / post"),60,4000,350,10,Unit::Ms,true),pal.text))d.refresh=true;
    hint(row(236).left(112),tr("Запас по времени вокруг перехода при проверке на слух","Time around the join included in the playback loop"));
    box(row(277).top(1),pal.line);
    auto data=row(286);
    auto metric=[&](int i,const char* name,string value,C ink){
        auto b=data.shift(0,i*31);
        text(b.left(115),name,12.5f,pal.muted,Strong);
        text(b.end(118),value,13.1f,ink,Mono,Right);
    };
    if(join)metric(0,tr("Корреляция","Correlation"),p.measured?fmt("%+.2f",p.correlation):"—",p.correlation<-.5?pal.gold:pal.mint);
    else metric(0,tr("Сэмплы","Samples"),fmt("%.0f",p.length()*doc.rate),pal.mint);
    metric(1,tr("Пик","Peak"),level(toDb(p.peak),2)+" dBFS",p.peak>=1?pal.red:pal.text);
    metric(2,"RMS",level(toDb(p.rms),2)+" dBFS",pal.text);
    hint(r.foot(105),tr("Оценка по выборке до огибающих, эффектов и мастера. Для полного замера используйте F6.",
                         "Sampled estimates before clip envelopes, effects and master. Use F6 for full measurements."));
}
}

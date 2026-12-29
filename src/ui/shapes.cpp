#include "studio.hpp"

namespace ml::ui {
void Studio::openEnvelope(Bus& b,Automation target){
    auto& e=shapeEdit;e={};e.target=target;e.bus=b.id;
    auto& s=e.regions;
    s[0]={tr("Выделение","Selection"),edit.a,edit.range()?edit.b:edit.a};
    if(auto* clip=current();clip&&!clip->sessionOnly)s[1]={tr("Клип","Clip"),clip->start,clip->end()};
    else s[1].label=tr("Клип","Clip");
    s[2]={tr("Цикл","Loop"),doc.loopStart,doc.loop?doc.loopEnd:doc.loopStart};
    s[3]={tr("Проект","Song"),0,doc.duration()>.001?doc.duration():doc.atBar(4)};
    e.region=0;
    for(int i:{0,2,1,3})if(s[i].end-s[i].start>=.001){e.region=i;break;}
    auto param=target.range(b);
    e.low=param.actual(.15f);e.high=param.actual(.85f);
    if(target.target==Target::Volume){e.low=-18;e.high=0;}
    show(Window::Envelope);
}

void Studio::envelopePanel(R r){
    auto& e=shapeEdit;
    auto* b=doc.bus(e.bus);
    if(!b){close();return;}
    auto a=e.target;
    auto p=a.range(*b);
    auto* source=b->lane(a.target,a.slot,a.arg);
    bool has=source&&!source->points.empty();
    auto label=a.name(*b);
    R row=r.top(29);
    text(row.left(360),b->name+"    /    "+label,14,pal.ink,Strong);
    for(int i=0;i<4;++i){
        auto& range=e.regions[i];bool valid=range.end-range.start>=.001;
        if(button(row.sub(row.w-434+110*i,0,104,29),nullptr,range.label,!valid?Disabled:e.region==i?Active:Fill,
           valid?timecode(range.start)+"  –  "+timecode(range.end):"",12)&&valid)e.region=i;
    }
    auto zone=e.regions[e.region];
    double length=zone.end-zone.start;
    const char* modes[]={tr("Фигуры","Shapes"),tr("Преобразовать","Transform"),tr("Упростить","Simplify")};
    const char* icons[]={ic::ChartSpline,ic::SlidersHorizontal,ic::Minimize2};
    for(int i=0;i<3;++i){
        R part=r.sub(i==0?0:i==1?119:290,42,i==0?112:i==1?164:130,30);
        if(button(part,icons[i],modes[i],i&&!has?Disabled:e.mode==i?Active:Plain,{},12)&&(!i||has))e.mode=i;
    }
    text(r.sub(r.w-340,42,340,30),timecode(zone.start)+"  –  "+timecode(zone.end)+fmt(tr("    ·    %.2f дол.","    ·    %.2f beats"),doc.spanBeats(zone.start,length)),12,pal.muted,Mono,Right);
    R chart=r.sub(0,84,r.w,176);
    R choices=r.sub(0,273,r.w,64);
    auto control=[&](float x,float w,const char* name,float& v,Param par,C col=0){
        R rect=r.sub(x,352,w,32);
        text(rect.left(w-102),name,12,pal.text,Strong);
        field(rect.end(96),v,par,false,name,col?col:pal.gold);
    };
    if(e.mode==0){
        constexpr Text names[]={{"Подъём","Rise"},{"Спад","Fall"},{"Треугольник","Triangle"},{"Синус","Sine"},{"Импульс","Square"},
                                {"Пила","Saw"},{"Ступени","Steps"},{"Случайно","Random"}};
        float w=(choices.w+7)/8;
        static const auto waves=[]{
            std::array<Lane,8> list;
            for(int i=0;i<8;++i)list[i].fill(0,1,0,1,LaneShape(i),i<2||i>5?1:2,40);
            return list;
        }();
        for(int i=0;i<8;++i){
            R tile=choices.sub(i*w,0,w-7,choices.h);
            bool on=i==e.shape;
            box(tile,on?blend(pal.graph,pal.gold,.115f):hot(tile)?pal.hot:pal.head,5);
            outline(tile,on?alpha(pal.gold,181):pal.line,5);
            if(hot(tile)){pointer();if(pressed)e.shape=i;}
            C tint=on?pal.gold:pal.text;
            R mini=tile.sub(19,10,tile.w-38,22);
            auto& wave=waves[i];
            V last{mini.x,mini.bottom()-wave.rawAt(0)*mini.h};
            for(int j=1;j<=48;++j){
                double k=double(j)/48;
                V q{mini.x+float(k)*mini.w,mini.bottom()-wave.rawAt(k)*mini.h};
                dl->AddLine(last,q,tint,1.65f);last=q;
            }
            text(tile.foot(26),names[i].get(),11.5f,tint,Strong,Center);
        }
        control(0,215,tr("Значение A","Value A"),e.low,p);
        if(icon(r.sub(224,353,32,30),ic::ArrowLeftRight,tr("Поменять уровни местами","Swap levels")))std::swap(e.low,e.high);
        control(265,213,tr("Значение B","Value B"),e.high,p);
        control(514,219,tr("Повторы","Cycles"),e.cycles,valueParam(tr("Повторы","Cycles"),1,128,4,1),pal.accent);
        R roll=r.sub(753,352,61,32);
        if(button(roll,ic::Shuffle,"",e.shape==7?Fill:Disabled,tr("Новый случайный рисунок","New random pattern"))&&e.shape==7)++e.seed;
    }else if(e.mode==1){
        box(choices,pal.head,6);
        glyph(choices.sub(12,0,32,choices.h),ic::Scaling,pal.mint,20);
        paragraph(choices.sub(56,12,r.w-85,46),tr("Глубина меняет размах огибающей вокруг её середины. Отрицательная глубина переворачивает рисунок. Сдвиг перемещает его вверх или вниз.",
            "Depth changes the excursion about the center. Set a negative depth to invert the envelope. Offset moves the values up or down."),13,pal.text);
        control(0,241,tr("Глубина","Depth"),e.amount,valueParam(tr("Глубина","Depth"),-200,200,100,1,Unit::Percent));
        control(281,231,tr("Сдвиг","Offset"),e.bias,valueParam(tr("Сдвиг","Offset"),-100,100,0,.1f,Unit::Percent));
        toggle(r.sub(564,352,240,32),tr("В обратном порядке","Reverse in time"),e.flip);
    }else{
        box(choices,pal.head,6);
        glyph(choices.sub(12,0,32,choices.h),ic::Minimize2,pal.mint,20);
        paragraph(choices.sub(56,12,r.w-85,46),tr("Уменьшает число точек в записи контроллера. Допуск задаётся в процентах от всего диапазона параметра. Ступени и ручные изгибы сохраняются.",
            "Thin out controller recordings. Tolerance is a percentage of the parameter range. Steps and manually bent segments are preserved."),13,pal.text);
        Param tol=valueParam(tr("Допуск","Tolerance"),0,10,.5f,.01f,Unit::Plain);
        control(0,211,tr("Допуск, %","Tolerance, %"),e.error,tol,pal.mint);
        fader(r.sub(240,352,r.w-248,32),e.error,tol,pal.mint,false,false);
    }
    bool reload=e.region!=e.current;
    if(reload){
        e.current=e.region;
        if(has){e.input=*source;e.input.keep(zone.start,zone.end);}
        else e.input.points={{0,p.initial},{length,p.initial}};
    }
    std::array<double,10> state{double(e.mode),double(e.shape),double(e.seed),e.cycles,e.low,e.high,e.amount,e.bias,e.error,double(e.flip)};
    if(reload||e.params!=state){
        e.params=state;
        if(e.mode==0){
            e.result.points.clear();e.result.fill(0,length,e.low,e.high,LaneShape(e.shape),int(e.cycles),e.seed);
        }else if(e.mode==1){
            e.result=e.input;
            auto& pts=e.result.points.edit();
            auto [lo,hi]=std::minmax_element(pts.begin(),pts.end(),[](Point a,Point b){return a.value<b.value;});
            float middle=(p.normalized(lo->value)+p.normalized(hi->value))*.5f;
            for(auto& q:pts){
                float x=(p.normalized(q.value)-middle)*e.amount*.01f+middle+e.bias*.01f;
                q.value=p.actual(x);
            }
            if(e.flip){
                vector<Point> rev;
                for(size_t n=pts.size();n-->0;){
                    Point q{length-pts[n].t,pts[n].value};
                    if(n){
                        auto& prev=pts[n-1];
                        if(prev.hold&&prev.value!=q.value){
                            q.hold=true;rev.push_back(q);
                            q.t+=std::min(1e-6,(pts[n].t-prev.t)*.05);
                            q.value=prev.value;
                        }
                        q.bend=-prev.bend;q.hold=prev.hold;
                    }
                    rev.push_back(q);
                }
                pts=std::move(rev);
            }
        }else{
            e.result=e.input;
            e.result.simplify((p.max-p.min)*e.error*.01f);
        }
    }
    box(chart,pal.graph,7);outline(chart,pal.line,7);
    R graph=chart.sub(80,16,chart.w-100,chart.h-32);
    for(int i=0;i<=4;++i){
        float u=i*.25f,y=graph.bottom()-graph.h*u;
        line(graph.x,y,graph.right(),y,i==2?pal.border:pal.control);
        text({chart.x+4,y-8,66,16},p.value(p.actual(u)),11,pal.muted,Mono,Right);
    }
    for(int i=0;i<=16;++i){
        float x=graph.x+graph.w*i/16;
        line(x,graph.y,x,graph.bottom(),i%4?pal.head:pal.line);
    }
    auto draw=[&](const Lane& l,C color,bool filled){
        V prev{};
        int n=int(graph.w);
        for(int j=0;j<=n;++j){
            double x=double(j)/n;
            float y=graph.bottom()-graph.h*p.normalized(l.rawAt(x*length));
            V next{graph.x+j,y};
            if(filled)line(next.x,y,next.x,graph.bottom(),alpha(color,22));
            if(j)dl->AddLine(prev,next,color,filled?2:1.6f);
            prev=next;
        }
    };
    if(has)draw(e.input,pal.faint,false);
    draw(e.result,e.mode==2?pal.mint:pal.gold,true);
    if(hot(graph)){
        double t=graph.nx(mouse.x)*length;
        string s=timecode(zone.start+t)+"   "+p.value(e.result.rawAt(t));
        line(mouse.x,graph.y,mouse.x,graph.bottom(),pal.ink);
        R tip{clamp(mouse.x+6,graph.x,graph.right()-182),graph.y+1,182,23};
        box(tip,pal.control,4);text(tip,s,11.5f,pal.ink,Mono,Center);
    }
    R foot=r.foot(35);
    box(foot.shift(0,-18).top(1),pal.line);
    auto count=fmt(tr("Точек   %d  →  %d","Points   %d  →  %d"),has?int(e.input.points.size()):0,int(e.result.points.size()));
    text(foot.left(245),count,13,pal.text,Strong);
    if(has&&button(foot.sub(239,0,238,35),ic::Eraser,tr("Очистить интервал","Clear range"),Plain,{},13,pal.muted)){
        rememberChange(label);source->trim(zone.start,zone.end,false);close();return;
    }
    if(button(foot.end(302).left(126),nullptr,tr("Отмена","Cancel"),Fill)){close();return;}
    if(button(foot.end(164),ic::Check,tr("Применить","Apply"),Primary)){
        rememberChange(label);
        auto* out=b->lane(a.target,a.slot,a.arg,true);out->enabled=true;
        out->paste(zone.start,length,e.result.points);
        close();message(label+tr(" · Готово"," · Applied"));
    }
}
}

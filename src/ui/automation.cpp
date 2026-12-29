#include "studio.hpp"

namespace ml::ui {
Param Automation::param()const{
    if(isSend(target))return modRange(int(target));
    switch(target){
        case Target::Volume:return volumeParam();
        case Target::Trim:return valueParam(tr("Коррекция уровня","Gain trim"),-24,24,0,.1f,Unit::dB);
        case Target::Macro:return valueParam(tr("Макро","Macro"),0,100,50,.1f,Unit::Percent);
        case Target::Crossfade:return valueParam(tr("Кроссфейдер","Crossfader"),-1,1,0,.001f);
        case Target::Pan:return valueParam(tr("Панорама","Pan"),-1,1,0,.01f);
        case Target::Width:return valueParam(tr("Ширина","Width"),0,2,1,.01f);
        default:return valueParam(tr("Параметр","Parameter"),0,1,0,.01f);
    }
}
Param Automation::range(const Bus& b)const{
    if(target==Target::Parameter)for(auto& m:b.fx)if(m.id==slot){
        if(m.type==Fx::Plugin)return valueParam("VST",0.f,1.f,.5f,.0001f);
        if(arg>=0&&arg<int(device(m.type).args.size()))return device(m.type).args[arg];
    }
    return param();
}
string Automation::name(const Bus& b)const{
    if(target==Target::Macro&&arg>=0&&arg<macroCount)return b.macros.name(arg);
    string label;
    if(target==Target::Parameter)for(auto& m:b.fx)if(m.id==slot){
        label=m.name()+" · ";
        if(m.type==Fx::Plugin)if(const auto* l=b.lane(target,slot,arg))return label+l->pluginName;
        if(m.type==Fx::Eq)label+=std::to_string(1+arg/6)+" · ";
    }
    return label+range(b).title.get();
}
void Studio::setAutomation(Id id,Automation a){
    auto* b=doc.bus(id);if(!b)return;
    automation=true;session=false;expand=false;tool=Tool::Select;
    envelopes[b->id]=a;
    int index=int(doc.tracks.size());
    if(auto* t=doc.track(b->id)){
        index=int(t-doc.tracks.data());
        if(edit.track!=t->id){edit.track=t->id;edit.clip=0;}
    }else if(auto* g=doc.group(b->id))index+=1+int(doc.returns.size())+int(g-doc.groups.data());
    else if(b!=&doc.master)index+=1+doc.returnIndex(b->id);
    int visible=std::max(1,int(laneArea.h/laneH));
    laneScroll=clamp(laneScroll,std::max(0,index-visible+1),index);
}
void Studio::automatePlugin(Id id,Id slot,const plug::Parameter& p){
    auto* b=doc.bus(id);if(!b||p.flags&1)return;
    auto* m=findSlot(b->fx,slot);
    if(!m||m->type!=Fx::Plugin)return;
    auto title=plug::str(p.name);
    if(title.empty())title="VST "+std::to_string(p.index+1);
    auto* lane=b->lane(Target::Parameter,slot,p.index);
    if(!lane||lane->points.empty()||lane->pluginId!=p.id){
        rememberChange(title);
        if(!lane)lane=b->lane(Target::Parameter,slot,p.index,true);
        lane->pluginName=title;lane->pluginId=p.id;
        lane->points.clear();lane->set(0,p.value);
    }
    setAutomation(b->id,{Target::Parameter,slot,p.index});
    message(m->name()+" · "+title);
}
void Studio::chooseAutomation(R pos,Bus& t){
    auto envelope=envelopes[t.id];
    Choices list;
    auto option=[&](Automation a){
        auto* lane=t.lane(a.target,a.slot,a.arg);
        bool hasData=lane&&!lane->points.empty();
        list.emplace_back(a.name(t),[this,a,id=t.id]{
            setAutomation(id,a);
        },hasData?ic::Spline:nullptr,hasData?fmt("%d",int(lane->points.size())):"",a.target==envelope.target&&a.slot==envelope.slot&&a.arg==envelope.arg);
    };
    for(int i=0;i<((doc.track(t.id)||doc.group(t.id))?3+int(doc.returns.size()):3);++i)option({Target(i)});
    if(t.id==doc.master.id)option({Target::Crossfade});
    option({Target::Trim});
    for(int k=0;k<macroCount;++k)if(t.macros.count(k)||t.lane(Target::Macro,0,k))option({Target::Macro,0,k});
    for(auto& fx:t.fx){
        if(fx.type==Fx::Plugin){
            list.emplace_back();
            for(auto& l:t.lanes)if(l.slot==fx.id&&l.target==Target::Parameter)option({l.target,l.slot,l.param});
            list.emplace_back(fx.name()+tr(" · Выбрать параметр…"," · Select parameter…"),[this,id=t.id,slot=fx.id]{
                focusBus(id,true);focusFx(slot);
                message(tr("Нажмите правой кнопкой на параметр VST","Right-click a VST parameter"),false,5);
            },ic::MousePointer2);
            continue;
        }
        list.emplace_back();
        auto& def=device(fx.type);
        for(int i=0;i<int(def.args.size());++i){
            if((fx.type==Fx::Eq&&i%6>=3)||(fx.type==Fx::Limiter&&i==3))continue;
            option({Target::Parameter,fx.id,i});
        }
    }
    pop(std::move(list),pos,260);
}
void Studio::drawAutomation(R r,Bus& t){
    Automation a=envelopes[t.id];
    if(a.target==Target::Parameter&&!findSlot(t.fx,a.slot))a={};
    const auto p=a.range(t);
    R b=r.sub(0,30,r.w,std::max(16.f,r.h-36));
    box(r.top(26),pal.head);
    box(r.foot(r.h-26),alpha(pal.graph,89));
    auto* lane=t.lane(a.target,a.slot,a.arg);
    auto y=[&](float v){return b.bottom()-p.normalized(v)*b.h;};
    bool on=!lane||lane->enabled;
    auto col=on?pal.gold:pal.muted;
    int near=-1,segment=-1;float min=10;
    auto read=[&](float v){
        return a.target==Target::Pan?fmt("%+.0f%%",v*100):lane&&!lane->pluginName.empty()?fmt("%.2f%%",v*100):p.value(v);
    };
    float base=a.target==Target::Trim?t.trim:a.target==Target::Volume?t.volume:a.target==Target::Pan?t.pan:a.target==Target::Width?t.width:
        isSend(a.target)?t.sends[sendIndex(a.target)].amount:a.target==Target::Crossfade?t.crossfade:a.target==Target::Macro?t.macros.dials[a.arg].value:p.initial;
    if(a.target==Target::Parameter)if(auto* m=findSlot(t.fx,a.slot);m&&m->type!=Fx::Plugin&&a.arg>=0&&a.arg<maxParams)
        base=m->p[a.arg];
    if(lane&&!lane->points.empty()){
        auto& pts=lane->points;
        auto seek=[&](double time){
            return int(std::upper_bound(pts.begin(),pts.end(),time,[](double t,const Point& q){return t<q.t;})-pts.begin());
        };
        int first=std::max(0,seek(viewStart)-1),last=std::min(int(pts.size()),seek(viewStart+span)+1);
        int index=seek(atX(mouse.x))-1;
        if(index>=0&&index+1<int(pts.size())&&std::abs(mouse.y-y(pts[index].to(pts[index+1],atX(mouse.x))))<11)
            segment=index;
        if(last-first>b.w*1.25f){
            // O(view width) points regardless of the controller recording length.
            V prev{b.x,y(lane->rawAt(viewStart))};
            for(float x=b.x+1;x<=b.right();x+=1){
                V next{x,y(lane->rawAt(atX(x)))};
                dl->AddLine(prev,next,col,1.7f);prev=next;
            }
        }else{
            float left=b.x-5,right=b.right()+5;
            if(first==0&&xAt(pts[0].t)>left)line(left,y(pts[0].value),std::min(right,xAt(pts[0].t)),y(pts[0].value),col,1.8f);
            for(int j=first;j<last-1;++j){
                auto& q=pts[j];auto& dest=pts[j+1];
                float x0=std::max(left,xAt(q.t)),x1=std::min(right,xAt(dest.t));
                if(x0>x1)continue;
                auto tint=alt&&segment==j?pal.mint:col;
                if(q.hold){
                    line(x0,y(q.value),x1,y(q.value),tint,1.8f);
                    if(xAt(dest.t)<=right)line(x1,y(q.value),x1,y(dest.value),tint,1.8f);
                }else{
                    int steps=(q.bend||p.log)?clamp(int((x1-x0)*.43f),4,760):1;
                    V prev{x0,y(x0>left?q.value:q.to(dest,atX(x0)))};
                    for(int k=1;k<=steps;++k){
                        float x=std::lerp(x0,x1,float(k)/steps);
                        V next{x,y(k==steps&&x1<right?dest.value:q.to(dest,atX(x)))};
                        dl->AddLine(prev,next,tint,1.8f);prev=next;
                    }
                }
            }
            if(last==int(pts.size())&&xAt(pts.back().t)<right)
                line(std::max(left,xAt(pts.back().t)),y(pts.back().value),right,y(pts.back().value),col,1.8f);
        }
        bool dense=last-first>b.w/14;
        for(int i=dense?std::max(first,index-5):first;i<(dense?std::min(last,index+6):last);++i){
            auto& point=pts[i];V next{xAt(point.t),y(point.value)};
            if(next.x>=b.x-6&&next.x<b.right()+6){
                float dist=std::hypot(next.x-mouse.x,next.y-mouse.y);
                if(dist<min){near=i;min=dist;}
                if(dense&&(dist>10||!hot(r)))continue;
                circ(next.x,next.y,5,pal.graph);circ(next.x,next.y,dist<10?5.f:3.5f,col);
            }
        }
    }else line(b.x,y(base),b.right(),y(base),alpha(col,143));
    R head{b.x+6,r.y+4,clamp(b.w*.23f,139.f,245.f),22};
    if(select(head,a.name(t),tr("Выбрать огибающую","Choose envelope"),col))chooseAutomation(head,t);
    R power=head.end(26).shift(28);
    if(icon(power,ic::Power,tr("Включить автоматизацию","Enable automation"),false,on?pal.gold:pal.faint,14)){
        rememberChange(tr("Автоматизация","Automation"));
        t.lane(a.target,a.slot,a.arg,true)->enabled=!on;
    }
    if(b.w>517){
        float v=lane?lane->at(cursor,base):base;
        text(r.top(26).end(211).left(112),lane&&!lane->points.empty()?fmt(tr("Точек   %d","Points   %d"),int(lane->points.size())):"",11,pal.muted,Regular,Right);
        text(r.top(26).end(92).pad(8,0),read(v),11,col,Mono,Right);
    }
    if(!live)return;
    if(auto* tr=doc.track(t.id);tr&&tr->frozen)return;
    Id key=t.id^0x47c23b;
    R cc=power.shift(28);cc.w=lane&&lane->midiCC>=0?70:31;
    bool learning=learnBus==t.id&&learn.target==a.target&&learn.slot==a.slot&&learn.arg==a.arg;
    bool assigned=lane&&lane->midiCC>=0;
    string mapped=assigned?fmt("CC %d",lane->midiCC):"";
    if(button(cc,ic::Cable,mapped,learning||assigned?Active:Fill,
        tr("MIDI Learn · Нажмите и поверните ручку контроллера. Правая кнопка — снять назначение.",
            "MIDI Learn · Click and move a hardware control. Right-click to unmap."),assigned?11:14)
        ||context(cc))learnCC(t,a,rightClick);
    R forms=cc.end(28).shift(31);
    if(icon(forms,ic::ChartSpline,tr("Формы, глубина и упрощение","Shapes, depth and simplification"),false,pal.gold,16)){
        openEnvelope(t,a);return;
    }
    bool hover=hot(r)&&mouse.y>=b.y-5&&!head.has(mouse)&&!power.has(mouse)&&!cc.has(mouse)&&!forms.has(mouse);
    if(hover){
        pointer(near>=0?ImGuiMouseCursor_ResizeAll:segment>=0&&alt?ImGuiMouseCursor_ResizeNS:ImGuiMouseCursor_Hand);
        status=tr("Ctrl — кисть  ·  Shift — ступени  ·  Alt — изгиб  ·  ПКМ — формы или удалить точку",
                  "Ctrl to paint  ·  Shift for steps  ·  Alt to bend  ·  Right-click for shapes or delete a point");
        if(lane&&!lane->points.empty()){
            float val=lane->rawAt(atX(mouse.x));
            R tip=r.end(92).top(18).shift(-6,4);box(tip,pal.graph,4);text(tip,read(val),11,col,Mono,Center);
        }
        if(rightClick){
            if(alt&&lane&&(segment>=0||near>=0)){
                rememberChange(tr("Прямая линия","Straight segment"));
                auto& q=lane->points.edit()[near>=0?near:segment];q.bend=0;q.hold=false;
            }else if(near>=0){
                rememberChange(tr("Удаление точки","Remove point"));
                lane->points.erase(lane->points.begin()+near);
            }else openEnvelope(t,a);
            return;
        }
        if(pressed){
            if(doc.track(t.id)&&edit.track!=t.id){edit.track=t.id;edit.clip=0;}
            double time=snap(atX(mouse.x));
            float value=p.actual(1-b.ny(mouse.y));
            if(alt&&segment>=0&&near<0&&!ctrl){
                rememberChange(a.name(t));
                auto& q=lane->points.edit()[segment];startDrag(key,q.bend);
                motion={Mode::Bend,t.id};motion.lanePoint=segment;
                motion.other=lane->points[segment+1].value>q.value?1:-1;
                if(dbl){q.bend=0;q.hold=false;drag={};}
            }else if(ctrl){
                rememberChange(a.name(t));startDrag(key,value);
                motion={Mode::Paint,t.id,0,time,value};
            }else if(shift&&(near>=0||segment>=0)){
                rememberChange(a.name(t));
                auto& q=lane->points.edit()[near>=0?near:segment];q.hold=!q.hold;q.bend=0;
            }else{
                startDrag(key,0);
                motion={Mode::Point,t.id};motion.lanePoint=near;
            }
        }
    }
    if(!active(key)||!down)return;
    if(motion.mode==Mode::Point&&!motion.touched){
        if(motion.lanePoint>=0&&std::hypot(mouse.x-drag.from.x,mouse.y-drag.from.y)<2)return;
        rememberChange(a.name(t));motion.touched=true;
    }
    if(!lane)lane=t.lane(a.target,a.slot,a.arg,true);
    auto value=p.actual(1-b.ny(mouse.y));
    auto& list=lane->points.edit();
    int k=motion.lanePoint;
    double time=std::min(86400.,snap(atX(mouse.x)));
    if(motion.mode==Mode::Bend){
        if(k<0||k+1>=int(list.size()))return;
        auto& q=list[k];q.hold=false;
        q.bend=clamp(drag.value+float((mouse.y-drag.from.y)*motion.other)*.015f,-.985f,.985f);
        pointer(ImGuiMouseCursor_ResizeNS);updateProject();
        status=a.name(t)+fmt(tr("    ·    Изгиб %+.1f%%","    ·    Bend %+.1f%%"),q.bend*100);
        return;
    }else if(motion.mode==Mode::Paint){
        double step=prefs.snap&&!alt?doc.spanTime(std::min(motion.time,time),4./grid):clamp(3*span/b.w,.003,.5);
        lane->paint(motion.time,float(motion.other),time,value,step,shift);
        motion.time=time;motion.other=value;
    }else if(k>=0&&k<int(list.size())){
        double lo=k?list[k-1].t+.000001:0.,hi=k+1<int(list.size())?list[k+1].t-.000001:86400.;
        time=clamp(time,lo,std::max(lo,hi));
        list[k].t=time;list[k].value=value;
    }else{
        lane->set(time,value);
        auto it=std::lower_bound(list.begin(),list.end(),time,[](const Point& p,double v){return p.t<v;});
        motion.lanePoint=int(it-list.begin());if(shift&&it!=list.end())it->hold=true;
    }
    updateProject();status=a.name(t)+"    ·    "+timecode(time)+"    ·    "+read(value);
}
}

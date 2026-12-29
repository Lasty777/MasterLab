#include "studio.hpp"
namespace ml::ui {
namespace {
string ccName(int k){
    switch(k){
        case -4:return tr("Вероятность","Probability");
        case -3:return tr("Отпускание","Release velocity");
        case -2:return tr("Разброс силы","Velocity deviation");
        case -1:return tr("Сила удара","Velocity");
        case 1:return tr("Модуляция","Modulation");
        case 7:return tr("Громкость","Volume");
        case 10:return tr("Панорама","Pan");
        case 11:return tr("Экспрессия","Expression");
        case 64:return tr("Педаль","Sustain");
        case 74:return tr("Яркость","Brightness");
        case pitchBend:return tr("Колесо высоты","Pitch bend");
        case channelPressure:return tr("Давление","Channel pressure");
        case programChange:return tr("Программа","Program change");
        default:return k>=polyPressure?tr("Давление · ","Pressure · ")+noteName(k-polyPressure):fmt("CC %d",k);
    }
}
}
void Studio::controllerLane(R area,R caption,Clip& c,double start,double span,bool editable){
    const auto tip=tr("Параметры нот, высота и MIDI CC","Note expression, pitch wheel and MIDI CC");
    auto hh=std::min(25.f,caption.h*.5f-1);
    auto choose=caption.top(hh);
    string name=midiLane==pitchBend?"Bend":midiLane==channelPressure?"Aft":midiLane==programChange?"Pgm":midiLane>=polyPressure?noteName(midiLane-polyPressure):fmt("CC %d",midiLane);
    bool menu=midiLane<0?icon(choose.end(20),ic::ChevronDown,tip,false,pal.accent,13):button(choose,ic::ChevronDown,name,Active,tip,11.5f);
    if(menu){
        Choices options;
        auto add=[&](int kind){
            auto it=c.controllers.find(kind);
            bool used=it!=c.controllers.end()&&!it->second.empty();
            auto label=ccName(kind);
            if(kind>=0&&kind<128&&!label.starts_with("CC "))label+=fmt(" · CC %d",kind);
            options.emplace_back(label,[this,kind]{midiLane=kind;},used?ic::Activity:nullptr,used?std::to_string(it->second.size()):"",midiLane==kind);
        };
        std::set<int> common{-1,1,7,10,11,64,74,pitchBend,channelPressure,programChange};
        add(-1);add(-2);add(-3);add(-4);add(pitchBend);add(channelPressure);
        for(int k:{1,7,10,11,64,74,programChange})add(k);
        for(auto& [kind,pts]:c.controllers)if(!common.contains(kind)&&!pts.empty())add(kind);
        options.emplace_back(tr("Другой CC…","Other CC…"),[this]{
            exact(tr("Номер CC от 0 до 119","CC number from 0 to 119"),midiLane>=0&&midiLane<120?midiLane:1,
                [this](float v){midiLane=int(clamp(std::round(v),0.f,119.f));});
        },ic::Plus);
        if(midiLane>=0&&editable&&c.controllers.contains(midiLane))options.emplace_back(tr("Очистить огибающую","Clear controller events"),[this]{
            if(auto* c=current()){rememberChange(ccName(midiLane));c->controllers.erase(midiLane);}
        },ic::Eraser);
        pop(std::move(options),choose,227);
    }
    if(midiLane<0)return;
    const auto id=midiLane;
    const int limit=controlMax(id);
    auto x=[&](double beat){return area.x+float((beat-start)/span)*area.w;};
    auto y=[&](float v){return area.y+2+(1-v/limit)*(area.h-4);};
    auto beat=[&](float px){return clamp(start+area.nx(px)*span,0.,std::max(0.,doc.spanBeats(c.start,c.duration)-.0001));};
    auto level=[&](float py){return int(std::round(limit*(1-area.pad(0,2).ny(py))));};
    auto cursorBeat=beat(mouse.x);int value=level(mouse.y);
    int current=controlBase(id);
    clip(area);
    box(area,alpha(pal.graph,209));
    if(id==pitchBend||id==10)line(area.x,y(current),area.right(),y(current),pal.faint);
    int previous=current;
    if(auto it=c.controllers.find(id);it!=c.controllers.end()){
        auto& lineData=it->second;
        auto begin=std::lower_bound(lineData.begin(),lineData.end(),start,[](auto x,double t){return x.beat<t;});
        if(begin!=lineData.begin())previous=current=(begin-1)->value;
        float px=area.x;
        auto stroke=[&](float next){
            if(next-px<.3f)return;
            box({px,y(previous),next-px,std::max(0.f,area.bottom()-y(previous))},alpha(pal.accent,35));
            line(px,y(previous),next,y(previous),pal.accent,1.7f);
        };
        for(auto pt=begin;pt!=lineData.end()&&pt->beat<=start+span;++pt){
            float next=x(pt->beat);stroke(next);
            line(next,y(previous),next,y(pt->value),alpha(pal.accent,170),1.2f);
            if(next-px>3)circ(next,y(pt->value),2.4f,pal.mint);
            if(pt->beat<=cursorBeat)current=pt->value;
            px=next;previous=pt->value;
        }
        stroke(area.right());
    }else line(area.x,y(current),area.right(),y(current),pal.muted);
    unclip();
    if(hot(area)){
        pointer(ImGuiMouseCursor_ResizeNS);
        status=ccName(id)+tr("   ·   Рисуйте мышью, правая кнопка убирает точку","   ·   Drag to draw, right click to erase a point");
        current=value;
    }
    auto label=id==pitchBend?fmt("%+d",current-8192):std::to_string(current);
    text(caption.foot(hh),label,11.5f,pal.text,Mono,Center);
    if(!editable)return;
    if(context(area)){
        if(auto it=c.controllers.find(id);it!=c.controllers.end()){
            auto& pts=it->second;
            auto near=std::min_element(pts.begin(),pts.end(),[&](auto& a,auto& b){return std::abs(a.beat-cursorBeat)<std::abs(b.beat-cursorBeat);});
            if(near!=pts.end()&&std::abs(x(near->beat)-mouse.x)<12){rememberChange(ccName(id));pts.erase(near);}
        }
    }
    if(hit(area)){
        rememberChange(ccName(id));startDrag(785,float(value));
        setController(c.controllers,id,cursorBeat,value,span/area.w*2);
    }
    if(active(785)&&down){
        auto a=beat(drag.from.x),b=cursorBeat;
        int n=clamp(int(std::abs(x(b)-x(a))/5),1,256);
        auto& data=c.controllers[id].edit();
        if(std::abs(b-a)>1e-8){
            auto lo=std::min(a,b),hi=std::max(a,b);
            auto first=std::lower_bound(data.begin(),data.end(),lo,[](auto x,double t){return x.beat<t;});
            auto last=std::upper_bound(first,data.end(),hi,[](double t,auto x){return t<x.beat;});
            data.erase(first,last);
        }
        for(int i=0;i<=n;++i){
            auto u=double(i)/n;
            setController(c.controllers,id,std::lerp(a,b,u),int(std::lround(std::lerp(double(drag.value),double(value),u))),span/area.w);
        }
        drag.from=mouse;drag.value=float(value);updateProject();
    }
}
}

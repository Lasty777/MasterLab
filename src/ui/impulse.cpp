#include "studio.hpp"
#include "audio/space.hpp"
#include "shade.hpp"

namespace ml::ui {
void Studio::spaceMenu(R b,Slot& m,int index){
    mappedIndicator(b,m,index);
    if(context(b)){
        if(shift)quickMacro(m.id,index);else setAutomation(bus().id,{Target::Parameter,m.id,index});
    }
}
void Studio::spaceKnobs(R area,Slot& m,int first,int count){
    auto& d=device(m.type);
    float w=std::min(143.f,area.w/count),start=area.cx()-w*count*.5f;
    for(int i=0;i<count;++i){
        R b{start+w*i,area.y,w,area.h};
        int j=first+i;
        auto& param=d.args[j];
        C c=j==first?pal.accent:pal.mint;
        if(w>=88){
            knob(b.pad(2,0),m.p[j],param,c);
        }else{
            float y=b.cy()-1;
            text({b.x,y-29,w,22},param.title.get(),11.4f,pal.muted,Strong,Center);
            field({b.x+2,y-6,w-4,23},m.p[j],param,true,{},c);
            fader({b.x+8,y+18,w-16,15},m.p[j],param,c,false);
        }
        spaceMenu(b,m,j);
    }
}
void Studio::changeIR(Id id,const Impulse& value){
    auto* m=findSlot(bus().fx,id);
    if(!m||m->type!=Fx::Convolution||(m->impulse&&value==*m->impulse))return;
    if(auto* t=doc.track(bus().id);t&&t->frozen){message(tr("Сначала разморозьте дорожку","Unfreeze the track first"),true);return;}
    rememberChange(tr("Импульс ревербератора","Impulse response"));
    m->impulse=make_shared<Impulse>(value);
}
void Studio::loadIR(Id id,const Path& file){
    auto* m=findSlot(bus().fx,id);if(!m||!m->impulse)return;
    auto ir=m->impulse->missing()?*m->impulse:Impulse{};
    ir.preset=-1;ir.file=fs::absolute(file);
    job(tr("Загружаю импульс","Loading impulse"),[this,ir,id](const Progress& cb)mutable{
        ir.src=importMedia(ir.file,paths,cb);
        if(!ir.src->count||!ir.src->peak)throw Error(tr("В импульсе нет звука","The impulse file is silent"));
        return [this,id,ir]{changeIR(id,ir);};
    });
}
void Studio::irPanel(R r,Slot& m){
    auto& view=spaceView;
    if(!m.impulse)return;
    auto current=m.impulse;
    auto& spec=*current;
    auto src=impulseSource(spec);
    if(view.device!=m.id||current!=view.seen.lock()){
        if(src&&(view.device!=m.id||view.wave.source.lock()!=src)){
            view.left=0;view.span=src->duration();view.wave={};
        }
        view.device=m.id;view.seen=current;
        view.size=spec.size;view.attack=spec.attack;view.slope=spec.slope;
    }
    view.area=r;
    auto top=r.top(27);
    auto pick=top.left(clamp(r.w*.276f,170.f,298.f));
    auto label=spec.preset<0?utf8(spec.file.filename()):impulseName(spec.preset).get();
    if(select(pick,label,spec.preset<0?utf8(spec.file):tr("Синтетические импульсы помещений и кабинета","Synthetic room and cabinet responses"),spec.missing()?pal.red:pal.mint)){
        Choices rows;
        for(int i=0;i<Impulse::spaces;++i)rows.emplace_back(impulseName(i),[this,id=m.id,i]{
            Impulse ir;ir.preset=i;changeIR(id,ir);
        },ic::AudioWaveform,"",i==spec.preset);
        pop(std::move(rows),pick,223);
    }
    if(button({pick.right()+6,top.y,93,27},ic::FolderOpen,tr("Импульс","Load IR"),Fill,
       tr("Выбрать аудиофайл или перетащить в окно свёртки","Select a file or drop it on this device"),12.3f)){
        choose(Pick::Open,tr("Импульс помещения","Impulse response"),mediaFilter(),prefs.mediaPath,false,
               [this,id=m.id](Files f){if(!f.empty())loadIR(id,f.front());});
    }
    auto flip=top.end(284).left(105),norm=top.end(174).left(138),reset=top.end(29);
    if(button(flip,ic::FlipHorizontal2,tr("Реверс","Reverse"),spec.reverse?Active:Fill,{},12.5f)){
        auto value=spec;value.reverse=!value.reverse;changeIR(m.id,value);
    }
    if(button(norm,ic::Scale,tr("Нормализация","Normalize IR"),spec.normalize?Active:Fill,
       tr("Выравнивать энергию импульса перед обработкой","Normalize impulse energy before processing"),12.2f)){
        auto value=spec;value.normalize=!value.normalize;changeIR(m.id,value);
    }
    if(icon(reset,ic::RotateCcw,tr("Сбросить форму и границы импульса","Reset shape and range"))){
        Impulse next;next.src=spec.src;next.file=spec.file;next.preset=spec.preset;
        changeIR(m.id,next);if(src){view.left=0;view.span=src->duration();}
    }
    float h=clamp(r.h*.35f,65.f,106.f);
    auto middle=r.sub(0,34,r.w,r.h-h-42);
    auto fine=middle.end(clamp(r.w*.215f,157.f,197.f));
    auto chart=middle.left(middle.w-fine.w-9);
    auto parameter=[&](int i,float& num,Param p){
        auto line=fine.sub(0,i*fine.h/3,fine.w,fine.h/3);
        text(line.left(line.w-88),p.title.get(),12.5f,pal.muted,Strong);
        float h=std::min(27.f,line.h-2);
        field({line.right()-82,line.cy()-h/2,82,h},num,p,false,{},pal.mint);
    };
    parameter(0,view.size,valueParam(tr("Размер","Size"),25,200,100,1,Unit::Percent));
    parameter(1,view.attack,valueParam(tr("Атака","Attack"),0,500,0,.1f,Unit::Ms));
    parameter(2,view.slope,valueParam(tr("Хвост","Decay"),-60,12,0,.1f,Unit::dB));
    if(!down&&live&&spec==*m.impulse&&(view.size!=spec.size||view.attack!=spec.attack||view.slope!=spec.slope)){
        auto next=spec;next.size=view.size;next.attack=view.attack;next.slope=view.slope;
        changeIR(m.id,next);
    }
    spaceKnobs(r.foot(h),m,0,8);
    box(chart,pal.graph,5);
    if(!src){
        text(chart.pad(7,0),tr("Перетащите файл импульса сюда","Drop an impulse file here"),13,pal.gold,Strong,Center);
        return;
    }
    auto [start,end]=impulseRange(spec,*src);
    auto g=chart.pad(10,6);g.h-=19;
    auto duration=src->duration();
    auto x=[&](double t){return g.x+g.w*float((t-view.left)/std::max(.000001,view.span));};
    auto sec=[&](){return view.left+g.nx(mouse.x)*view.span;};
    constexpr Id region=94082,scroll=94083;
    if(hot(g)){
        pointer(shift?ImGuiMouseCursor_ResizeAll:ImGuiMouseCursor_ResizeEW);
        hint(g,timecode(sec())+tr(" · Протяните до 8 с · Колесо — масштаб · Shift — сдвиг · Двойной щелчок — весь файл",
                                 " · Drag up to 8 s · Wheel to zoom · Shift to pan · Double-click for full file"));
        if(wheel){
            auto pos=sec();
            view.span=clamp(view.span*std::exp(-.19*wheel),std::min(.01,duration),duration);
            view.left=clamp(pos-g.nx(mouse.x)*view.span,0.,duration-view.span);
            wheel=0;
        }
        if(hit(g)){
            if(dbl){view.left=0;view.span=duration;auto next=spec;next.start=next.end=0;changeIR(m.id,next);}
            else if(shift)startDrag(scroll,float(view.left));
            else{view.anchor=sec();startDrag(region,0);}
        }
    }
    if(active(scroll)&&down)view.left=clamp(drag.value-(mouse.x-drag.from.x)*view.span/g.w,0.,duration-view.span);
    if(active(region)&&std::abs(mouse.x-drag.from.x)>2){
        start=std::min(view.anchor,sec());end=std::min(start+Impulse::maxTime,std::max(view.anchor,sec()));
        if(released&&end-start>=1./src->rate){
            auto next=spec;next.start=start;next.end=end;changeIR(m.id,next);
        }
    }
    float a=x(start),b=x(end);
    int w=std::max(1,int(g.w));
    view.wave.update(src,w,view.left*src->rate,view.span*src->rate/w);
    clip(g);
    if(b>a)box({a,g.y,b-a,g.h},alpha(pal.mint,14));
    line(g.x,g.cy(),g.right(),g.cy(),pal.line);
    float max=std::max(src->peak,.00001f);
    for(int i=0;i<w;++i){
        auto& q=view.wave.data[i];
        float px=i+g.x;
        float mag=std::min(1.f,std::sqrt(std::max(-q.lo,q.hi)/max))*.91f*g.h;
        box({px,g.cy()-mag*.5f,1,std::max(.6f,mag)},alpha(px>=a&&px<=b?pal.mint:pal.faint,195));
    }
    for(float xx:{a,b})line(xx,g.y,xx,g.bottom(),pal.ink,1.8f);
    if(b>a){
        std::array<V,193> curve;
        float length=float(std::min(Impulse::maxTime,(end-start)*view.size*.01));
        for(size_t i=0;i<curve.size();++i){
            float t=float(i)/(curve.size()-1);
            float gain=std::min(1.f,1000*length*t/std::max(.0001f,view.attack));
            if(!view.attack)gain=1;
            float level=gain*toGain(view.slope*t-std::max(0.f,view.slope));
            curve[i]={spec.reverse?b-(b-a)*t:a+(b-a)*t,g.cy()-level*(g.h*.45f)};
        }
        dl->AddPolyline(curve.data(),int(curve.size()),pal.accent,0,1.5f);
    }
    if(hot(g))line(mouse.x,g.y,mouse.x,g.bottom(),pal.text);
    unclip();
    if(flip.x-pick.right()>238)text({pick.right()+111,top.y,flip.x-pick.right()-117,top.h},fmt("%.1f kHz  ·  %.3f s",src->rate*.001,duration),12,pal.muted,Mono,Center);
    auto foot=chart.foot(22).pad(9,0);
    text(foot.left(foot.w-105),timecode(start)+"  –  "+timecode(end),11.9f,pal.muted,Mono);
    double length=(end-start)*view.size*.01;
    text(foot.end(94),fmt("%.3f s",std::min(length,Impulse::maxTime)),12,length>Impulse::maxTime?pal.gold:pal.mint,Mono,Right);
    hint(foot,tr("Длина обработанного импульса до 8 секунд. При экспорте укажите запас на хвост.","Processed impulse length up to 8 seconds. Add the desired tail when exporting."));
}
}

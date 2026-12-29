#include "studio.hpp"

namespace ml::ui {
void Studio::showCross(){
    tabId=Tab::Mixer;expand=true;
}
void Studio::moveCross(float value,bool begin){
    if(writer.settings.mode!=WriteMode::Read&&writer.settings.punch&&transport.playing()&&!writeReady())return;
    auto& b=doc.master;
    auto* l=b.lane(Target::Crossfade);
    bool write=transport.playing()&&!cuePlay&&!monitor.audition&&(crossWrite||(recording()&&prefs.midiWrite));
    double t=transport.playing()?transport.position():edit.cursor;
    float current=l?l->at(t,b.crossfade):b.crossfade;
    if(begin)rememberChange(tr("Кроссфейдер","Crossfader"));
    auto previous=b.crossfade;
    b.crossfade=clamp(value,-1.f,1.f);
    if(writeGesture(b,{Target::Crossfade},previous,b.crossfade))return;
    if(writer.settings.mode!=WriteMode::Read&&transport.playing()){updateProject();return;}
    if(write){
        if(!l)l=b.lane(Target::Crossfade,0,0,true);
        if(begin&&t>.025)l->set(t-.022,current,.001);
        l->enabled=true;l->set(t,b.crossfade,.006);
    }else if(l&&!l->points.empty())l->enabled=false;
    if(!begin)updateProject();
}
void Studio::crossAssign(R r,Bus& b){
    auto side=[&](int side,R buttonRect){
        bool on=b.crossGroup==side;
        auto color=side<0?pal.mint:pal.accent;
        auto name=side<0?"A":"B";
        auto help=tr("Кроссфейдер · сторона ","Crossfader · side ")+string(name)+tr(" · ещё раз для сброса"," · click again to unlink");
        if(button(buttonRect,nullptr,name,on?Active:Fill,help,12.5f,on?color:pal.muted)){
            rememberChange(tr("Сторона кроссфейдера","Crossfader assignment"));b.crossGroup=on?0:side;
        }
    };
    float w=(r.w-4)*.5f;
    side(-1,r.left(w));side(1,r.end(w));
}
void Studio::crossBar(R r){
    auto& b=doc.master;
    auto* l=b.lane(Target::Crossfade);
    bool assigned=l&&l->midiCC>=0,autoOn=l&&l->enabled&&!l->points.empty();
    auto when=transport.playing()?transport.position():edit.cursor;
    auto v=autoOn?l->at(when,b.crossfade):b.crossfade;
    bool wide=r.w>=886,small=r.w<657;
    box(r,pal.head,5);
    auto a=r.pad(9,8);
    if(wide){
        auto label=a.left(151);
        text(label.top(19),tr("Кроссфейдер","Crossfader"),13.5f,pal.ink,Strong);
        text(label.foot(18),fmt("A %3.0f%%   B %3.0f%%",crossGain(-1,v,b.crossLaw)*100,crossGain(1,v,b.crossLaw)*100),12,pal.muted,Mono);
        a=a.end(a.w-153);
    }
    auto curve=a.left(small?53:64);
    box(curve,pal.graph,4);
    for(int k:{-1,1}){
        auto box=curve.pad(6,5);
        auto y=[&](int j){return box.bottom()-box.h*crossGain(k,float(j)/16-1,b.crossLaw);};
        for(int i=1;i<=32;++i)line(box.x+box.w*(i-1)/32,y(i-1),box.x+box.w*i/32,y(i),k<0?pal.mint:pal.accent,1.5f);
        circ(box.x+box.w*(v+1)*.5f,box.bottom()-box.h*crossGain(k,v,b.crossLaw),2,k<0?pal.mint:pal.accent);
    }
    auto choose=curve.shift(curve.w+6).left(small?0.f:156.f).pad(0,3);
    if(hot(curve))pointer();
    hint(curve,crossName(b.crossLaw));
    if(hit(curve)||(!small&&select(choose,crossName(b.crossLaw),tr("Кривая перехода","Crossfade curve")))){
        vector<string> names;
        for(int i=0;i<int(CrossLaw::Count);++i)names.emplace_back(crossName(CrossLaw(i)));
        options(small?curve:choose,names,int(b.crossLaw),[this](int i){
            rememberChange(tr("Кривая перехода","Crossfade curve"));doc.master.crossLaw=CrossLaw(i);
        },190);
    }
    float right=small?120.f:196.f;
    float left=choose.right()+10;
    R f{left,a.y,a.right()-right-left,a.h};
    if(f.w<105)return;
    const auto toLane=[&]{setAutomation(doc.master.id,{Target::Crossfade});};
    auto home=[&](R btn,const char* label,int side,C tint){
        if(button(btn,nullptr,label,std::abs(v-side)<.001f?Active:Fill,{},14,tint))moveCross(float(side),true);
    };
    home(f.left(33).pad(0,3),"A",-1,pal.mint);home(f.end(33).pad(0,3),"B",1,pal.accent);
    auto rail=f.pad(46,0);
    constexpr Id slider=0x9d37c7;
    bool held=active(slider);
    if(hot(rail)){
        pointer(ImGuiMouseCursor_ResizeEW);
        hint(rail,tr("Двойной щелчок ставит по центру · Правая кнопка открывает огибающую","Double-click to centre · Right-click to edit the envelope"));
        if(hit(rail)){
            if(dbl){moveCross(0,true);v=0;}
            else held=startDrag(slider,v,"A/B");
        }
        if(context(rail)){toLane();return;}
        if(wheel){moveCross(v+wheel*(shift?.002f:.03f),true);wheel=0;v=b.crossfade;}
    }
    if(held&&down){
        float at=shift?clamp(drag.value+(mouse.x-drag.from.x)/rail.w*.15f,-1.f,1.f):rail.nx(mouse.x)*2-1;
        if(std::abs(at-v)>.00001f||(crossWrite&&transport.playing())){
            moveCross(at,drag.pending);drag.pending=false;v=at;
        }
    }
    float mid=rail.cy(),x=rail.x+rail.w*(v+1)*.5f;
    for(int i=0;i<=20;++i){
        float p=rail.x+i*rail.w/20.f;
        float size=i==10?13.f:i%5?5.f:9.f;
        line(p,mid-size,p,mid+size,i==10?pal.text:pal.border);
    }
    box({rail.x,mid-2,rail.w,4},pal.graph,2);
    box({rail.x,mid-1,x-rail.x,2},pal.mint,1);
    box({x,mid-1,rail.right()-x,2},pal.accent,1);
    box({x-9,mid-15,18,30},pal.base,3);
    box({x-7,mid-13,14,26},held||hot(rail)?pal.ink:pal.text,3);
    line(x,mid-11,x,mid+11,pal.base,2);
    auto keys=a.end(right-7).pad(0,3);
    if(!small){
        if(button(keys.left(68),nullptr,fmt("%+.2f",v),Subtle,tr("Вернуть в центр","Centre"),13,autoOn?pal.mint:pal.text))moveCross(0,true);
        keys=keys.end(keys.w-74);
    }
    auto record=keys.left(34);
    if(icon(record,ic::PenLine,tr("Писать движения фейдера при воспроизведении","Write fader moves during playback"),crossWrite,crossWrite?pal.red:pal.muted))crossWrite=!crossWrite;
    bool learnNow=learnBus==b.id&&learn.target==Target::Crossfade;
    auto midi=keys.sub(39,0,34,keys.h);
    string midiTip=(assigned?"CC "+std::to_string(l->midiCC)+"  ·  ":"")+string(tr("MIDI Learn · правая кнопка снимает назначение","MIDI Learn · right-click to unlink"));
    if(icon(midi,ic::Cable,midiTip,learnNow||assigned,learnNow?pal.gold:assigned?pal.mint:pal.muted)||context(midi))
        learnCC(b,{Target::Crossfade},rightClick);
    auto env=keys.end(34);
    if(icon(env,ic::Spline,tr("Огибающая · правая кнопка включает или отключает","Edit envelope · right-click to toggle"),autoOn,autoOn?pal.mint:pal.muted))toLane();
    if(context(env)&&l&&!l->points.empty()){rememberChange(tr("Автоматизация перехода","Crossfader automation"));l->enabled=!l->enabled;}
}
}

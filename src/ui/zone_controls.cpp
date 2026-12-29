#include "studio.hpp"
namespace ml::ui {
void Studio::zoneControls(R area){
    auto& d=zones;
    auto& row=d.bank[d.choice];
    auto& range=d.view==1?row.vel:row.keys;
    box(area,pal.head,6);
    auto r=area.pad(9,8);
    float w=(r.w+9)/8;
    auto cell=[&](int i,const char* label,C col){
        R part=r.sub(i%8*w,i/8*(r.h*.5f),w-9,r.h*.5f);
        text(part.top(18),label,12.2f,col,Strong,Center);
        return part.sub(0,21,part.w,part.h-27);
    };
    auto number=[&](int i,const char* title,int& v,int low,int high,int def,C tint,bool label=false){
        auto a=cell(i,title,pal.muted);
        float temp=float(v);
        auto p=valueParam(title,float(low),float(high),float(def),1);
        if(hit(a)&&ctrl){
            zoneStop();returnTo=Window::Zones;
            prompt(title,std::to_string(v),[this,&v,low,high,label](string raw){
                int n=label?multisample::pitch(raw):-1;
                if(n<0){
                    char* end=nullptr;
                    auto val=std::strtol(raw.c_str(),&end,10);
                    if(end==raw.c_str()||*end||val<low||val>high){zones.warning=fmt(tr("Введите число от %d до %d","Enter a value between %d and %d"),low,high);return;}
                    n=int(val);
                }
                v=clamp(n,low,high);zones.bank.at(zones.choice).constrain();zones.refresh=true;
            });
        }
        if(high>low&&modify(a,temp,p,false,0,false)){v=clamp(int(std::lround(temp)),low,high);d.refresh=true;}
        box(a,hot(a)?pal.hot:pal.graph,5);
        text(a,label?noteName(v)+fmt("  %d",v):std::to_string(v),12.8f,tint,Mono,Center);
        hint(a,string(title)+tr(" · Колесо или перетаскивание, Ctrl для ввода"," · Scroll or drag, Ctrl-click to type"));
    };
    number(0,tr("От ноты","Low key"),row.keys.lo,0,row.keys.hi,0,pal.mint,true);
    number(1,tr("До ноты","High key"),row.keys.hi,row.keys.lo,127,127,pal.mint,true);
    auto key=cell(2,tr("Опорная","Root key"),pal.muted);
    int root=int(row.zone.root);
    if(select(key,noteName(root)+fmt("  %d",root),tr("Правая кнопка на блоке зоны задаёт опорную ноту","Right-click a key zone to set its root"),pal.gold)){
        vector<string> keys;
        for(int i=0;i<128;++i)keys.push_back(noteName(i)+fmt("    %d",i));
        options(key,keys,root,[this](int value){
            zones.bank[zones.choice].zone.root=float(value);zones.refresh=true;
        },141);
    }
    if(hot(key)&&wheel){row.zone.root=clamp(row.zone.root+(wheel>0?1:-1),0.f,127.f);d.refresh=true;wheel=0;}
    number(3,"Vel min",row.vel.lo,1,row.vel.hi,1,pal.accent);
    number(4,"Vel max",row.vel.hi,row.vel.lo,127,127,pal.accent);
    number(5,tr("Цикл","Cycle"),row.sequence,1,128,1,pal.blue);
    number(6,tr("Позиция","Position"),row.step,1,row.sequence,1,pal.blue);
    auto tracking=cell(7,tr("Цент / нота","Cents / key"),pal.muted);
    if(field(tracking,row.tracking,valueParam(tr("Транспонирование по клавишам","Pitch tracking"),-200,200,100,1),false,
        tr("100 — обычный строй, 0 — фиксированная высота","100 for chromatic keys or 0 for fixed pitch"),pal.text))d.refresh=true;
    int span=range.hi-range.lo;
    number(8,d.view?tr("Вход Vel","Vel fade in"):tr("Вход, нот","Key fade in"),range.fadeIn,0,span,0,pal.mint);
    number(9,d.view?tr("Выход Vel","Vel fade out"):tr("Выход, нот","Key fade out"),range.fadeOut,0,span,0,pal.mint);
    auto cross=cell(10,tr("Форма","Curve"),pal.muted);
    if(button(cross,nullptr,range.linear?tr("Линия","Linear"):tr("Мощность","Power"),Subtle,
        tr("Перекрытие с постоянной суммой или мощностью","Equal gain or equal power crossfade"),12.6f)){
        range.linear=!range.linear;d.refresh=true;
    }
    auto gain=cell(11,tr("Уровень","Gain"),pal.muted);
    if(field(gain,row.zone.gain,valueParam(tr("Уровень","Gain"),-72,24,0,.1f,Unit::dB),false,{},pal.accent))d.refresh=true;
    auto pan=cell(12,tr("Панорама","Pan"),pal.muted);
    if(field(pan,row.zone.pan,valueParam(tr("Панорама","Pan"),-100,100,0,1,Unit::Percent),false,{},pal.accent))d.refresh=true;
    number(13,tr("Группа","Group"),row.group,0,std::max(127,row.group),0,pal.blue);
    number(14,tr("Гасить от","Off by"),row.offBy,0,std::max(127,row.offBy),0,pal.blue);
    auto start=cell(15,tr("Запуск","Trigger"),pal.muted);
    if(button(start,nullptr,row.releaseKey?tr("Отпустить","Release"):tr("Нажать","Press"),Subtle,tr("При отпускании или при нажатии клавиши","At note-off or at note-on"),13)){
        row.releaseKey=!row.releaseKey;d.refresh=true;
    }
    row.constrain();
}
void Studio::zoneKeyboard(R r){
    auto& d=zones;
    auto& selected=d.bank[d.choice];
    auto pos=[&](int i){return r.x+r.w*i/128;};
    int target=-1,velocity=int(d.velocity);
    for(int pass=0;pass<2;++pass){
        for(int i=0;i<128;++i){
            auto black=[](int k){int n=k%12;return n==1||n==3||n==6||n==8||n==10;};
            if(black(i)!=bool(pass))continue;
            float w=r.w/128;
            float l=pos(i),h=pos(i+1);
            if(!pass){
                if(i&&black(i-1))l-=w*.5f;
                if(i<127&&black(i+1))h+=w*.5f;
            }
            R k{l,r.y,std::max(h-l-1,2.f),pass?r.h*.61f:r.h};
            bool on=d.notes[i]||d.held==i;
            C base=pass?pal.base:pal.text;
            if(selected.keys.contains(i))base=blend(base,pal.mint,pass?.2f:.36f);
            if(int(selected.zone.root)==i)base=blend(base,pal.gold,.88f);
            if(hot(k)){target=i;velocity=alt?clamp(int(k.ny(mouse.y)*126)+1,1,127):int(d.velocity);}
            box(k,on?pal.accent:base,1.8f);
            if(!pass&&i%12==0&&k.w>=11)text(k.foot(16).pad(-5,0),noteName(i),10,pal.base,Mono,Center);
        }
    }
    if(target>=0){
        pointer();
        hint(r,noteName(target)+fmt("  ·  %d   /   Vel %d",target,velocity)+tr("   ·   Alt для динамики","   ·   Alt for velocity"));
    }
    constexpr Id keyboard=0x5948541;
    if(hit(r)&&!drag.key)startDrag(keyboard,0);
    if(d.held>=0&&(!down||!active(keyboard)||target!=d.held)){
        zonePreview({0,128,uint8_t(d.held),0});d.held=-1;
    }
    if(target>=0&&active(keyboard)&&down&&target!=d.held){
        zonePreview({0,144,uint8_t(target),uint8_t(velocity)});d.held=target;
    }
}
}

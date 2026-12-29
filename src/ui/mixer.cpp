#include "studio.hpp"
namespace ml::ui {
void Studio::mixer(R r){
    r=r.pad(7,6);
    auxPair=clamp(auxPair,0,int(doc.returns.size())-2);
    if(r.h>=336){crossBar(r.foot(53));r=r.top(r.h-59);}
    int count=int(doc.tracks.size()),n=count+int(doc.groups.size());
    const int cols=std::max(5,int(r.w/119));
    const int visible=std::min(n,cols-3);
    const float w=std::min(164.f,r.w/std::max(6,visible+3));
    const float h=r.h-(n>visible?13:0);
    mixerScroll=clamp(mixerScroll,0,n-visible);
    for(int i=0;i<visible;++i){
        int idx=i+mixerScroll;
        if(idx<count){
            auto& t=doc.tracks[idx];
            strip(r.sub(w*i,0,w-5,h),t,&t,colors[t.color%8]);
        }else strip(r.sub(w*i,0,w-5,h),doc.groups[idx-count],nullptr,colors[(idx-count+3)%8]);
    }
    float right=r.right()-w*3;
    if(right-r.x-w*visible>=63){
        R add{r.x+visible*w,r.y,std::min(w-4,right-r.x-visible*w-5),h};
        box(add,pal.graph,6);
        if(hot(add)){outline(add,pal.border,6);pointer();}
        glyph(add,ic::Plus,pal.muted,23);
        if(hit(add))pop(menuTrack(),{add.x,mouse.y,add.w,1});
    }
    for(int k=0;k<2;++k)strip({right+w*k,r.y,w-5,h},doc.returns[auxPair+k],nullptr,returnColor(auxPair+k));
    strip({right+w*2,r.y,w,h},doc.master,nullptr,pal.mint);
    scrollbar(r.foot(7).left(r.w-w*3-5),mixerScroll,n,visible,true);
    scroll(r,mixerScroll,n,visible);
}
void Studio::strip(R r,Bus& b,Track* t,C col){
    bool master=b.id==doc.master.id,group=doc.group(b.id)!=nullptr;
    bool routable=t||group;
    bool tight=r.h<300,deep=r.h>428;
    box(r,master?blend(pal.head,col,.05f):pal.head,5);
    auto top=r.top(28);
    box(top,blend(pal.head,col,.18f),4);
    box(top.left(3),col,2);
    if(group)glyph(top.sub(3,0,24,top.h),ic::FolderTree,col,14);
    text(group?top.sub(28,0,top.w-34,top.h):top.pad(9,0),b.name,13.4f,col,Strong,Center);
    if(hit(top)){if(t)edit.track=t->id;focusBus(b.id,true);}
    if(context(top)&&t)trackMenu(t->id,mouse);
    if(context(top)&&group)groupMenu(b.id,mouse);
    if(hot(top))pointer();
    hint(top,b.name+tr(" · Открыть эффекты"," · Open rack"));
    auto main=r.pad(7,0);
    const float bh=tight?21:25;
    R fx{main.x,top.bottom()+5,main.w,bh};
    if(button(fx.left(fx.w-28),nullptr,"FX   "+std::to_string(b.fx.size()),Fill,tr("Открыть цепочку","Show rack"),12,col))focusBus(b.id,true);
    if(icon(fx.end(24),ic::Power,tr("Обход цепочки","Bypass rack"),false,b.bypass?pal.faint:col,14)){
        rememberChange(tr("Обход эффектов","Bypass rack"));b.bypass=!b.bypass;
    }
    auto control=[&](R row,const char* label,float& v,float min,float max,float def,C tint,const char* tip,bool* pre=nullptr){
        if(pre){
            auto mode=row.left(26).pad(0,1);
            if(button(mode,nullptr,*pre?string(label)+"↑":string(label),*pre?Active:Subtle,
                *pre?tr("До фейдера · нажмите для переключения","Pre-fader · click for post-fader"):
                tr("После фейдера · нажмите для переключения","Post-fader · click for pre-fader"),11.5f,tint)){
                rememberChange(tip);*pre=!*pre;
            }
        }else text(row.left(25),label,11.3f,pal.muted,Strong);
        auto slider=row.sub(30,0,row.w-34,row.h);
        fader(slider,v,valueParam(tip,min,max,def,.01f),tint,false);
        hint(slider,string(tip)+"   "+percent(reading(v)));
    };
    float dy=tight?17:22;
    R knob=fx.shift(0,bh+5).top(dy);
    if(routable){
        for(int k=0;k<2;++k){
            int index=auxPair+k;
            auto& send=b.sends[index];
            auto pos=knob.shift(0,k*dy);
            char label[]={char('A'+index),0};
            control(pos,label,send.amount,0,1,0,send.mute?pal.faint:returnColor(index),modRange(int(sendTarget(index))).title.get(),&send.pre);
            if(context(pos))openSends(b.id,index);
        }
    }else{
        auto label=b.fx.empty()?tr("Пусто","Empty"):b.fx.front().name();
        if(master){
            if(button(knob,ic::Grid2x2,tr("Посылы","Sends"),Subtle,tr("Матрица посылов · Ctrl Alt S","Send matrix · Ctrl Alt S"),12,pal.mint))openSends();
        }else{
            int index=doc.returnIndex(b.id);
            if(doc.returns.size()>2){
                int max=int(doc.returns.size())-2;
                bool first=index==auxPair;
                if(icon(first?knob.left(23):knob.end(23),first?ic::ChevronLeft:ic::ChevronRight,
                    tr("Сменить видимые посылы","Change visible sends"),false,col,14))
                    auxPair=first?(auxPair>0?auxPair-1:max):(auxPair<max?auxPair+1:0);
                if(button(first?knob.end(knob.w-24):knob.left(knob.w-24),nullptr,label,Subtle,
                    tr("Матрица посылов","Send matrix"),11.5f,col))openSends(0,index);
            }else if(button(knob,ic::Grid2x2,label,Subtle,tr("Матрица посылов","Send matrix"),12,col))openSends(0,index);
        }
        if(button(knob.shift(0,dy).top(dy-1),ic::Plus,{},Plain,tr("Добавить устройство","Add device"),13,pal.muted)){
            focusBus(b.id);effectsPage=0;show(Window::Effects);
        }
    }
    control(knob.shift(0,2*dy),"Pan",b.pan,-1,1,0,col,tr("Панорама","Pan"));
    if(deep)control(knob.shift(0,3*dy),"Wid",b.width,0,2,1,col,tr("Ширина","Width"));
    R switches=main.foot(bh+7).top(bh);
    float spacing=3;
    bool routeCue=t&&prefs.audio.dual();
    int n=(master?3:4)+(routeCue?1:0);
    float w=(switches.w-spacing*(n-1))/n;
    float x=main.x;
    auto btn=[&](const char* title,const char* tip,bool& flag,C color){
        if(button({x,switches.y,w,bh},nullptr,title,flag?Active:Fill,tip,12,flag?color:pal.muted)){
            rememberChange(tip);flag=!flag;
        }
        x+=w+spacing;
    };
    btn("M",tr("Заглушить","Mute"),b.mute,pal.red);
    if(!master)btn("S",routable?tr("Соло","Solo"):tr("Только возврат","Return solo"),b.solo,pal.gold);
    if(routeCue){
        bool on=std::find(monitor.pfl.begin(),monitor.pfl.end(),b.id)!=monitor.pfl.end();
        if(icon({x,switches.y,w,bh},ic::Headphones,tr("В наушники до фейдера · Shift добавляет","Pre-fader listen · Shift adds"),on,on?pal.mint:pal.muted,13))assignPFL(b.id);
        x+=w+spacing;
    }
    btn("Ø",tr("Инверсия полярности","Invert polarity"),b.invert,pal.accent);
    if(t){
        if(icon({x,switches.y,w,bh},ic::Snowflake,tr("Заморозить / разморозить","Freeze or unfreeze"),bool(t->frozen),t->frozen?pal.blue:pal.muted,14))toggleFreeze(t->id);
    }else btn("Σ",tr("Моно","Mono"),b.mono,pal.blue);
    R gain=switches.shift(0,-bh-5);
    field(gain,b.volume,volumeParam(),true,{},col);
    float y=knob.y+dy*(deep?4:3)+7.f;
    float height=gain.y-y-9;
    if(height>72){
        R a{main.x,y,main.w,23};
        if(master){
            if(button(a,ic::ArrowRightLeft,"A / B",Active,tr("Кроссфейдер · Ctrl Shift X","Crossfader · Ctrl Shift X"),12,pal.mint))showCross();
        }else crossAssign(a,b);
        height-=29;y+=29;
    }
    if(height>70){
        R out{main.x,y,main.w,24};
        if(routable){
            if(select(out,doc.bus(b.output)->name,tr("Выход канала","Channel output"),b.output?pal.accent:pal.text))
                outputMenu(b.id,out);
        }else if(button(out,master?ic::Network:ic::CornerDownRight,master?tr("Группы","Groups"):doc.master.name,Subtle,
                       tr("Показать маршрутизацию · F3","Show routing · F3"),12,pal.muted))openRoutes();
        height-=30;y+=30;
    }
    if(t&&height>148){
        R delay{main.x,y,main.w,23};
        if(button(delay,ic::Timer,fmt("%+.2f ms",t->trackDelay),t->trackDelay!=0?Active:Subtle,
                 tr("Сдвиг и выравнивание по фазе · Ctrl Shift F","Track delay and phase alignment · Ctrl Shift F"),11.5f))openPhase(t->id);
        height-=29;y+=29;
    }
    if(height<12)return;
    auto volume=volumeParam();
    R level{main.cx()-8,y,27,height};
    float center=level.cx();
    auto ticks=[&](float v){
        float sy=y+(1-volume.normalized(v))*height;
        line(center-20,sy,center-10,sy,pal.faint);
        text({main.x-2,sy-7,main.w*.27f,14},fmt("%+.0f",v),10.5f,pal.muted,Mono,Right);
    };
    if(height>115)for(float v:{12,0,-12,-24,-36,-48,-60,-72})ticks(v);
    else for(float v:{0,-24,-48})ticks(v);
    fader(level,b.volume,volume,col,true);hint(level,string(b.name)+"   "+dbText(reading(b.volume)));
    auto it=meters.channels.find(b.id);
    float value=it!=meters.channels.end()?it->second:-100;
    if(master){
        meter({main.right()-25,y,11,height},meters.peakL,meters.holdL,false);
        meter({main.right()-12,y,11,height},meters.peakR,meters.holdR,false);
    }else meter({main.right()-19,y,14,height},value,-99,false);
}
}

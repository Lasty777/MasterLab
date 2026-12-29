#include "studio.hpp"

namespace ml::ui {
C Studio::returnColor(int index)const{
    const C colors[]={pal.blue,pal.gold,pal.mint,pal.accent,rgb(0xf486ac),rgb(0x9edd92),
        rgb(0x80dae3),rgb(0xf89a76),rgb(0xa6a5ff),rgb(0xf2ce70),rgb(0xc891e8),rgb(0x95c6ee)};
    return colors[index%maxReturns];
}
void Studio::openSends(Id source,int index){
    if(!source){
        if(!doc.track(rackId)&&!doc.group(rackId))source=edit.track;
        else source=rackId;
    }
    if(!doc.track(source)&&!doc.group(source))source=!doc.tracks.empty()?doc.tracks.front().id:doc.groups.empty()?0:doc.groups.front().id;
    auxSource=source;
    if(index<0)index=doc.returnIndex(rackId);
    auxIndex=clamp(index<0?auxPair:index,0,int(doc.returns.size())-1);
    if(auto* t=doc.track(source))auxScroll=std::max(0,int(t-doc.tracks.data())-2);
    else if(auto* g=doc.group(source))auxScroll=std::max(0,int(doc.tracks.size())+int(g-doc.groups.data())-2);
    else auxScroll=0;
    show(Window::Sends);
}
void Studio::addReturnMenu(R pos){
    Choices list;
    for(auto type:{Fx::Count,Fx::Room,Fx::Delay,Fx::Echo,Fx::Chorus,Fx::Phaser,Fx::Comp,Fx::Saturate,Fx::Parallel,Fx::Spectral,Fx::Convolution}){
        if(type==Fx::Room||type==Fx::Comp)list.emplace_back();
        string title=type==Fx::Count?tr("Пустая цепочка","Empty rack"):device(type).name.get();
        list.emplace_back(title,[this,type]{
            if(doc.returns.size()>=maxReturns)return;
            rememberChange(tr("Добавить возврат","Add return"));
            doc.addReturn({},type);
            auxIndex=int(doc.returns.size())-1;auxPair=auxIndex-1;
        },type==Fx::Count?ic::Plus:ic::AudioWaveform);
    }
    popup(std::move(list),{pos.right()-248,pos.bottom()+5},248);
}
void Studio::removeReturn(Id id){
    if(doc.returnIndex(id)<2)return;
    ask(tr("Удалить возврат?","Remove return?"),doc.bus(id)->name+tr(" · Вместе с каналом будут удалены его эффекты и посылы к нему. Действие можно отменить.",
        " · Its devices and incoming sends will be removed. You can undo this action."),[this,id]{
        if(doc.returnIndex(id)>=2){
            rememberChange(tr("Удалить возврат","Remove return"));
            if(rackId==id)focusBus(doc.master.id);
            doc.removeReturn(id);envelopes.clear();
            auxIndex=std::min(auxIndex,int(doc.returns.size())-1);
            auxPair=std::min(auxPair,int(doc.returns.size())-2);
        }
        openSends(auxSource,auxIndex);
    },tr("Удалить","Remove"),[this]{openSends(auxSource,auxIndex);});
}
void Studio::renameReturn(Id id){
    if(auto* b=doc.bus(id)){
        returnTo=Window::Sends;
        prompt(tr("Название возврата","Return name"),b->name,[this,id](string v){
            if(auto* channel=doc.bus(id);channel&&!v.empty()){
                rememberChange(tr("Переименовать возврат","Rename return"));
                channel->name=std::move(v);
            }
        });
    }
}
void Studio::sendsPanel(R r){
    if(live&&!nextFocus&&ctrl&&(ImGui::IsKeyPressed(ImGuiKey_Z,false)||ImGui::IsKeyPressed(ImGuiKey_Y,false))){
        drag={};undo(shift||ImGui::IsKeyPressed(ImGuiKey_Y,false));return;
    }
    const int count=int(doc.returns.size()),channels=int(doc.tracks.size()),rows=channels+int(doc.groups.size());
    auto source=[&](int n)->Bus&{return n<channels?static_cast<Bus&>(doc.tracks[n]):doc.groups[n-channels];};
    if(!doc.track(auxSource)&&!doc.group(auxSource))auxSource=rows?source(0).id:0;
    auxIndex=clamp(auxIndex,0,count-1);
    auto top=r.top(34);
    bool playing=transport.playing();
    double nowAt=playing?transport.position():edit.cursor;
    if(button(top.left(110),playing?ic::Pause:ic::Play,playing?tr("Пауза","Pause"):tr("Старт","Play"),playing?Active:Fill,tr("Пробел","Space"))||
        (live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Space,false))){
        if(playing)pause();else play();
    }
    text(top.sub(127,0,125,34),timecode(nowAt),14,pal.mint,Mono);
    if(button(top.end(188),ic::Plus,tr("Добавить возврат","Add return"),count<maxReturns?Primary:Disabled,
            tr("До двенадцати возвратов на проект","Up to twelve returns per project"),13.5f))addReturnMenu(top.end(188));
    bool anySolo=std::any_of(doc.returns.begin(),doc.returns.end(),[](auto& b){return b.solo;});
    if(button(top.end(340).left(142),ic::Headphones,tr("Сбросить соло","Clear solos"),anySolo?Active:Disabled,
              tr("Снова слушать весь микс","Listen to the entire mix"),13,pal.gold)){
        rememberChange(tr("Сбросить соло возвратов","Clear return solos"));for(auto& b:doc.returns)b.solo=false;
    }
    bool soloReturn=anySolo;
    if(soloReturn)text(top.sub(256,0,top.w-610,34),tr("Слышны только выбранные возвраты","Only soloed returns are audible"),13.5f,pal.gold,Strong,Center);
    else text(top.sub(252,0,top.w-610,34),tr("Потяните уровень вверх или вниз. ПКМ отключает посыл.","Drag up or down for level. Right-click mutes a send."),13,pal.muted,Regular,Center);
    const float left=count>=10?160:196;
    auto grid=r.sub(0,51,r.w,r.h-219);
    auto header=grid.top(66);
    auto list=grid.foot(grid.h-header.h-4);
    int visible=std::max(1,int(list.h/35));
    const float height=std::min(48.f,list.h/std::min(visible,std::max(5,rows)));
    const float cw=(r.w-left-11)/count;
    auxScroll=clamp(auxScroll,0,std::max(0,rows-visible));
    auto choose=[&](int k){
        auxIndex=k;
        if(auxIndex<auxPair||auxIndex>auxPair+1)auxPair=clamp(auxIndex-auxIndex%2,0,count-2);
    };
    auto level=[&](R bar,Id id,C tint){
        box(bar,pal.base,2);
        auto it=meters.channels.find(id);if(it==meters.channels.end())return;
        if(auto v=clamp((it->second+60)/60.f,0.f,1.f);v>.015f)box(bar.left(bar.w*v),it->second>0?pal.red:tint,2);
    };
    auto switches=[&](R pos,Bus& b){
        float w=std::min((pos.w-4)*.5f,37.f);
        if(button({pos.cx()-w-2,pos.y,w,pos.h},nullptr,"M",b.mute?Active:Subtle,tr("Заглушить возврат","Mute return"),12,b.mute?pal.red:pal.muted)){
            rememberChange(tr("Заглушить возврат","Mute return"));b.mute=!b.mute;
        }
        if(button({pos.cx()+2,pos.y,w,pos.h},nullptr,"S",b.solo?Active:Subtle,tr("Только этот возврат · Shift добавляет","Solo return · Shift adds"),12,b.solo?pal.gold:pal.muted)){
            rememberChange(tr("Соло возврата","Solo return"));
            bool on=!b.solo;
            if(!shift)for(auto& x:doc.returns)x.solo=false;
            b.solo=on;
        }
    };
    text(header.left(left).sub(8,3,left-20,25),tr("ИСТОЧНИК","SOURCE"),12,pal.muted,Strong);
    text(header.left(left).sub(8,28,left-18,30),fmt(tr("%d кан.    %d / %d FX","%d ch.    %d / %d FX"),rows,count,maxReturns),12,pal.text,Mono);
    for(int k=0;k<count;++k){
        auto& b=doc.returns[k];
        R col=header.sub(left+k*cw,0,cw-4,header.h);
        auto tint=returnColor(k);
        box(col,blend(pal.head,tint,k==auxIndex?.18f:.055f),5);
        box(col.top(3),tint,2);
        R title=col.sub(0,4,col.w,30);
        string name=b.name;
        if(!name.starts_with(fmt("%c · ",'A'+k)))name=fmt("%c · ",'A'+k)+name;
        text(title.pad(5,0),name,12.7f,tint,Strong,Center);
        if(hot(title))pointer();
        hint(title,name+tr(" · Двойной щелчок открывает эффекты"," · Double-click opens the rack"));
        if(hit(title)){
            choose(k);
            if(dbl){close();focusBus(b.id,true);return;}
        }
        if(context(title)){choose(k);renameReturn(b.id);return;}
        switches(col.sub(4,34,col.w-8,23),b);
        level(col.foot(3).pad(5,0),b.id,tint);
    }
    if(!rows)text(list,tr("Добавьте аудиодорожку или инструмент в меню «Дорожки»","Add audio or an instrument from the Tracks menu"),16,pal.muted,Regular,Center);
    for(int y=0;y<visible&&y+auxScroll<rows;++y){
        int n=y+auxScroll;
        auto& b=source(n);
        R row=list.sub(0,y*height,r.w-11,height-3);
        C tint=n<channels?colors[doc.tracks[n].color%8]:colors[(n-channels+3)%8];
        bool selected=b.id==auxSource;
        auto title=row.left(left-5);
        box(title,blend(pal.head,tint,selected?.16f:.015f),4);
        box(title.left(3),tint,2);
        if(n<channels)text(title.left(38),fmt("%02d",n+1),12,tint,Mono,Center);
        else glyph(title.left(38),ic::FolderTree,tint,15);
        text(title.sub(37,-2,title.w-49,title.h),b.name,13,b.mute?pal.faint:pal.text,Strong);
        level(title.foot(4).top(2).pad(10,0),b.id,tint);
        if(hot(title))pointer();
        if(hit(title))auxSource=b.id;
        hint(title,b.name);
        for(int k=0;k<count;++k){
            auto& send=b.sends[k];auto col=returnColor(k);
            auto area=row.sub(left+k*cw,0,cw-4,row.h);
            auto target=sendTarget(k);
            auto* lane=b.lane(target);
            bool animated=lane&&lane->enabled&&!lane->points.empty();
            bool driven=b.macros.drives(int(target));
            if(hit(area)||context(area)){choose(k);auxSource=b.id;}
            bool current=auxSource==b.id&&k==auxIndex;
            auto id=controlId(area,b.id);
            if(context(area)){
                rememberChange(tr("Отключить посыл","Mute send"));
                send.mute=!send.mute;
            }
            if(hit(area)&&ctrl&&exact){
                exact(modRange(int(target)).title.get(),std::max(-72.f,toDb(send.amount)),[this,id=b.id,k](float v){
                    if(auto* bus=doc.bus(id);bus&&k<int(doc.returns.size())){
                        rememberChange(tr("Уровень посыла","Send level"));
                        bus->sends[k].amount=v<=-72?0:toGain(std::min(v,0.f));
                    }
                });
            }else if(hit(area)&&dbl){
                rememberChange(tr("Сбросить посыл","Reset send"));send.amount=0;
            }else if(hit(area)){
                startDrag(id,std::sqrt(send.amount),"Send");
            }else if(active(id)&&down&&live){
                float scale=shift?.00075f:.0065f;
                auto delta=ImGui::GetIO().MouseDelta;
                drag.current=clamp(drag.current+(delta.x-delta.y)*scale,0.f,1.f);
                if(std::abs(drag.current-drag.value)>.0001f||!drag.pending){
                    if(drag.pending){rememberChange(tr("Уровень посыла","Send level"));drag.pending=false;}
                    send.amount=drag.current*drag.current;
                    updateProject();
                }
            }
            if(hot(area)||active(id))pointer(ImGuiMouseCursor_ResizeNS);
            if(hot(area))hint(area,b.name+" → "+doc.returns[k].name+tr(" · Ctrl ввод в дБ · Shift точно · Двойной щелчок сбрасывает"," · Ctrl enters dB · Shift for fine · Double-click resets"));
            float value=animated?lane->at(nowAt,send.amount):send.amount;
            float t=std::sqrt(std::max(0.f,value));
            bool on=value>0||driven||animated;
            box(area,send.mute?pal.head:blend(pal.graph,col,(current?.12f:hot(area)?.085f:.015f)+(on?.05f+.085f*t:0)),4);
            auto mark=area.foot(7).top(3).pad(std::min(10.f,area.w*.09f),0);
            if(on){
                box(mark,blend(pal.base,col,.08f),2);
                if(t>.005f)box(mark.left(mark.w*t),send.mute?pal.faint:col,2);
            }
            bool wide=area.w>102;
            if(on){
                string db=value>.000025f?fmt(wide?"%.1f dB":"%.1f",toDb(value)):"—";
                text(area.sub(0,-2,area.w,area.h),db,area.w<74?11.2f:12.5f,send.mute?pal.faint:col,Mono,Center);
            }else if(!send.mute)text(area,"–",13,pal.border,Strong,Center);
            if(send.pre)text(area.sub(2,-2,wide?34:14,area.h),wide?"PRE":"P",wide?10.3f:9.f,pal.gold,Strong,Center);
            auto extra=area.end(wide?30:14).shift(-1,-2);
            if(send.mute)glyph(extra,ic::VolumeX,pal.red,wide?13:10);
            else if(animated||driven)glyph(extra,driven?ic::Waves:ic::Spline,col,wide?13:10);
            if(current)outline(area,col,4,1.35f);
        }
    }
    scrollbar(list.end(8).pad(0,2),auxScroll,rows,visible);
    if(!drag.key)scroll(list,auxScroll,rows,visible);
    auto& ret=doc.returns[auxIndex];
    auto tint=returnColor(auxIndex);
    auto bar=r.foot(149);
    R a=bar.left(std::round(bar.w*.61f)),b=bar.end(bar.w-a.w-12);
    box(a,pal.head,7);box(b,pal.head,7);
    a=a.pad(15,10);b=b.pad(15,10);
    if(auto* channel=doc.bus(auxSource);channel&&auxSource){
        auto& send=channel->sends[auxIndex];
        auto dest=sendTarget(auxIndex);
        auto title=a.top(28);
        glyph(title.left(18),ic::CornerDownRight,tint,16);
        text(title.sub(26,0,title.w-98,title.h),channel->name+"   →   "+ret.name,15,pal.ink,Strong);
        bool autoOn=channel->lane(dest)&&channel->lane(dest)->enabled&&!channel->lane(dest)->points.empty();
        if(button(title.end(61),ic::VolumeX,"M",send.mute?Active:Subtle,tr("Отключить посыл","Mute send"),13,send.mute?pal.red:pal.muted)){
            rememberChange(tr("Отключить посыл","Mute send"));send.mute=!send.mute;
        }
        auto middle=a.sub(0,39,a.w,35);
        text(middle.left(57),tr("Посыл","Send"),12.6f,autoOn?pal.gold:pal.muted,Strong);
        fader(middle.sub(63,0,a.w*.52f-152,middle.h),send.amount,modRange(int(dest)),tint,false);
        auto amount=middle.sub(a.w*.52f-80,0,81,35);
        if(button(amount,nullptr,send.amount>0?fmt("%.1f dB",toDb(send.amount)):"−∞ dB",Subtle,
           tr("Ввести уровень в дБ","Enter level in dB"),12.5f,tint)&&exact){
            exact(tr("Уровень, дБ","Level, dB"),std::max(-72.f,toDb(send.amount)),[this,id=channel->id,k=auxIndex](float v){
                if(auto* bus=doc.bus(id);bus&&k<int(doc.returns.size())){
                    rememberChange(tr("Уровень посыла","Send level"));
                    bus->sends[k].amount=v<=-72?0:toGain(std::min(v,0.f));
                }
            });
        }
        auto pan=middle.end(a.w*.45f);
        text(pan.left(44),"Pan",12.6f,pal.muted,Strong);
        fader(pan.sub(36,0,pan.w-99,pan.h),send.pan,modRange(1),tint,false);
        field(pan.end(56),send.pan,modRange(1),true,{},tint);
        auto bottom=a.foot(34);
        float w=std::round((bottom.w-18)*.25f);
        if(button(bottom.left(w),nullptr,tr("До фейдера","Pre-fader"),send.pre?Active:Fill,
                  tr("После эффектов, до фейдера и панорамы канала","After devices, before channel gain and pan"),12.8f,pal.gold)){
            if(!send.pre){rememberChange(tr("До фейдера","Pre-fader"));send.pre=true;}
        }
        if(button(bottom.sub(w+6,0,w,34),nullptr,tr("После фейдера","Post-fader"),!send.pre?Active:Fill,{},12.8f,tint)){
            if(send.pre){rememberChange(tr("После фейдера","Post-fader"));send.pre=false;}
        }
        if(button(bottom.sub(2*w+12,0,w,34),ic::Spline,tr("Автоматизация","Automation"),autoOn?Active:Fill,
           tr("Открыть кривую уровня посыла и MIDI Learn","Edit send level automation and MIDI Learn"),12.4f,autoOn?pal.gold:pal.text)){
            close();setAutomation(channel->id,{dest});return;
        }
        if(button(bottom.end(w),ic::Waves,tr("Модуляция","Modulation"),channel->macros.drives(int(dest))?Active:Fill,{},12.4f)){
            close();focusBus(channel->id);openMotion(int(dest));return;
        }
    }else text(a,tr("Добавьте источник для настройки посыла","Add a source to set up a send"),14,pal.muted,Regular,Center);
    auto title=b.top(28);
    text(title.left(title.w-82),ret.name,15,tint,Strong);
    if(icon(title.end(69).left(29),ic::Pencil,tr("Переименовать возврат","Rename return"),false,pal.text,15)){renameReturn(ret.id);return;}
    if(button(title.end(29),ic::Trash2,{},auxIndex>=2?Plain:Disabled,tr("Удалить возврат · A и B остаются в проекте","Remove return · A and B stay in the project"),13,pal.muted)){
        removeReturn(ret.id);return;
    }
    auto gain=b.sub(0,39,b.w,35);
    text(gain.left(71),tr("Возврат","Return"),12.6f,pal.muted,Strong);
    fader(gain.sub(75,0,gain.w-164,35),ret.volume,volumeParam(),tint,false);
    field(gain.end(79),ret.volume,volumeParam(),true,{},tint);
    auto foot=b.foot(34);
    if(button(foot.left(foot.w-138),ic::SlidersHorizontal,fmt(tr("Эффекты  ·  %d","Devices  ·  %d"),int(ret.fx.size())),Fill,
       tr("Открыть цепочку возврата","Open return rack"),13.4f,tint)){
        close();focusBus(ret.id,true);return;
    }
    if(button(foot.end(128),ic::Check,tr("Готово","Done"),Primary,{},13.6f))close();
}
}

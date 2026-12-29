#include "studio.hpp"
namespace ml::ui {
void Studio::sceneView(R r){
    if(doc.tracks.empty()){laneArea={};empty(r);return;}
    auto count=int(doc.tracks.size());
    const float sceneWidth=clamp(r.w*.173f,151.f,215.f);
    const int cols=std::max(1,int((r.w-sceneWidth)/151));
    const int rows=std::max(1,int((r.h-57)/48));
    const float w=(r.w-sceneWidth)/cols;
    laneArea={r.x+4,r.y+35,cols*w,rows*48};
    float side=laneArea.right()+5;
    if(hot(r)&&shift)scroll(r,sessionScroll,count,cols);
    else scroll(r,sceneScroll,64,rows);
    sessionScroll=clamp(sessionScroll,0,std::max(0,count-cols));
    sceneScroll=clamp(sceneScroll,0,64-rows);
    text({side+2,r.y,sceneWidth-14,35},tr("Запуск сцены","Scene launch"),13,pal.muted,Strong);
    auto slotColor=[&](Track& t){return colors[t.color%8];};
    for(int col=0;col<cols&&col+sessionScroll<count;++col){
        auto& t=doc.tracks[col+sessionScroll];
        const float x=laneArea.x+w*col;
        C color=slotColor(t);
        R head{x+2,r.y+4,w-4,27};
        box(head,t.id==edit.track?blend(pal.panel,color,.15f):pal.head,5);
        box(head.left(3).pad(0,4),color,2);
        text(head.sub(10,0,w-46,27),t.name,13.5f,color,Strong);
        if(hit(head.left(w-36))){
            edit.track=t.id;edit.clip=t.clips.empty()?0:t.clips.front().id;focusBus(t.id);
        }
        if(context(head))trackMenu(t.id,mouse);
        if(icon(head.end(29),ic::Square,tr("Остановить клипы дорожки","Stop track clips"),false,pal.muted,14))launch(0,t.id,true);
        for(int i=0;i<rows;++i){
            int scene=sceneScroll+i;
            auto* c=t.sceneAt(scene);
            R cell{x+2,laneArea.y+48*i+2,w-4,44};
            box(cell,pal.graph,5);
            if(!c){
                if(hot(cell)){
                    box(cell,pal.control,5);glyph(cell,ic::Plus,pal.muted,16);pointer();
                    if(pressed||rightClick){
                        Choices list;
                        list.emplace_back(tr("Импорт клипа","Import clip"),[this,id=t.id,scene]{
                            choose(Pick::Open,tr("Аудио, видео и MIDI","Audio, video or MIDI"),mediaFilter()+";mid;midi",prefs.mediaPath,false,
                                [this,id,scene](Files files){receive(files,id,0,scene);});
                        },ic::FilePlus);
                        list.emplace_back(tr("Новый MIDI-клип","New MIDI clip"),[this,id=t.id,scene]{
                            createMidi(id,0);if(auto* t=doc.track(id))if(auto* c=t->find(edit.clip)){c->sessionOnly=true;putOnScene(*t,*c,scene);}
                        },ic::Piano);
                        if(auto* clip=current();clip&&edit.track==t.id){
                            list.emplace_back(tr("Скопировать выделенный","Copy selected clip"),[this,id=t.id,scene]{
                                if(auto* t=doc.track(id))if(auto* c=t->find(edit.clip)){
                                    rememberChange(tr("Копия клипа","Copy clip"));auto copy=*c;
                                    copy.id=newId();copy.scene=scene;copy.sessionOnly=true;
                                    t->clips.push_back(std::move(copy));
                                }
                            },ic::Copy);
                        }
                        popup(std::move(list),mouse);
                    }
                }
                continue;
            }
            const Launch* event=nullptr;
            for(auto& launch:monitor.session)if(launch.track==t.id&&launch.clip==c->id&&launch.until>cursor){
                if(!event||launch.start<event->start)event=&launch;
            }
            bool pending=event&&event->start>cursor+.001;
            bool on=event&&!pending&&transport.playing();
            box(cell,blend(pal.panel,color,on?.39f:hot(cell)?.24f:.17f),5);
            if(c->id==edit.clip||on)outline(cell,alpha(color,on?255:125),5);
            R trigger=cell.left(35).inset(5);
            if(hot(trigger)||pending)box(trigger,alpha(color,pending?int(88+62*std::sin(clock*10)):58),4);
            float cx=trigger.cx(),cy=trigger.cy();
            if(on)box({cx-4.5,cy-4.5,9,9},color,1);
            else dl->AddTriangleFilled({cx-4,cy-6},{cx-4,cy+6},{cx+6,cy},color);
            text(cell.sub(36,3,w-48,21),c->name,13.5,pal.ink,Strong);
            string length=fmt("%g",std::round(doc.spanBeats(c->start,c->duration)*100)*.01);
            text(cell.sub(36,22,w-65,16),length+tr(" долей"," beats")+(c->midi?" · MIDI":""),11.5f,pal.muted);
            if(c->follow.kind!=FollowKind::Loop)glyph(cell.foot(23).end(28),ic::ChevronsRight,color,15);
            if(on){
                double total=c->midi?doc.spanBeats(c->start,c->duration):c->duration;
                double elapsed=c->midi?doc.between(event->start,cursor):cursor-event->start;
                float phase=total>.000001?float(std::fmod(std::max(0.,elapsed),total)/total):0;
                box(cell.foot(3).left(phase*cell.w),color,2);
            }
            if(hot(cell))pointer();
            if(hit(cell.left(35)))launch(scene,t.id,on);
            else if(hit(cell)){
                selectClip(c->id,dbl);
                if(!dbl){slotDrag=c->id;startDrag(789,0);}
            }
            if(context(cell)){
                selectClip(c->id);
                Choices v;
                v.emplace_back(tr("Запустить","Launch"),[this,scene,id=t.id]{launch(scene,id);},ic::Play);
                v.emplace_back(tr("Действие после запуска","Follow actions"),[this,scene,id=c->id]{configureFollow(scene,id);},ic::ChevronsRight);
                v.emplace_back(tr("Открыть редактор","Edit clip"),[this,id=c->id]{selectClip(id,true);},ic::Pencil);
                v.emplace_back(tr("Добавить в конец аранжировки","Append to arrangement"),[this,id=c->id]{
                    auto [t,c]=doc.find(id);if(!t||!c)return;
                    rememberChange(tr("Добавить в аранжировку","Append to arrangement"));
                    auto copy=*c;copy.sessionOnly=false;copy.scene=-1;copy.moveTo(t->end(),doc);copy.id=newId();t->clips.push_back(copy);fit();
                },ic::ListPlus);
                v.emplace_back(c->sessionOnly?tr("Поместить на таймлайн","Place on timeline"):tr("Оставить только в сценах","Keep in Session only"),
                    [this,id=c->id]{editClip(id,tr("Назначение клипа","Clip placement"),[](auto& c){c.sessionOnly=!c.sessionOnly;});},ic::Rows3);
                v.emplace_back(tr("Убрать из сцены","Clear slot"),[this,id=c->id]{
                    auto [t,c]=doc.find(id);if(!t||!c)return;rememberChange(tr("Очистить слот","Clear slot"));
                    if(c->sessionOnly)std::erase_if(t->clips,[id](auto& c){return c.id==id;});
                    else c->scene=-1;
                    normalizeSelection();
                },ic::X);
                popup(std::move(v),mouse);
            }
        }
    }
    for(int i=0;i<rows;++i){
        int scene=sceneScroll+i;
        auto& row=doc.scenes[scene];
        R b{side,laneArea.y+48*i+2,sceneWidth-21,44};
        R trigger=b.left(b.w-28);
        C tint=row.color<0?pal.accent:colors[row.color%8];
        bool active=false;
        for(auto& launch:monitor.session)if(!launch.stop&&launch.start<=cursor&&launch.until>cursor){
            auto* t=doc.track(launch.track);
            if(t)if(auto* c=t->find(launch.clip);c&&c->scene==scene){active=true;break;}
        }
        box(trigger,blend(pal.head,tint,active?.24f:hot(trigger)?.17f:.07f),5);
        if(active)outline(trigger,alpha(tint,145),5);
        glyph(trigger.left(28),ic::Play,tint,14);
        text(trigger.sub(28,0,trigger.w-32,trigger.h),row.name.empty()?fmt(tr("Сцена %02d","Scene %02d"),scene+1):row.name,13,tint,Strong);
        if(row.follow.kind!=FollowKind::Loop)box(trigger.foot(3).pad(5,0),tint,2);
        if(hot(trigger))pointer();
        hint(trigger,tr("Запустить сцену · Правая кнопка — действия","Launch scene · Right-click for actions"));
        if(hit(trigger))launch(scene);
        if(context(trigger)||icon(b.end(26),ic::Ellipsis,tr("Название, цвет и действия сцены","Scene name, color and actions"),false,pal.muted,15))sceneMenu(scene,mouse);
    }
    if(active(789)&&slotDrag&&laneArea.has(mouse)&&(std::abs(mouse.x-drag.from.x)>6||std::abs(mouse.y-drag.from.y)>6)){
        int column=clamp(int((mouse.x-laneArea.x)/w),0,cols-1),row=clamp(int((mouse.y-laneArea.y)/48),0,rows-1);
        if(column+sessionScroll<count){
            auto& target=doc.tracks[column+sessionScroll];int scene=sceneScroll+row;
            R cell=laneArea.sub(w*column+2,row*48+2,w-4,44);
            box(cell,alpha(pal.mint,35),5);outline(cell,pal.mint,5,2);
            pointer(ImGuiMouseCursor_ResizeAll);
            status=ctrl?tr("Копия клипа в сцене","Copy clip to slot"):tr("Перенос между ячейками · Ctrl — копия","Move between slots · Ctrl to copy");
            if(released)defer([this,id=slotDrag,t=target.id,scene,copy=ctrl]{moveSessionClip(id,t,scene,copy);});
        }
    }
    scrollbar({r.right()-7,laneArea.y,5,laneArea.h},sceneScroll,64,rows);
    scrollbar({laneArea.x,laneArea.bottom()+4,laneArea.w,5},sessionScroll,count,cols,true);
    if(r.bottom()-laneArea.bottom()>25){
        text({r.x+10,laneArea.bottom()+9,r.w-20,r.bottom()-laneArea.bottom()-9},
            recordingSession?tr("Запись сцен в аранжировку · F9 для завершения","Recording to arrangement · F9 to finish"):
            tr("F9 — записать запуск клипов в аранжировку   ·   Shift + колесо — дорожки   ·   Колесо — сцены","F9 to record launches to the arrangement   ·   Shift + wheel for tracks   ·   Wheel for scenes"),12,recordingSession?pal.red:pal.muted);
    }
}
void Studio::launch(int scene,Id id,bool halt){
    if(monitor.audition)pause();
    bool playing=transport.playing();
    if(!playing&&halt)return;
    const auto at=playing?transport.position():edit.cursor;
    double ahead=double(std::max(prefs.audio.periods*prefs.audio.block,transport.deviceBuffer()*2)+transport.latency())/doc.rate;
    double start=at;
    if(playing&&prefs.launchGrid>0){
        auto when=at+ahead+.016;
        if(prefs.launchGrid>=4){
            auto bar=doc.barAt(doc.quarter(doc.nextBar(when,true)));
            auto n=prefs.launchGrid/4;
            start=doc.atBar((bar.bar+n-1)/n*n);
        }else start=doc.snapTime(when,1./prefs.launchGrid,true);
    }
    if(id)if(auto* t=doc.track(id);t&&t->frozen){message(tr("Сначала разморозьте дорожку","Unfreeze the track first"));return;}
    if(!scenePlan.start(doc,scene,id,halt,start,at,monitor.session,recordingSession?&sessionLog:nullptr))return;
    scenePlan.advance(doc,at,at+ahead+.42,monitor.session,recordingSession?&sessionLog:nullptr);
    if(!playing||!liveRun){edit.cursor=at;play(true);}
    else publish(true);
}
void Studio::arrangementReturn(){
    if(recordingSession)printPerformance();
    bool playing=transport.playing();
    if(playing)edit.cursor=std::min(doc.duration(),transport.position());
    monitor.session.clear();scenePlan.clear();liveRun=false;graphDirty=true;
    if(playing&&doc.duration()>0)play(false);else stop();
}
void Studio::printScene(int scene){
    double at=doc.duration();
    bool first=true;
    for(auto& t:doc.tracks)if(auto* c=t.sceneAt(scene);c&&!t.frozen){
        if(first){rememberChange(tr("Сцена в аранжировку","Append scene"));first=false;}
        auto copy=*c;copy.moveTo(at,doc);copy.scene=-1;copy.id=newId();copy.sessionOnly=false;
        for(auto& n:copy.notes.edit())n.id=newId();
        t.clips.push_back(copy);
    }
    if(!first){fit();message(tr("Сцена добавлена в конец проекта","Scene appended to arrangement"));}
}
void Studio::printPerformance(){
    double end=transport.position(),origin=doc.duration(),length=end-sessionStart;
    recordingSession=false;
    if(sessionLog.empty()||length<.001){sessionLog.clear();return;}
    bool changed=false;int count=0;
    for(auto& e:sessionLog){
        auto [t,c]=doc.find(e.clip);if(!c||!t||e.stop||c->duration<.001)continue;
        auto original=*c;
        double until=std::min(end,e.until);
        double beats=doc.spanBeats(original.start,original.duration);
        double cycles=original.midi?doc.between(e.start,sessionStart)/beats:(sessionStart-e.start)/original.duration;
        auto edge=[&](int64_t n){return original.midi?doc.advance(e.start,n*beats):e.start+n*original.duration;};
        for(auto pass=std::max<int64_t>(0,int64_t(std::floor(cycles)));count<10000;++pass){
            double at=edge(pass);if(at>=until-.0001)break;
            double lo=std::max(at,sessionStart),hi=std::min(edge(pass+1),until);
            if(hi-lo<.0001)continue;
            if(!changed){rememberChange(tr("Запись сцен","Record session"));changed=true;}
            auto local=[&](double s){
                return original.midi?doc.advance(original.start,doc.between(at,s)):original.start+s-at;
            };
            auto copy=original.section(local(lo),local(hi),doc);
            // Printing into the tail must retain the performance's wall time
            // even if the destination sits on a different tempo.
            double target=lo-sessionStart+origin;
            if(copy.midi&&doc.tempoMap){
                auto remap=[&](double q){return doc.spanBeats(target,doc.spanTime(lo,q));};
                for(auto& n:copy.notes.edit()){
                    double stop=remap(n.beat+n.length);
                    n.beat=remap(n.beat);n.length=stop-n.beat;
                }
                for(auto& [key,pts]:copy.controllers)for(auto& pt:pts.edit())pt.beat=remap(pt.beat);
                copy.duration=hi-lo;
            }
            copy.start=target;copy.scene=-1;copy.sessionOnly=false;
            t->clips.push_back(std::move(copy));++count;
        }
    }
    if(changed){
        for(auto& t:doc.tracks)t.sort();
        edit.a=origin;edit.b=origin+length;pauseAt=origin;session=false;fit();
        message(fmt(tr("Сцены записаны · %d клипов","Session recorded · %d clips"),count));
    }
    sessionLog.clear();
}
}

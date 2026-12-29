#include "studio.hpp"

namespace ml::ui {
void Studio::openPatterns(){
    if(recording()){message(tr("Сначала завершите запись","End recording first"),true);return;}
    if(transport.playing())pause();
    closeWriting();stopCue();
    Id from=current()?patterns::linked(doc,edit.track,*current()):0;
    Id pick=from?from:board.selected;
    board={};board.at=snap(cursor);
    if(!patterns::find(doc,pick))pick=doc.patterns.empty()?0:doc.patterns.front().id;
    patternSelect(pick);
    show(Window::Patterns);
}
void Studio::patternSelect(Id id){
    auto& d=board;
    d.page=d.scroll=d.stroke=d.row=0;
    d.selected=id;d.warning.clear();d.status.clear();
    d.refresh=true;d.changed=false;
    if(!id)stopCue();
}
void Studio::patternInfo(string notice){
    board.status=std::move(notice);board.warning.clear();board.until=clock+3.8;
}
bool Studio::patternAction(const std::function<void(Project&)>& action,string label,bool group){
    try{
        // Validate the entire operation, including frozen destinations, before
        // making a single undo entry. Per-stroke edits share that entry.
        Project next=doc;
        action(next);
        if(!group||!board.changed)rememberChange(std::move(label));else updateProject();
        doc=std::move(next);board.changed=group;board.refresh=true;
        board.warning.clear();board.status.clear();
        return true;
    }catch(const std::exception& e){board.warning=e.what();return false;}
}
void Studio::patternChange(Pattern x,bool group){
    patternAction([&](Project& p){patterns::store(p,std::move(x));},tr("Изменить паттерн","Edit pattern"),group);
}
void Studio::patternAdd(int kind,Id trackId,int key){
    auto& d=board;
    Id selected=d.selected;int index=0;
    if(!patternAction([&](Project& p){
        auto* src=patterns::find(p,selected);
        if(kind==5){selected=patterns::makeUnique(p,edit.clip);return;}
        Pattern x;x.color=int(p.patterns.size()%8);
        if(kind==3){
            auto [t,c]=p.find(edit.clip);
            if(!c||!c->midi)throw Error(tr("Выберите клип MIDI","Select a MIDI clip"));
            x=patterns::extract(p,t->id,*c,src?src->grid:4);x.color=t->color;
        }else if(kind==4&&src){
            x=*src;x.id=newId();x.color=(x.color+1)%8;x.name+=" · 2";
        }else if(kind==1||kind==2||kind==6){
            if(src)x=*src;
            index=int(x.rows.size());
            Track* t=p.track(trackId);
            if(!t){
                t=&p.addTrack(kind==1?tr("Ударные","Drums"):tr("Клавиши","Keys"));
                t->instrument=kind==1?Instrument::Drums:Instrument::Keys;
            }
            if(kind==1)patterns::kit(x,t->id);
            else if(kind==6){
                if(t->instrument==Instrument::Drums)patterns::kit(x,t->id);
                else for(auto& [pitch,pad]:t->pads)x.rows.push_back({t->id,pitch});
            }else x.rows.push_back({t->id,key});
        }
        selected=x.id;patterns::store(p,std::move(x));
    },tr("Паттерн","Pattern")))return;
    if(d.selected!=selected)patternSelect(selected);
    d.row=index;d.scroll=std::max(0,index-4);
    if(kind==3)patternInfo(tr("Копия нот по сетке. Клип остался без изменений","Grid copy of the notes. Source clip unchanged"));
    if(kind==5)patternInfo(tr("У выбранного повтора теперь своя версия","This repeat now has its own version"));
}
void Studio::patternDelete(){
    Id id=board.selected;
    if(!id)return;
    stopCue();
    ask(tr("Удалить паттерн из списка?","Remove pattern from the list?"),
        tr("Уже вставленные клипы останутся в проекте как независимые партии.",
           "Existing clips will stay in the project as independent parts."),[this,id]{
            if(patternAction([&](Project& p){patterns::remove(p,id);},tr("Удалить паттерн","Remove pattern")))
                patternSelect(doc.patterns.empty()?0:doc.patterns.front().id);
        },tr("Удалить","Remove"));
    returnTo=Window::Patterns;
}
void Studio::patternPlay(bool toggle){
    auto& d=board;
    if(toggle&&cuePlay){stopCue();return;}
    if(!toggle&&!cuePlay)return;
    auto* x=patterns::find(doc,d.selected);if(!x)return;
    try{
        auto p=patterns::audition(doc,*x,d.at);
        Monitor listen;
        listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
        transport.publish(p,listen);graphDirty=true;
        if(!cuePlay||!transport.playing()){
            pauseAt=edit.cursor;cuePlay=true;transport.play(d.at);
        }else if(transport.position()<d.at||transport.position()>=p.loopEnd)transport.seek(d.at);
        d.published=clock;d.refresh=false;d.warning.clear();
    }catch(const std::exception& e){stopCue();d.warning=e.what();}
}
void Studio::patternInsert(bool intoScene){
    auto& d=board;patterns::Placement result;
    if(!patternAction([&](Project& p){
        auto* x=patterns::find(p,d.selected);if(!x)throw Error(tr("Выберите паттерн","Choose a pattern"));
        int n=intoScene?patterns::freeScene(p,*x):-1;
        if(intoScene&&n<0)throw Error(tr("Освободите общую сцену","Free a common scene slot"));
        result=patterns::place(p,*x,d.at,intoScene?1:d.copies,d.links,n);
    },tr("Вставить паттерн","Insert pattern")))return;
    selectClip(result.clips.front());
    if(auto* t=track()){
        laneScroll=std::max(0,int(t-doc.tracks.data())-std::max(0,int(laneArea.h/laneH)-1));
        focusBus(t->id);
    }
    if(intoScene){
        patternInfo(fmt(tr("Сцена %02d   ·   Клипов %d","Scene %02d   ·   %d clips"),result.scene+1,int(result.clips.size())));
    }else{
        patternInfo(fmt(tr("Вставлено клипов   %d","Inserted clips   %d"),int(result.clips.size())));
        if(d.advance)d.at=result.end;
        cursor=edit.cursor=d.at;
        if(d.at>viewStart+span||d.at<viewStart)viewStart=std::max(0.,d.at-span*.76);
    }
}
}

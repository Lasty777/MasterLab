#include "studio.hpp"

namespace ml::ui {
void Studio::openMedia(){
    if(recording()){message(tr("Сначала завершите запись","End recording first"),true);return;}
    if(transport.playing())pause();
    closeWriting();catalog.player.stop();catalog.requestPlay=false;
    auto* c=current();
    auto key=c&&!c->src?media::Key{c->file,c->stream}:media::Key{};
    job(tr("Проверяю связи в проекте","Checking project references"),[this,p=doc,key,serial=revision](const Progress& cb){
        MediaBrowser draft;draft.serial=serial;
        draft.rows=media::inventory(p);
        for(int i=0;i<int(draft.rows.size());++i){
            auto& m=draft.rows[i];
            draft.missing+=m.missing;draft.changed+=m.changed;draft.uses+=m.uses;
            if(m.key==key)draft.selected=i;
        }
        progress(cb,1.f);
        return [this,d=std::move(draft)]()mutable{
            d.lastFolder=document.empty()?prefs.mediaPath:document.parent_path();
            filesView=std::move(d);
            show(Window::Media);
        };
    });
}
void Studio::mediaChoose(Path file,int stream){
    auto& d=filesView;
    if(d.visible.empty()||d.selected<0||d.selected>=int(d.rows.size()))return;
    stopCue();
    auto& item=d.rows[d.selected];
    if(file.empty()){
        choose(Pick::Open,tr("Укажите замену","Choose replacement"),item.key.cover?"jpg;jpeg;png":mediaFilter(),
            d.lastFolder,false,[this,stream](Files f){mediaChoose(f.front(),stream);});
        return;
    }
    auto work=std::move(d);
    job(tr("Сравниваю файлы","Comparing files"),[this,d=std::move(work),file,stream](const Progress& cb)mutable->Action{
        try{
            auto& m=d.rows.at(d.selected);
            auto choice=media::preview(m,file,paths,stream,cb);
            d.after=true;d.position=0;d.summary.clear();
            d.lastFolder=choice.to.file.parent_path();d.refresh=true;
            d.plan.insert_or_assign(m.key,std::move(choice));
        }catch(const Cancelled&){}
        catch(const std::exception& e){d.summary=e.what();}
        return [this,d=std::move(d)]()mutable{filesView=std::move(d);show(Window::Media);};
    });
}
void Studio::mediaScan(Path folder){
    auto& d=filesView;stopCue();
    if(folder.empty()){
        choose(Pick::Folder,tr("Поиск в папке и подпапках","Search folder and subfolders"),"",d.lastFolder,false,
            [this](Files files){mediaScan(files.front());});
        return;
    }
    auto work=std::move(d);
    job(tr("Ищу исходники и сверяю звук","Searching and comparing media"),[this,d=std::move(work),folder](const Progress& cb)mutable->Action{
        try{
            auto scan=media::locate(d.rows,folder,paths,true,cb);
            d.summary=fmt(tr("Проверено %d   ·   Совпадений %d","Checked %d   ·   Matched %d"),scan.read,int(scan.verified.size()));
            if(scan.errors)d.summary+=fmt(tr("   ·   Ошибок %d","   ·   Errors %d"),scan.errors);
            if(scan.truncated)d.summary+=tr("   ·   Достигнут лимит. Выберите подпапку","   ·   Search limit reached. Choose a subfolder");
            d.lastFolder=folder;d.possible=std::move(scan.possible);
            d.plan.merge(scan.verified);
            d.refresh=true;d.after=true;d.position=0;
        }catch(const Cancelled&){}
        catch(const std::exception& e){d.summary=e.what();}
        return [this,d=std::move(d)]()mutable{filesView=std::move(d);show(Window::Media);};
    });
}
void Studio::mediaPreview(bool after){
    auto& d=filesView;
    if(d.visible.empty())return;
    auto& m=d.rows.at(d.selected);
    auto src=m.src;
    if(after){
        auto it=d.plan.find(m.key);
        if(it==d.plan.end())return;
        src=it->second.src;
    }
    if(!src)return;
    d.position=clamp(d.position,0.,std::max(0.,src->duration()-.001));
    d.after=after;
    if(cuePlay)stopCue();
    Project p;p.master.fx.clear();p.rate=doc.rate;
    auto& t=p.addTrack("Preview");
    t.clips.push_back(Clip::audio(src));
    t.volume=std::min(-4.f,-2.f-toDb(src->peak));
    Monitor listen;
    listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
    transport.publish(p,listen);graphDirty=true;
    pauseAt=edit.cursor;cuePlay=true;transport.play(d.position);wasPlaying=true;
}
void Studio::mediaApprove(){
    auto& d=filesView;
    if(d.plan.empty())return;
    stopCue();
    string caution;
    for(auto& [key,v]:d.plan)if(!v.verified){
        if(caution.size()<12000)caution+=utf8(key.file.filename())+"  →  "+utf8(v.to.file.filename())+"\n";
    }
    if(caution.empty()){mediaCommit();return;}
    ask(tr("Подтвердите замены","Review replacements"),
        tr("У этих файлов отличается содержимое или нет данных для сравнения. Все связанные клипы и инструменты будут использовать новые файлы.\n\n",
           "These files have different content or no saved fingerprint. All linked clips and instruments will use the new sources.\n\n")+caution,
        [this]{mediaCommit();},tr("Заменить","Replace"),{},tr("Вернуться","Back"));
    returnTo=Window::Media;
}
void Studio::mediaCommit(){
    auto& d=filesView;
    if(d.plan.empty())return;
    if(d.serial!=revision){message(tr("Проект изменился. Откройте список заново","Project changed. Reopen this panel"),true);return;}
    int n=int(d.plan.size());
    try{
        auto copy=media::linked(doc,d.plan);
        rememberChange(tr("Замена исходников","Relink media"));
        doc=std::move(copy);
    }catch(const std::exception& e){d.summary=e.what();return;}
    close();waves.clear();miniatures.clear();syncReference();graphDirty=true;
    message(fmt(tr("Заменено файлов  %d   ·   Ctrl + Z для отмены","Relinked %d files   ·   Ctrl + Z to undo"),n));
}
}

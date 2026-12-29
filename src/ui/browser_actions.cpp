#include "studio.hpp"
#include "audio/instruments.hpp"

namespace ml::ui {
void Studio::toggleBrowser(){
    browser=!browser;
    if(browser){
        if(!browserPage&&currentFolder.empty())browse({});
        else libraryRefresh();
    }else{
        catalog.player.stop();catalog.reader.cancelPreview();catalog.reader.cancelScan();
        catalog.requestPlay=catalog.keyFocus=false;catalog.info={};previewFile.clear();
    }
}
void Studio::browse(Path folder){
    browser=true;
    if(folder.empty())folder=prefs.mediaPath;
    if(folder.empty()){
        if(auto* music=SDL_GetUserFolder(SDL_FOLDER_MUSIC))folder=path(music);
        else if(auto* home=SDL_GetUserFolder(SDL_FOLDER_HOME))folder=path(home);
    }
    if(folder.empty())folder=fs::current_path();
    folder=folder.lexically_normal();
    if(folder!=currentFolder&&!currentFolder.empty()){
        auto& history=catalog.back;
        history.push_back(currentFolder);
        if(history.size()>40)history.erase(history.begin());
        catalog.forward.clear();
    }
    currentFolder=folder;
    catalog.deep=false;
    libraryPage(0);
}
void Studio::folderHistory(int direction){
    auto& from=direction<0?catalog.back:catalog.forward;
    auto& to=direction<0?catalog.forward:catalog.back;
    if(from.empty())return;
    if(!currentFolder.empty())to.push_back(currentFolder);
    currentFolder=from.back();from.pop_back();catalog.deep=false;libraryPage(0);
}
void Studio::libraryPage(int page){
    browserPage=page;
    browserSearch[0]=0;catalog.kind=catalog.color=0;
    catalog.selected.clear();catalog.keyFocus=false;
    libraryRefresh();
}
void Studio::libraryDevices(bool marked){
    auto add=[&](LibraryItem item){
        if(!marked||prefs.browser.find(item.key()))listing.push_back(std::move(item));
    };
    for(int i=0;i<int(Fx::Plugin);++i){
        auto& d=device(Fx(i));
        add({{},d.name.get(),MediaKind::Device,i,string(english?d.name.ru:d.name.en)+" · "+d.summary.get()});
    }
    for(int i=0;i<int(prefs.plugins.size());++i){
        auto& p=prefs.plugins[i];
        add({p.file,p.name,MediaKind::Plugin,i,p.vendor+" · "+p.label()});
    }
    for(int i=0;i<int(synth::patches().size());++i){
        auto& name=synth::patches()[i];
        add({{},name.get(),MediaKind::Patch,i,string("Poly · ")+(english?name.ru:name.en)});
    }
}
void Studio::libraryRefresh(){
    catalog.reader.cancelScan();
    listing.clear();catalog.visible.clear();
    catalog.notice.clear();catalog.limited=false;catalog.dirty=true;
    catalog.pos=-1;catalog.dragged=-1;browserScroll=0;
    if(browserPage==0){
        if(currentFolder.empty()){browse({});return;}
        catalog.reader.scan(currentFolder,catalog.deep);
    }else if(browserPage==1)catalog.reader.favorites(prefs.browser);
    else if(browserPage==2)libraryDevices(false);
    else if(browserPage==3){
        std::set<Path> seen;
        auto add=[&](const Path& f,string_view detail){
            if(f.empty()||!seen.insert(f).second)return;
            listing.push_back({f,utf8(f.filename()),mediaKind(f),-1,string(detail)});
        };
        for(auto& t:doc.tracks){
            for(auto& c:t.clips)if(!c.midi)add(c.file,t.name);
            for(auto& c:t.takes)if(!c.midi)add(c.file,t.name);
            add(t.sampleFile,t.name);add(t.frozenFile,t.name);
            for(auto& [key,pad]:t.pads)add(pad.file,t.name);
            for(auto& layer:t.layers)add(layer.file,t.name);
        }
        for(auto& r:doc.references)add(r.file,tr("Референс","Reference"));
        catalog.measuredVersion=revision;
    }else{
        for(auto& f:prefs.recent)listing.push_back({f,utf8(f.filename()),MediaKind::Project,-1,utf8(f.parent_path())});
    }
}
void Studio::refreshSearch(){
    catalog.search=browserSearch;
    catalog.visible=searchMedia(listing,prefs.browser,catalog.search,catalog.kind,catalog.color);
    catalog.pos=-1;
    if(!catalog.selected.empty())for(int i=0;i<int(catalog.visible.size());++i)
        if(listing[catalog.visible[i]].key()==catalog.selected){catalog.pos=i;break;}
    browserScroll=0;catalog.dirty=false;
}
void Studio::browserTick(){
    if(!browser)return;
    auto& c=catalog;
    if(pressed&&!c.rect.has(mouse))c.keyFocus=false;
    if(recording()||modal!=Window::None||picker){
        c.requestPlay=false;if(c.player.active())c.player.stop();
    }
    if(auto batch=c.reader.catalog()){
        listing=std::move(batch->files);
        c.notice=std::move(batch->error);c.limited=batch->limited;
        if(browserPage==1)libraryDevices(true);
        c.dirty=true;
    }
    if(browserPage==3&&c.measuredVersion!=revision&&!down)libraryRefresh();
    if(auto info=c.reader.media()){
        c.info=std::move(*info);
        if(c.info.src&&c.requestPlay&&c.info.file==previewFile){
            c.requestPlay=false;
            previewAt(c.start);
        }
    }
    if(c.player.active()){
        float speed=c.sync&&c.info.bpm>0?float(doc.tempoAt(cursor)/c.info.bpm):1.f;
        c.player.update(monitor.mute?0:toGain(prefs.browser.volume+(monitor.dim?-18:0)),prefs.browser.repeat,speed);
    }
}
void Studio::previewAt(double time){
    auto& c=catalog;
    if(!c.info.src||recording())return;
    c.start=clamp(time,0.,c.info.src->duration());
    c.player.play(c.info.src,prefs.audio,monitor.mute?0:toGain(prefs.browser.volume+(monitor.dim?-18:0)),c.start,prefs.browser.repeat);
}
void Studio::previewAudio(const Path& file,bool play){
    auto& c=catalog;
    if(recording())return;
    if(file==previewFile&&c.info.src){
        if(play){
            if(c.player.active())c.player.stop();
            else previewAt(c.start);
        }
        return;
    }
    c.player.stop();c.reader.cancelPreview();
    c.info={};previewFile=file;c.start=0;c.sync=false;
    if(!prefs.videoImport&&isVideo(file)){
        c.info.error=tr("Импорт видео отключён","Video import disabled");return;
    }
    c.requestPlay=play;
    c.reader.preview(paths,file);
}
void Studio::librarySelect(int row,bool play){
    auto& c=catalog;
    if(row<0||row>=int(c.visible.size()))return;
    auto& item=listing[c.visible[row]];
    c.keyFocus=true;c.selected=item.key();c.pos=row;
    if(item.playable())previewAudio(item.file,play);
    else{
        c.requestPlay=false;c.player.stop();c.reader.cancelPreview();previewFile.clear();c.info={};
    }
}
void Studio::browserKeys(){
    auto& c=catalog;
    if(c.visible.empty())return;
    namespace I=ImGui;
    if(I::IsKeyPressed(ImGuiKey_Space)){
        if(c.info.src){if(c.player.active())c.player.stop();else previewAt(c.start);}
        else if(c.reader.loading())c.requestPlay=!c.requestPlay;
        return;
    }
    if(I::IsKeyPressed(ImGuiKey_Enter)){
        if(c.pos>=0&&c.pos<int(c.visible.size()))libraryOpen(listing[c.visible[c.pos]]);
        return;
    }
    int row=clamp(c.pos+(I::IsKeyPressed(ImGuiKey_DownArrow)?1:-1),0,int(c.visible.size())-1);
    librarySelect(row,prefs.browser.autoplay);
    int rows=std::max(1,int((c.rect.h-321)/28));
    browserScroll=clamp(browserScroll,row-rows+1,row);
}
void Studio::libraryOpen(LibraryItem item,Id onto,double where,int scene){
    catalog.player.stop();catalog.requestPlay=false;
    catalog.keyFocus=false;
    if(item.kind==MediaKind::Folder){browse(item.file);return;}
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    if(item.device()||item.kind==MediaKind::Rack){
        if(onto&&doc.bus(onto))focusBus(onto,true);
        if(item.kind==MediaKind::Patch){
            if(!openInstrument(Fx::Poly,onto?onto:doc.track(bus().id)?bus().id:0))return;
            if(auto* fx=effect();fx&&fx->type==Fx::Poly){
                rememberChange(item.name);synth::load(*fx,item.index);
            }
        }else if(item.kind==MediaKind::Device){
            auto kind=Fx(item.index);
            if(kind==Fx::Poly||kind==Fx::Arp)openInstrument(kind,onto?onto:doc.track(bus().id)?bus().id:0);
            else insertFx(Slot(kind));
        }else if(item.kind==MediaKind::Plugin){
            if(item.index<int(prefs.plugins.size())&&item.index>=0&&prefs.plugins[item.index].file==item.file)addPlugin(prefs.plugins[item.index]);
            else libraryRefresh();
        }else loadRack(item.file);
        return;
    }
    if(!item.file.empty())receive({item.file},onto,where,scene);
}
void Studio::libraryFavorites(const LibraryItem& item,V where){
    auto key=item.key();
    auto& favorites=prefs.browser;
    auto* mark=favorites.find(key);
    Choices options;
    auto update=[this,key](int color,string labels){
        prefs.browser.assign(key,color,std::move(labels));
        if(browserPage==1)libraryRefresh();else catalog.dirty=true;
    };
    auto tags=mark?mark->tags:string{};
    for(int j=1;j<=8;++j){
        options.emplace_back(favorites.colorName(j),[update,j,tags]{update(j,tags);},ic::CircleDot,"",mark&&mark->color==j,false,colors[j-1]);
    }
    options.emplace_back();
    options.emplace_back(tr("Метки для поиска…","Edit search tags…"),[this,update,tags,color=mark?mark->color:1]{
        prompt(tr("Метки для поиска","Search tags"),tags,[update,color](string value){update(color,value);},
            tr("Через пробел. Файл останется на своём месте.","Separate tags with spaces. The file stays in place."));
    },ic::Tags);
    if(mark)options.emplace_back(tr("Убрать из избранного","Remove from favorites"),[update]{update(0,{});},ic::StarOff,"",false,false,pal.red);
    popup(std::move(options),where,220);
}
void Studio::libraryMenu(const LibraryItem& item){
    Choices choices;
    auto folder=item.kind==MediaKind::Folder;
    choices.emplace_back(folder?tr("Открыть папку","Open folder"):item.kind==MediaKind::Project?tr("Открыть проект","Open project"):tr("Добавить","Add"),
        [this,item]{libraryOpen(item);},folder?ic::FolderOpen:ic::Plus,"Enter");
    if(item.playable()){
        choices.emplace_back(tr("Прослушать","Preview"),[this,item]{previewAudio(item.file,true);},ic::Headphones,"Space");
        if(auto* t=track();t&&!t->frozen){
            choices.emplace_back(tr("На дорожку у курсора","Insert on track at cursor"),[this,item]{libraryOpen(item,edit.track,snap(cursor));},ic::AudioLines);
            choices.emplace_back(tr("Загрузить в сэмплер","Load in sampler"),[this,item]{loadPads({item.file},edit.track,-1);},ic::Piano);
        }
        choices.emplace_back(tr("Добавить в референсы","Add to references"),[this,item]{importReferences({item.file});},ic::ChartArea);
        choices.emplace_back(tr("Добавить в автомикс","Add to AutoMix"),[this,item]{if(recording())return;if(transport.playing())pause();djFiles({item.file});},ic::Disc3);
    }
    choices.emplace_back();
    choices.emplace_back(tr("Избранное и метки","Favorites and tags"),[this,item]{libraryFavorites(item,mouse);},ic::Star,"›");
    if(!item.file.empty()&&!item.device()){
        choices.emplace_back(tr("Перейти к папке","Browse parent folder"),[this,item]{browse(item.file.parent_path());},ic::FolderSearch);
        choices.emplace_back(tr("Копировать путь","Copy path"),[item]{SDL_SetClipboardText(utf8(item.file).c_str());},ic::Copy);
    }
    popup(std::move(choices),mouse,232);
}
}

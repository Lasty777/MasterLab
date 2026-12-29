#include "studio.hpp"

namespace ml::ui {
namespace {
constexpr Text tabs[]={{"Файлы","Files"},{"Избранное","Favorites"},{"Устройства","Devices"},{"Медиа проекта","Project media"},{"Недавние","Recent projects"}};
constexpr const char* tabIcons[]={ic::FolderOpen,ic::Star,ic::Blocks,ic::AudioLines,ic::History};
const char* typeIcon(MediaKind kind){
    switch(kind){
    case MediaKind::Folder:return ic::Folder;
    case MediaKind::Audio:return ic::AudioLines;
    case MediaKind::Video:return ic::Film;
    case MediaKind::Midi:return ic::Piano;
    case MediaKind::Rack:return ic::Layers;
    case MediaKind::Project:return ic::FileAudio;
    case MediaKind::Device:return ic::SlidersHorizontal;
    case MediaKind::Plugin:return ic::Plug;
    case MediaKind::Patch:return ic::Waves;
    default:return ic::File;
    }
}
const char* kindName(int i){
    constexpr Text titles[]={{"Все","All"},{"Аудио","Audio"},{"Видео","Video"},{"MIDI","MIDI"},{"Проекты","Projects"},
                             {"Цепочки","Racks"},{"Эффекты","Devices"},{"VST","VST"},{"Тембры","Patches"}};
    return titles[clamp(i,0,8)].get();
}
}
void Studio::library(R r){
    auto& c=catalog;c.rect=r;
    auto& prefs=this->prefs.browser;
    panel(r);
    auto b=r.pad(9,0);
    R top=b.top(39);
    text(top.left(top.w-87),tabs[browserPage].get(),15,pal.ink,Strong);
    if(icon({top.right()-82,top.cy()-12,25,24},ic::RefreshCw,tr("Обновить список","Refresh"),false,pal.muted,14))libraryRefresh();
    if(icon({top.right()-54,top.cy()-12,25,24},ic::FolderSearch,tr("Выбрать папку","Select folder"),false,pal.muted,16)){
        choose(Pick::Folder,"","",currentFolder,false,[this](Files files){this->prefs.mediaPath=files.front();browse(files.front());});
    }
    if(icon({top.right()-26,top.cy()-12,25,24},ic::PanelLeftClose,tr("Скрыть библиотеку · B","Hide browser · B"),false,pal.muted,16))defer([this]{toggleBrowser();});
    R filter=b.sub(0,40,b.w,29);
    bool enter=entry(filter,"##browser",browserSearch,sizeof browserSearch,tr("Поиск по названию и меткам","Search names and tags"));
    if(browserSearch[0]&&icon(filter.end(26),ic::X,tr("Очистить поиск","Clear search"),false,pal.text,14))browserSearch[0]=0;
    R sections=b.sub(0,77,b.w,27);
    float w=(sections.w-12)/5;
    for(int i=0;i<5;++i){
        R a=sections.sub((w+3)*i,0,w,sections.h);
        if(button(a,tabIcons[i],{},browserPage==i?Active:Fill,tabs[i].get(),16))libraryPage(i);
    }
    float y=113;
    if(browserPage==0){
        R folder=b.sub(0,y,b.w,26);y+=33;
        auto nav=[&](int side,const char* sym,const char* title,bool enabled){
            return button(folder.sub(23.f*side,0,22,26),sym,{},enabled?Plain:Disabled,title,15);
        };
        if(nav(0,ic::ChevronLeft,tr("Назад","Back"),!c.back.empty()))folderHistory(-1);
        if(nav(1,ic::ChevronRight,tr("Вперёд","Forward"),!c.forward.empty()))folderHistory(1);
        if(nav(2,ic::ArrowUp,tr("На уровень выше","Parent folder"),!currentFolder.empty()))browse(currentFolder.parent_path());
        R address=folder.sub(70,0,folder.w-99,folder.h);
        auto name=currentFolder.filename().empty()?utf8(currentFolder):utf8(currentFolder.filename());
        if(select(address,name,utf8(currentFolder))){
            Choices list;
            auto place=[&](Path f,string label,const char* sym=ic::Folder){
                if(!f.empty())list.emplace_back(label,[this,f]{browse(f);},sym);
            };
            if(auto* home=SDL_GetUserFolder(SDL_FOLDER_HOME))place(path(home),tr("Домой","Home"),ic::House);
            if(auto* music=SDL_GetUserFolder(SDL_FOLDER_MUSIC))place(path(music),tr("Музыка","Music"),ic::Music);
            if(auto* desk=SDL_GetUserFolder(SDL_FOLDER_DESKTOP))place(path(desk),tr("Рабочий стол","Desktop"));
            if(auto* downloads=SDL_GetUserFolder(SDL_FOLDER_DOWNLOADS))place(path(downloads),tr("Загрузки","Downloads"),ic::Download);
            list.emplace_back();
            place(this->prefs.mediaPath,tr("Импорт","Imports"));
            place(paths.data/"Recordings",tr("Записи","Recordings"),ic::Mic);
            place(paths.data/"Presets",tr("Пресеты","Presets"),ic::Layers);
            place(paths.data/"Templates",tr("Шаблоны","Templates"),ic::LayoutTemplate);
            place(this->prefs.renderPath,tr("Экспорт","Exports"),ic::Upload);
            if(!document.empty())place(document.parent_path(),tr("Папка проекта","Project folder"));
            list.emplace_back();
            LibraryItem item{currentFolder,name,MediaKind::Folder};
            list.emplace_back(tr("Пометить эту папку","Mark this folder"),[this,item]{libraryFavorites(item,mouse);},ic::Star,"›");
            pop(std::move(list),address,199);
        }
        if(icon(folder.end(25),ic::FolderTree,tr("Искать также во вложенных папках","Include subfolders"),c.deep,pal.muted,16)){
            c.deep=!c.deep;libraryRefresh();
        }
    }
    R types=b.sub(0,y,b.w,24);y+=32;
    R kind=types.left(std::min(124.f,types.w*.48f));
    if(select(kind,kindName(c.kind),tr("Тип файла или устройства","File or device type"))){
        Choices options;
        for(int i=0;i<=8;++i){
            if(i&&((browserPage==0&&i>5)||(browserPage==2&&i<6)||(browserPage==3&&i>2)||(browserPage==4&&i!=4)))continue;
            options.emplace_back(kindName(i),[this,i]{catalog.kind=i;catalog.dirty=true;},i?typeIcon(MediaKind(i)):ic::ListFilter,"",c.kind==i);
        }
        pop(std::move(options),kind,167);
    }
    R label=types.end(types.w-kind.w-6);
    if(select(label,prefs.colorName(c.color),tr("Фильтр по коллекции","Filter by collection"),c.color?colors[c.color-1]:pal.text)){
        Choices rows;
        for(int i=0;i<=8;++i)rows.emplace_back(prefs.colorName(i),[this,i]{catalog.color=i;catalog.dirty=true;},
                i?ic::CircleDot:ic::ListFilter,"",c.color==i,false,i?colors[i-1]:0);
        if(c.color){
            rows.emplace_back();
            rows.emplace_back(tr("Название коллекции…","Rename collection…"),[this,i=c.color]{
                prompt(tr("Название коллекции","Collection name"),this->prefs.browser.names[i-1],
                      [this,i](string value){this->prefs.browser.names[i-1]=value;});
            },ic::Pencil);
        }
        pop(std::move(rows),label,207);
    }
    if(c.dirty||c.search!=browserSearch)refreshSearch();
    if(enter&&!c.visible.empty())librarySelect(0,prefs.autoplay);
    bool hasPreview=!previewFile.empty();
    R preview=b.foot(hasPreview?163.f:60.f);
    auto list=b.sub(0,y,b.w-4,preview.y-b.y-y-6);
    int rows=std::max(1,int(list.h/28));
    if(c.visible.empty()){
        string empty=c.reader.listing()?tr("Читаю папку…","Reading folder…"):!c.notice.empty()?c.notice:
            browserPage==1&&c.search.empty()?tr("Отметьте файлы звёздочкой","Star files to add favorites"):
            tr("Нет совпадений","No matches");
        glyph({list.cx()-20,list.cy()-42,40,40},c.reader.listing()?ic::FolderSearch:tabIcons[browserPage],pal.faint,24);
        text({list.x,list.cy()+1,list.w,25},empty,13,pal.muted,Strong,Center);
    }
    scroll(list,browserScroll,int(c.visible.size()),rows,3);
    for(int row=browserScroll;row<std::min(int(c.visible.size()),browserScroll+rows);++row){
        auto index=c.visible[row];
        auto& item=listing[index];
        R a=list.sub(0,(row-browserScroll)*28,list.w,26);
        bool selected=c.pos==row,hover=hot(a);
        C tint=item.kind==MediaKind::Folder?pal.gold:item.device()?pal.accent:pal.mint;
        if(hover||selected)box(a,selected?blend(pal.panel,pal.accent,.18f):pal.hot,4);
        auto btn=a.left(25);
        auto* mark=prefs.find(item.key());
        auto open=a.left(a.w-(hover||mark||selected?25:0));
        bool audio=item.playable(),listening=audio&&c.player.active()&&previewFile==item.file;
        if(audio&&(hover||listening||selected)){
            if(icon(btn,listening?ic::Square:ic::Play,tr("Прослушать · Пробел","Preview · Space"),false,listening?pal.mint:pal.text,13))
                librarySelect(row,true);
            open=open.end(open.w-25);
        }else glyph(btn,typeIcon(item.kind),tint,15);
        if(hover||mark||selected){
            R star=a.end(24);
            if(icon(star,ic::Star,tr("В избранное · правая кнопка для меток","Favorite · right-click for tags"),false,mark?colors[mark->color-1]:pal.faint,14)){
                prefs.assign(item.key(),mark?0:1);
                if(browserPage==1)defer([this]{libraryRefresh();});
                else c.dirty=true;
            }
            if(context(star))libraryFavorites(item,mouse);
        }
        text(a.sub(27,0,open.right()-a.x-28,a.h),item.name,13,selected?pal.ink:pal.text,selected?Strong:Regular);
        if(hot(open)){
            pointer();string description=item.device()?item.detail:utf8(item.file);
            if(auto* tag=prefs.find(item.key());tag&&!tag->tags.empty())description+="  ·  "+tag->tags;
            hint(open,description);status=description;
            if(context(open))libraryMenu(item);
            if(hit(open)){
                if(dbl){defer([this,item]{libraryOpen(item);});}
                else if(item.kind==MediaKind::Folder)defer([this,f=item.file]{browse(f);});
                else{
                    librarySelect(row,prefs.autoplay);
                    c.dragged=index;startDrag(639,float(index));
                }
            }
        }
    }
    scrollbar(list.end(4).shift(6),browserScroll,int(c.visible.size()),rows);
    if(hasPreview)libraryPreview(preview);
    else{
        box(preview.top(1),pal.line);
        text(preview.top(26),c.limited?tr("Уточните папку","Narrow your folder"):
             fmt(tr("Найдено · %d","Matches · %d"),int(c.visible.size())),12,pal.muted,Strong);
        bool valid=c.pos>=0&&c.pos<int(c.visible.size());
        if(valid){
            auto& item=listing[c.visible[c.pos]];
            if(button(preview.foot(34).top(27),ic::Plus,item.kind==MediaKind::Project?tr("Открыть","Open"):tr("Добавить","Add"),Active))
                defer([this,item]{libraryOpen(item);});
        }else text(preview.foot(37),tr("Двойной щелчок или перенос","Double-click or drag to add"),12.6f,pal.faint);
    }
}

void Studio::libraryPreview(R b){
    auto& c=catalog;
    auto& p=prefs.browser;
    auto& src=c.info.src;
    box(b.top(1),pal.line);
    auto top=b.top(33);
    text(top.left(top.w-52),utf8(previewFile.filename()),13,pal.ink,Strong);
    if(icon({top.right()-52,top.y+4,25,25},ic::Plus,tr("Добавить в проект","Add to project"),false,pal.accent,16))
        defer([this,f=previewFile]{libraryOpen({f,utf8(f.filename()),mediaKind(f)});});
    if(icon({top.right()-26,top.y+4,25,25},ic::X,tr("Закрыть прослушивание","Close preview"),false,pal.muted,15)){
        c.reader.cancelPreview();c.info={};c.player.stop();c.requestPlay=false;previewFile.clear();return;
    }
    R g=b.sub(0,33,b.w,48);
    bool active=c.player.active();
    double pos=active?c.player.position():c.start;
    box(g,pal.graph,4);outline(g,pal.line,4);
    if(src){
        R signal=g.pad(4,4);
        float base=signal.cy(),scale=signal.h*.5f/std::max(.08f,src->peak);
        int width=std::max(2,int(signal.w));
        float play=float(pos/src->duration())*width;
        line(signal.x,base,signal.right(),base,pal.border);
        for(int i=0;i<width;++i){
            auto peak=src->overview(src->count*i/width,src->count*(i+1)/width);
            float top=base-scale*peak.hi;
            box({signal.x+i,top,1,std::max(1.f,(peak.hi-peak.lo)*scale)},i<play?pal.accent:alpha(pal.mint,216));
        }
        if(hot(g)){
            pointer();auto target=signal.nx(mouse.x)*src->duration();
            hint(g,timecode(target));if(hit(g))previewAt(target);
        }
        box({signal.x+play,g.y+1,1.3f,g.h-2},pal.ink);
    }else if(c.reader.loading()){
        box(g.foot(3).left(c.reader.progress()*g.w),pal.mint,1);
        text(g,tr("Подготовка…","Loading…"),13,pal.muted,Strong,Center);
    }else{
        text(g.pad(6,0),c.info.error,12.5f,pal.red,Regular,Center);hint(g,c.info.error);
    }
    R meta=b.sub(0,83,b.w,21);
    if(src){
        string label=timecode(src->duration(),false);
        if(c.info.bpm>0)label+=fmt("    %.1f BPM",c.info.bpm);
        if(!c.info.key.empty())label+="    "+c.info.key;
        if(!c.info.measured)label+="   …";
        text(meta,label,12.2f,pal.text,Mono);
        string info=fmt("%d Hz   ·   %d ch   ·   %.1f dBFS",src->rate,src->channels,toDb(src->peak));
        if(c.info.loudness>-120)info+=fmt("    %.1f LUFS",c.info.loudness);
        hint(meta,info+tr(" · Оценка по первым 32 с"," · Estimates use the first 32 s"));
    }
    R row=b.sub(0,106,b.w,25);
    bool running=active||c.requestPlay;
    if(button(row.left(31),running?ic::Square:ic::Play,{},running?Active:Fill,tr("Прослушать · Пробел","Preview · Space"),14)){
        if(running){c.requestPlay=false;c.player.stop();}
        else if(src)previewAt(c.start);
        else if(c.reader.loading())c.requestPlay=true;
        c.keyFocus=true;
    }
    if(icon(row.sub(34,0,26,25),ic::Repeat2,tr("Повторять файл","Loop preview"),p.repeat))p.repeat=!p.repeat;
    auto autoPlay=row.sub(63,0,29,25);
    if(icon(autoPlay,ic::Headphones,tr("Прослушивать при выборе","Play on selection"),p.autoplay))p.autoplay=!p.autoplay;
    auto rate=row.end(row.w-96);
    bool sync=c.info.bpm>0&&doc.tempoAt(cursor)/c.info.bpm>=.5&&doc.tempoAt(cursor)/c.info.bpm<=2;
    if(!sync)c.sync=false;
    if(button(rate,ic::Magnet,c.sync?fmt("%.2f×",doc.tempoAt(cursor)/c.info.bpm):tr("В темп","Sync"),sync?(c.sync?Active:Fill):Disabled,
        tr("Скорость относительно BPM проекта. Меняется высота. Импорт остаётся исходным.","Match the project tempo by changing speed and pitch. Import keeps the original sound."),12))
        c.sync=!c.sync;
    auto volume=b.foot(29).top(23);
    glyph(volume.left(23),monitor.mute?ic::VolumeX:ic::Volume2,pal.muted,14);
    auto db=valueParam(tr("Уровень предпрослушивания","Preview level"),-48,0,-12,.5f,Unit::dB);
    fader(volume.sub(28,0,volume.w-106,23),p.volume,db,pal.mint,false,false);
    field(volume.end(70),p.volume,db,false,{},pal.mint);
}
void Studio::libraryDrop(){
    auto& c=catalog;
    if(!active(639)||c.dragged<0||c.dragged>=int(listing.size()))return;
    if(std::hypot(mouse.x-drag.from.x,mouse.y-drag.from.y)<5)return;
    if(c.rect.has(mouse)||mouse.x<0||mouse.x>W||mouse.y<0||mouse.y>H)return;
    auto& item=listing[c.dragged];
    bool device=item.device()||item.kind==MediaKind::Rack;
    Id onto=0;double at=0;int scene=-1;
    auto strip=laneArea;
    bool valid=over(strip)||device||doc.tracks.empty();
    C tint=device?pal.accent:pal.mint;
    if(over(strip)){
        if(session){
            float w=strip.w/std::max(1,int(strip.w/151));
            int i=sessionScroll+int((mouse.x-strip.x)/w);
            if(i>=0&&i<int(doc.tracks.size()))onto=doc.tracks[i].id;
            scene=clamp(sceneScroll+int((mouse.y-strip.y)/48),0,63);
            box(strip.sub((i-sessionScroll)*w,(scene-sceneScroll)*48,w,46),alpha(tint,65),5);
        }else{
            at=snap(atX(mouse.x));
            if(auto* t=underTrack(mouse.y)){
                onto=t->id;
                float y=strip.y+(int(t-doc.tracks.data())-laneScroll)*laneH;
                auto dest=R{strip.x,y,strip.w,std::min(laneH,strip.bottom()-y)};
                box(dest,alpha(tint,36));
                if(!device)box({xAt(at),y,2,dest.h},tint);
            }
        }
    }
    pointer(valid?ImGuiMouseCursor_Hand:ImGuiMouseCursor_NotAllowed);
    auto label=item.name;
    if(auto* t=doc.track(onto))label=t->name+"   ·   "+label;
    float w=clamp(width(label,13,Strong)+39,115.f,286.f);
    R tag{std::min(W-w-8,mouse.x+11),std::min(H-40,mouse.y+12),w,31};
    lift(tag,6);outline(tag,valid?tint:pal.faint,6);
    glyph(tag.left(31),typeIcon(item.kind),tint,15);
    text(tag.end(w-33),label,13,pal.ink,Strong);
    if(released&&valid){
        c.dragged=-1;
        defer([this,item,onto,at,scene]{libraryOpen(item,onto,at,scene);});
    }
}
}

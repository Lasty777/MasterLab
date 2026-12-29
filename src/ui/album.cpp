#include "studio.hpp"
namespace ml::ui {
void Studio::openAlbum(){
    if(recorder.active()||recordMidi||recordingSession){message(tr("Сначала завершите запись","Finish recording first"),true);return;}
    albumPage=doc.duration()>0?0:1;show(Window::Album);
}
void Studio::albumPanel(R b){
    if(tab(b.top(35).left(218),ic::ListMusic,tr("Метки и метаданные","Tracks and metadata"),albumPage==0))albumPage=0;
    if(tab(b.sub(222,0,222,35),ic::FolderPlus,tr("Собрать из файлов","Assemble from files"),albumPage==1))albumPage=1;
    if(tab(b.sub(448,0,157,35),doc.album.artwork?ic::FileImage:ic::ImagePlus,tr("Обложка","Artwork"),albumPage==2))albumPage=2;
    text(b.top(35).end(249),fmt(tr("Меток  %d     ·     %s","Markers  %d     ·     %s"),int(doc.markers.size()),timecode(doc.duration()).c_str()),13,pal.muted,Mono,Right);
    box(b.sub(0,35,b.w,1),pal.line);
    if(albumPage==1){montagePanel(b);return;}
    if(albumPage==2){artworkPanel(b);return;}
    auto& a=doc.album;
    auto editValue=[&](R r,string title,string& source,bool code=false,bool barcode=false,bool timeline=false){
        bool hovered=hot(r);
        box(r,hovered?pal.hot:timeline?pal.panel:pal.control,5);
        text(r.pad(10,0),source.empty()?"—":source,13.3f,source.empty()?pal.muted:pal.text,code||barcode?Mono:Regular);
        hint(r,title+"  ·  "+source);
        if(hovered)pointer();
        if(hit(r)){
            returnTo=Window::Album;
            prompt(title,source,[this,&source,code,barcode,title](string text){
                if(code)text=isrcCode(text);
                if(barcode)text=albumCode(text);
                if(text==source)return;
                rememberChange(title);source=std::move(text);
            });
        }
    };
    float x=0;
    auto meta=[&](const char* name,float w,string& value,bool code=false){
        text(b.sub(x,52,w,19),name,12.5f,pal.muted,Strong);
        editValue(b.sub(x,75,w,31),name,value,false,code);x+=w+9;
    };
    meta(tr("Альбом","Album"),215,a.title);meta(tr("Исполнитель","Album artist"),193,a.artist);
    meta(tr("Жанр","Genre"),144,a.genre);meta(tr("Дата","Date"),102,a.date);meta("UPC / EAN",b.w-x,a.barcode,true);
    auto table=b.sub(0,124,b.w,236);
    box(table,pal.graph,7);
    auto head=table.top(31);
    text(head.sub(12,0,32,31),"#",12,pal.faint,Mono);
    text(head.sub(48,0,110,31),tr("Начало","Start"),12.6f,pal.muted,Strong);
    text(head.sub(169,0,219,31),tr("Название","Title"),12.6f,pal.muted,Strong);
    text(head.sub(420,0,173,31),tr("Исполнитель","Artist"),12.6f,pal.muted,Strong);
    text(head.sub(629,0,107,31),"ISRC",12.6f,pal.muted,Strong);
    int total=int(doc.markers.size());
    scroll(table,albumScroll,total,6,2);
    for(int i=albumScroll;i<std::min(total,albumScroll+6);++i){
        auto r=table.sub(0,31+(i-albumScroll)*33,table.w-11,28);
        auto& m=doc.markers[i];
        text(r.sub(12,0,30,28),fmt("%02d",i+1),13,colors[i%8],Mono);
        if(button(r.sub(39,0,111,28),nullptr,timecode(m.time),Plain,tr("Изменить время метки","Edit marker time"),13,m.time<doc.duration()?pal.mint:pal.gold)){
            returnTo=Window::Album;
            prompt(tr("Начало в секундах","Marker position in seconds"),fmt("%.4f",m.time),[this,i](string s){
                std::replace(s.begin(),s.end(),',','.');
                auto v=std::stod(s);if(!std::isfinite(v))return;
                rememberChange(tr("Время метки","Marker position"));doc.markers[i].time=clamp(v,0.,doc.duration());
                std::stable_sort(doc.markers.begin(),doc.markers.end(),[](auto& a,auto& b){return a.time<b.time;});
            });
        }
        editValue(r.sub(158,0,244,28),tr("Название трека","Track title"),m.title,false,false,true);
        editValue(r.sub(409,0,201,28),tr("Исполнитель трека","Track artist"),m.artist,false,false,true);
        editValue(r.sub(617,0,155,28),"ISRC",m.isrc,true,false,true);
        if(icon(r.sub(782,0,31,28),ic::SkipForward,tr("Перейти к метке","Go to marker"),false,pal.muted,15)){
            auto at=m.time;close();seek(at);return;
        }
        if(icon(r.end(35),ic::Trash2,tr("Удалить метку","Remove marker"),false,pal.muted,15)){
            rememberChange(tr("Удаление метки","Delete marker"));doc.markers.erase(doc.markers.begin()+i);return;
        }
    }
    scrollbar(table.end(5),albumScroll,total,6);
    if(!total){
        glyph(table.sub(0,63,table.w,42),ic::Flag,pal.accent,24);
        text(table.sub(0,110,table.w,30),tr("Поставьте метки клавишей M или добавьте файлы на соседней вкладке.",
             "Press M in the arrangement to place markers or assemble files on the next tab."),14,pal.text,Regular,Center);
        text(table.sub(0,145,table.w,26),tr("Без меток весь проект будет одним треком.","With no markers the entire project becomes one track."),13,pal.muted,Regular,Center);
    }
    auto row=b.sub(0,374,b.w,31);
    auto& o=albumOptions;
    toggle(row.left(232),tr("Нормализовать весь альбом","Normalize entire album"),o.normalize);
    R spec=row.sub(248,0,189,31);
    if(select(spec,o.depth24?"WAV 24-bit · 44.1 kHz":"WAV 16-bit · 44.1 kHz")){
        Choices items;
        items.emplace_back("WAV 16-bit · 44.1 kHz",[this]{albumOptions.depth24=false;},nullptr,"",!o.depth24);
        items.emplace_back("WAV 24-bit · 44.1 kHz",[this]{albumOptions.depth24=true;},nullptr,"",o.depth24);
        pop(std::move(items),spec);
    }
    toggle(row.sub(461,0,165,31),tr("Отдельные треки","Split tracks"),o.split);
    R fmtBox=row.end(221);
    if(o.split){
        if(select(fmtBox,formats[o.format].name,tr("Все отдельные файлы проверяются после записи. При сжатии с потерями запас для пиков общий для всего альбома.",
            "All tracks are measured after tagging. Lossy formats use a common true peak trim across the album."))){
            Choices values;for(auto id:albumFormats)values.emplace_back(formats[id].name,[this,id]{albumOptions.format=id;},nullptr,"",id==o.format);
            pop(std::move(values),fmtBox);
        }
    }else button(fmtBox,nullptr,formats[o.format].name,Disabled);
    text(b.sub(0,414,b.w,26),fmt(tr("Потолок %.1f dBTP    ·    Цель %.1f LUFS    ·    Настройки меток сохраняются в проекте.",
         "Ceiling %.1f dBTP    ·    Target %.1f LUFS    ·    Track metadata is saved in your project."),doc.ceiling,doc.target),13,pal.muted);
    auto foot=b.foot(37);
    box(foot.top(1).shift(0,-16),pal.line);
    text(foot.left(553),tr("Единый мастер WAV, разметка CUE и отчёты CSV и TXT","Continuous WAV master, CUE sheet and CSV / TXT reports"),14,pal.text);
    if(button(foot.end(217),ic::Upload,tr("Выпустить альбом","Export album"),doc.duration()>.04?Primary:Disabled,{},14)){
        choose(Pick::Folder,"","",prefs.renderPath,false,[this](Files files){renderAlbum(files.front());});
    }
}
void Studio::montagePanel(R b){
    auto top=b.sub(0,53,b.w,33);
    if(button(top.left(206),ic::FolderPlus,tr("Добавить файлы","Add files"),Fill,{},14)){
        choose(Pick::Open,tr("Медиафайлы","Media"),mediaFilter(),prefs.mediaPath,true,[this](Files files){
            show(Window::Album);albumPage=1;
            albumFiles.insert(albumFiles.end(),files.begin(),files.end());
            queueScroll=std::max(0,int(albumFiles.size())-7);
        });
    }
    if(button(top.sub(213,0,124,33),ic::ListOrdered,tr("По имени","Sort by name"),Plain)){
        std::stable_sort(albumFiles.begin(),albumFiles.end(),[](auto& a,auto& b){return a.filename()<b.filename();});
    }
    if(button(top.sub(340,0,127,33),ic::ListX,tr("Очистить","Clear"),Plain))albumFiles.clear();
    int total=int(albumFiles.size());
    text(top.end(180),fmt(tr("В очереди  %d","Queued  %d"),total),14,pal.muted,Strong,Right);
    auto list=b.sub(0,100,b.w,254);
    box(list,pal.graph,7);
    scroll(list,queueScroll,total,7,2);
    for(int i=queueScroll;i<std::min(total,queueScroll+7);++i){
        auto row=list.sub(6,5+(i-queueScroll)*35,list.w-21,33);
        if(hot(row))box(row,pal.head,4);
        text(row.sub(11,0,39,33),fmt("%02d",i+1),13,colors[i%8],Mono);
        glyph(row.sub(45,0,25,33),isVideo(albumFiles[i])?ic::Film:ic::AudioLines,pal.muted,16);
        text(row.sub(79,0,row.w-218,33),utf8(albumFiles[i].filename()),14,pal.ink);
        hint(row.left(row.w-144),utf8(albumFiles[i]));
        auto tools=row.end(119);
        if(icon(tools.left(34),ic::ArrowUp,tr("Выше","Move up"),false,i?pal.text:pal.line,16)&&i)std::swap(albumFiles[i],albumFiles[i-1]);
        if(icon(tools.sub(39,0,34,33),ic::ArrowDown,tr("Ниже","Move down"),false,i+1<total?pal.text:pal.line,16)&&i+1<total)
            std::swap(albumFiles[i],albumFiles[i+1]);
        if(icon(tools.end(34),ic::X,tr("Убрать из списка","Remove from queue"),false,pal.muted,16)){
            albumFiles.erase(albumFiles.begin()+i);return;
        }
    }
    scrollbar(list.end(5),queueScroll,total,7);
    if(!total){
        glyph(list.sub(0,64,list.w,46),ic::Disc3,pal.accent,32);
        text(list.sub(0,122,list.w,26),tr("Добавьте файлы в нужном порядке","Add files in release order"),16,pal.ink,Strong,Center);
        text(list.sub(0,150,list.w,27),tr("Каждый файл получит свою дорожку и метку начала.","Each file will have its own track and start marker."),14,pal.muted,Regular,Center);
    }
    auto options=b.sub(0,371,b.w,31);
    text(options.left(198),tr("Пауза между треками","Gap between tracks"),14,pal.text);
    field(options.sub(196,0,135,31),albumGap,valueParam(tr("Пауза","Gap"),-15,30,2,.05f,Unit::Second),false,{},pal.mint);
    toggle(options.end(413),tr("Согласовать громкость по LUFS","Match loudness by LUFS"),albumMatch);
    text(b.sub(0,414,b.w,26),tr("Отрицательная пауза создаёт кроссфейд. Метка ставится в середине перехода.",
        "A negative gap creates a crossfade. The marker is placed halfway through the overlap."),13,pal.muted);
    auto foot=b.foot(37);
    box(foot.top(1).shift(0,-16),pal.line);
    text(foot.left(553),doc.duration()>0?tr("Новые треки будут добавлены после текущего материала.","New tracks will follow the existing arrangement."):
        tr("Порядок и переходы можно изменить на таймлайне.","You can edit the order and transitions on the timeline."),14,pal.text);
    if(button(foot.end(249),ic::ListPlus,tr("Добавить на таймлайн","Add to arrangement"),total?Primary:Disabled,{},14))makeAlbum();
}
void Studio::makeAlbum(){
    if(!prefs.videoImport&&std::any_of(albumFiles.begin(),albumFiles.end(),isVideo))
        throw Error(tr("Импорт видео выключен в настройках","Enable video import in Preferences"));
    stop();
    job(tr("Собираю альбом","Assembling album"),[this,p=doc,files=albumFiles,gap=albumGap,match=albumMatch](const Progress& cb)mutable{
        appendAlbum(p,files,paths,gap,match,cb);
        return [this,p=std::move(p),n=files.size()]()mutable{
            rememberChange(tr("Собрать альбом","Assemble album"));
            doc=std::move(p);albumFiles.clear();albumPage=0;session=false;expand=false;
            auto& first=doc.tracks[doc.tracks.size()-n];
            edit={};edit.track=first.id;edit.clip=first.clips.front().id;
            laneScroll=int(doc.tracks.size()-n);fit();focusBus(0,true);
            message(tr("Материал добавлен. F4 откроет метки и экспорт альбома.","Tracks added. Press F4 to edit markers and export the album."));
        };
    });
}
void Studio::renderAlbum(Path folder){
    stop();prefs.renderPath=folder;
    job(tr("Экспортирую альбом","Exporting album"),[this,p=doc,folder,options=albumOptions](const Progress& cb)mutable{
        auto result=exportAlbum(std::move(p),paths,folder,options,cb);
        return [this,r=std::move(result)]()mutable{
            lastExport=r.folder;
            auto detail=fmt(tr("Треков  %d","Tracks  %d"),r.sections)+"\n"+r.master.summary();
            if(r.splitPasses>1)detail+=fmt(tr("\nВсе отдельные файлы   %+.2f дБ   ·   проходов %d","\nAll separate tracks   %+.2f dB   ·   %d passes"),r.splitTrim,r.splitPasses);
            info(tr("Альбом готов","Album exported"),detail+"\n\n"+utf8(r.folder));
        };
    });
}
}

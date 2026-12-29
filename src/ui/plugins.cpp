#include "studio.hpp"
namespace ml::ui {
void Studio::pluginsPanel(R r){
    R title=r.top(29);
    auto& ui=pluginDesk;
    if(button(title.left(108),ic::Folder,tr("Поиск","Scan"),ui.page==0?Active:Fill,{},13))ui.page=0;
    if(button(title.sub(115,0,124,29),ic::ListFilter,tr("Модули","Modules"),ui.page==1?Active:Fill,{},13)){ui.page=1;ui.offset=0;}
    if(button(title.end(220).left(105),ic::FolderPlus,tr("Папка","Folder"),Fill)){
        choose(Pick::Folder,"","",{},true,[this](Files files){
            for(auto& f:files)if(std::find(prefs.folders.begin(),prefs.folders.end(),f)==prefs.folders.end())prefs.folders.push_back(f);
            pluginScroll=std::max(0,int(prefs.folders.size())-4);
        });
    }
    if(button(title.end(108),ic::FilePlus,tr("Файл","File"),Fill,tr("Выбрать файл и проверить плагин","Choose and scan a trusted plug-in file"))){
#ifdef _WIN32
        string pattern="dll;vst3";
#elif __APPLE__
        string pattern="vst;vst3";
#else
        string pattern="so;vst3";
#endif
        choose(Pick::Open,"VST2 / VST3",pattern,{},true,[this](Files files){scan(files,true);});
    }
    if(ui.page==1){scanLog(r);return;}
    auto b=r.sub(0,39,r.w,125);
    box(b,pal.graph,6);
    int total=int(prefs.folders.size());
    scroll(b,pluginScroll,total,4);
    for(int i=pluginScroll;i<std::min(total,pluginScroll+4);++i){
        auto& f=prefs.folders[i];R row=b.sub(6,4+(i-pluginScroll)*29,b.w-15,28);
        std::error_code ec;
        glyph(row.left(28),ic::Folder,fs::is_directory(f,ec)?pal.gold:pal.faint,15);
        string name=utf8(f);
        text(row.sub(34,0,row.w-71,row.h),name,13.3f,pal.text);
        hint(row.left(row.w-34),name);
        if(icon(row.end(26),ic::X,tr("Убрать из списка","Remove from list"),false,pal.muted,14)){
            prefs.folders.erase(prefs.folders.begin()+i);break;
        }
    }
    scrollbar(b.end(5).shift(-1),pluginScroll,total,5);
    auto tools=r.sub(0,174,r.w,31);
    if(button(tools.left(171),ic::RefreshCw,tr("Стандартные пути","Default folders"),Fill,{},12)){
        for(auto& f:plug::standardFolders())if(std::find(prefs.folders.begin(),prefs.folders.end(),f)==prefs.folders.end())prefs.folders.push_back(f);
    }
    bool ready=!prefs.folders.empty()||std::any_of(prefs.pluginCache.records.begin(),prefs.pluginCache.records.end(),[](auto& q){return q.second.pinned;});
    if(button(tools.end(406).left(178),ic::ScanLine,tr("Проверить все","Full scan"),ready?Fill:Disabled,
            tr("Заново запустить все модули, кроме исключённых","Probe every module except excluded files"),12)&&ready){
        scan(prefs.folders,false,plug::Refresh::Full);return;
    }
    if(button(tools.end(220),ic::ScanSearch,tr("Новые и изменённые","New and changed"),ready?Primary:Disabled,
            tr("Не запускать неизменённые плагины и повторно не проверять прежние сбои","Reuse unchanged plug-ins and cached failures"),12)&&ready){
        scan(prefs.folders,false);return;
    }
    auto summary=r.sub(0,216,r.w,31);
    int v2=0,v3=0,errors=0;
    for(auto& p:prefs.plugins)if(p.kind==plug::Kind::Vst3)++v3;else ++v2;
    for(auto& item:prefs.pluginCache.records)if(!item.second.ignored&&!item.second.error.empty())++errors;
    text(summary.left(202),fmt("VST2  %d     VST3  %d",v2,v3),13,pal.mint,Mono);
    if(errors&&button(summary.sub(201,0,125,31),ic::CircleAlert,fmt(tr("Ошибок  %d","Errors  %d"),errors),Danger,{},12)){
        ui.page=1;ui.filter=1;ui.query[0]=0;ui.offset=0;return;
    }
    auto timeout=summary.end(118);
    text(summary.end(242).left(115),tr("Ждать ответа","Probe timeout"),12,pal.muted,Strong,Right);
    if(select(timeout,fmt(tr("%d с","%d s"),prefs.pluginCache.timeout))){
        Choices variants;
        for(int seconds:{5,10,15,30,60,120})variants.emplace_back(fmt(tr("%d с","%d s"),seconds),
            [this,seconds]{prefs.pluginCache.timeout=seconds;},nullptr,"",prefs.pluginCache.timeout==seconds);
        pop(std::move(variants),timeout);
    }
    toggle(r.sub(0,255,r.w,31),tr("Искать перемещённые плагины в каталоге","Relink moved plug-ins from the catalog"),prefs.relinkVst);
    auto note=r.sub(0,292,r.w,25);
    if(!ui.notice.empty())text(note,ui.notice,12.5f,pal.mint,Strong);
    else text(note,tr("«Файл» добавляет модуль отдельно от списка папок.","Add individual plug-ins outside these folders with File."),12.5f,pal.text);
    paragraph(r.sub(0,322,r.w,71),tr("При сканировании запускается код плагинов. Выбирайте доверенные папки. В разделе «Модули» можно исключить файл или проверить сбои повторно. Для каждой системы нужны совместимые плагины.",
        "Scanning executes plug-in code. Choose trusted folders. Open Modules to exclude a file or retry a failed scan. Install plug-ins compatible with your operating system."),13.3f,pal.muted);
    auto bottom=r.foot(32);
    if(int missing=doc.missingPlugins()){
        if(button(bottom.left(196),ic::RefreshCw,fmt(tr("Восстановить  ·  %d","Reconnect  ·  %d"),missing),Fill,{},12)){
            retryOffline();return;
        }
    }
    if(!scanErrors.empty()&&icon(bottom.sub(201,0,32,32),ic::CircleAlert,tr("Ошибки проекта","Project warnings"),false,pal.gold)){
        string body;
        for(auto& s:scanErrors)if(body.size()<705)body+=s+"\n";
        info(tr("Не удалось загрузить","Failed to load"),body);
    }
    if(button(bottom.end(223),ic::Plug,tr("Открыть каталог VST","Browse VST plug-ins"),Fill)){
        effectsPage=1;effectCategory=fxScroll=0;show(Window::Effects);
    }
}
void Studio::addPlugin(plug::Info info,Id parent,int branch){
    if(prefs.pluginCache.disabled(info.file)){
        message(tr("Модуль исключён в настройках VST","Module excluded in VST settings"),true);return;
    }
    auto busId=bus().id;
    if(info.instrument&&!doc.track(busId)){
        ask(tr("Новая дорожка MIDI","New MIDI track"),tr("Инструменту нужна дорожка для нот. Создать её и открыть плагин?","An instrument needs a track for notes. Create a track and open this plug-in?"),
            [this,info]{addTrack(true);addPlugin(info);},tr("Создать","Create"));
        return;
    }
    job(tr("Открываю плагин","Opening plug-in"),[this,info,parent,branch](const Progress& cb){
        progress(cb,.1f);
        auto bridge=plug::Bridge::create(paths.binary,info,doc.rate);
        progress(cb,1);
        return [this,info,bridge,parent,branch]{
            Slot s(Fx::Plugin);s.info=info;s.plugin=bridge;
            s.parent=parent;s.branch=branch;
            insertFx(std::move(s),info.instrument);tabId=Tab::Devices;
            message(info.name+" · "+info.label());
        };
    });
}
void Studio::editor(Slot& m){
    if(m.missing()){message(tr("Сначала подключите плагин","Connect the plug-in first"),true);return;}
    auto& plugin=*m.plugin;
    if(plugin.editorOpen())plugin.closeEditor();
    else if(!plugin.hasEditor()||!plugin.openEditor())
        message(tr("Интерфейс недоступен. Используйте список параметров.","No editor available. Use the parameter controls."),true);
}
void Studio::pluginPanel(R b,Slot& m){
    auto& info=m.info;
    R row=b.top(41);
    bool compact=b.w<700;
    text(row.left(row.w-(compact?318:421)),info.vendor+"  ·  "+info.label()+fmt("  ·  %d-bit",info.bits),13,pal.muted,Strong);
    if(m.missing()){
        text(b,tr("Плагин недоступен. Обработка пропущена.","Plug-in is unavailable and has been bypassed."),16,pal.gold,Strong,Center);
        if(button({b.cx()-188,b.cy()+23,178,35},ic::RefreshCw,tr("Восстановить","Reconnect"),Active,
                tr("Загрузить последнее сохранённое состояние","Use the last saved state")))reloadPlugin(bus().id,m.id);
        if(button({b.cx()+1,b.cy()+23,187,35},ic::Plug,tr("Настроить VST","Manage plug-ins"),Fill)){settingsPage=2;show(Window::Settings);}
        return;
    }
    auto& plugin=*m.plugin;
    R editorButton=row.end(compact?116:192).pad(0,5);
    if(button(editorButton,ic::AppWindow,compact?"VST":plugin.editorOpen()?tr("Закрыть окно VST","Close editor"):tr("Открыть окно VST","Open editor"),plugin.hasEditor()?Active:Disabled))editor(m);
    R presets=editorButton.shift(compact?-190:-213).left(compact?107:127);
    if(button(presets,ic::FolderOpen,tr("Пресеты","Presets"),Fill,tr("Загрузить или сохранить пресет отдельного плагина","Load or save a single plug-in preset"),12))pluginPresets(presets);
    for(int i=0;i<2;++i){
        R part=editorButton.shift(-78+39*i).left(34);
        bool has=comparePlugin.id==m.id&&comparePlugin.uid==m.info.uid&&bool(i?comparePlugin.b:comparePlugin.a);
        string label=i?"B":"A";
        auto tip=has?tr("Применить. Правая кнопка — перезаписать","Recall. Right-click to recapture"):tr("Запомнить настройки плагина","Capture current plug-in state");
        bool current=has&&comparePlugin.second==bool(i);
        if(button(part,nullptr,label,current?Active:Fill,tip,13,has?(current?pal.accent:pal.mint):pal.muted)||context(part)){
            swapPlugin(i+(has&&!rightClick?2:0));return;
        }
    }
    int count=plugin.parameterCount();
    if(count==0){
        text(b,tr("Управление через окно плагина","Use the native plug-in window"),16,pal.text,Strong,Center);return;
    }
    const int cols=b.w>820?3:2,rows=std::max(1,int((b.h-81)/56));
    const int page=cols*rows;
    if(plugSearch.slot==m.id&&plugSearch.host.lock()==m.plugin&&plugSearch.jump>=0){
        pluginPage=plugSearch.jump/page;
        plugSearch.current=plugSearch.jump;plugSearch.jump=-1;plugSearch.until=clock+2.25;
    }
    pluginPage=clamp(pluginPage,0,std::max(0,(count-1)/page));
    if(lastSlot!=m.id||refreshParams||plugin.revision()!=pluginRevision){
        if(!down||plugParams.empty()){
            plugParams=plugin.parameters(pluginPage*page);refreshParams=false;lastSlot=m.id;pluginRevision=plugin.revision();
        }
    }
    float w=(b.w-10*(cols-1))/cols;
    for(int i=0;i<std::min(page,int(plugParams.size()));++i){
        auto& p=plugParams[i];
        R cell=b.sub((i%cols)*(w+10),47+(i/cols)*56,w,50);
        box(cell,pal.head,5);
        if(plugSearch.slot==m.id&&plugSearch.current==p.index&&clock<plugSearch.until)
            outline(cell,pal.mint,5);
        auto title=plug::str(p.name);
        auto display=plug::str(p.text);
        auto* lane=bus().lane(Target::Parameter,m.id,p.index);
        bool autoOn=lane&&lane->enabled&&!lane->points.empty();
        if(autoOn){
            box(cell.left(3),pal.gold,2);
            if(transport.playing()&&!down){p.value=lane->at(cursor,p.value);display=percent(p.value);}
        }
        auto* map=bus().macros.find(m.id,p.index);
        bool assigned=map&&map->on&&!autoOn;
        if(assigned){
            box(cell.left(3),colors[map->macro%8],2);
            p.value=.01f*map->at(m,bus().macroAt(map->macro,cursor));display=percent(p.value);
            if(hit(cell))openMacros(map->macro);
        }
        if(!(p.flags&1)&&context(cell)){
            if(shift)quickMacro(m.id,p.index,&p);else automatePlugin(bus().id,m.id,p);
            live=false;
        }
        if(display.empty())display=percent(p.value);
        text(cell.sub(11,3,cell.w*.62f-14,22),title,13,pal.text,Strong);
        text(cell.sub(cell.w*.62f,3,cell.w*.38f-11,22),display,12,pal.accent,Mono,Right);
        bool prev=live;if((p.flags&1)||assigned)live=false;
        float old=p.value;
        if(fader(cell.sub(14,26,cell.w-28,16),p.value,valueParam("",0,1,.5f,.0001f),pal.accent,false,false,false)){
            if(plugin.set(p.index,p.value)){
                Automation a{Target::Parameter,m.id,p.index};
                auto& turns=writer.turns;
                auto it=std::find_if(turns.begin(),turns.end(),[&](auto& turn){return turn.slot==m.id&&turn.id==p.id;});
                if(it==turns.end()||clock-it->time>.35||pressed){
                    rememberChange(title);history.parameter(m.id,p.id,p.index,old);
                    if(it==turns.end())it=turns.emplace(turns.end(),WriterState::Native{m.id,p.id});
                }
                it->time=clock;
                if(!writeGesture(bus(),a,old,p.value,false,&p)&&writer.settings.mode==WriteMode::Read&&autoOn)
                    lane->enabled=false;
                refreshParams=true;dirty=true;lastChange=clock;++revision;hasScan=false;
                p.text[0]=0;
            }else message(tr("Не удалось изменить параметр","Could not set parameter"),true);
        }
        live=prev;hint(cell,title+(p.flags&1?"":tr(" · Правая кнопка — автоматизация"," · Right-click to automate")));
    }
    R nav=b.foot(27);
    int nPages=std::max(1,(count+page-1)/page);
    if(button(nav.left(33),ic::ChevronLeft,{},pluginPage>0?Fill:Disabled,{},16)){--pluginPage;refreshParams=true;}
    if(button(nav.sub(126,0,33,27),ic::ChevronRight,{},pluginPage<nPages-1?Fill:Disabled,{},16)){++pluginPage;refreshParams=true;}
    text(nav.sub(34,0,91,27),fmt("%d / %d",pluginPage+1,nPages),13,pal.text,Mono,Center);
    auto find=nav.sub(168,0,compact?36:116,27);
    if(button(find,ic::Search,compact?"":tr("Найти","Find"),Fill,tr("Параметры, автоматизация и последние ручки VST","Parameters, automation and recent editor gestures"),12)){
        searchPlugin();return;
    }
    auto stats=nav.end(nav.right()-find.right()-10);
    text(stats,fmt(tr("Параметры %d    ·    Задержка %.2f мс","Parameters %d    ·    Latency %.2f ms"),count,1000.*plugin.latency()/doc.rate),12,pal.muted,Regular,Right);
    hint(stats,fmt(tr("Задержка в сэмплах · %d","Latency in samples · %d"),plugin.latency()));
}
void Studio::preset(bool save){
    if(save){
        prompt(tr("Сохранить цепочку","Save rack"),bus().name,[this](string value){
            auto file=availableName(paths.data/"Presets",safeName(value),".mlp");
            savePreset(bus().fx,file,bus().macros);message(tr("Пресет сохранён","Preset saved"));
        });
    }else{
        choose(Pick::Open,"MasterLab","mlp",paths.data/"Presets",false,[this](Files files){
            loadRack(files.front());close();
        });
    }
}
void Studio::presetsPanel(R r){
    R heading=r.top(32);
    text(heading.left(heading.w-280),tr("Канал","Channel")+string("   /   ")+bus().name,14,pal.text,Strong);
    if(button(heading.end(259).left(105),ic::FolderOpen,tr("Файл","File"),Fill))preset(false);
    if(button(heading.end(146),ic::Save,tr("Сохранить","Save rack"),Active))preset(true);
    int builtin=int(presetNames().size());
    int total=builtin+int(presetFiles.size());
    int rows=int((r.h-86)/41);
    R list=r.sub(0,49,r.w,rows*41);
    scroll(list,presetScroll,(total+1)/2,rows);
    float w=(r.w-18)*.5f;
    for(int i=presetScroll*2;i<std::min(total,(presetScroll+rows)*2);++i){
        R row=list.sub(i%2*(w+9),(i/2-presetScroll)*41,w,35);
        bool fixed=i<builtin;
        box(row,hot(row)?pal.hot:pal.head,5);
        glyph(row.left(38),fixed?ic::Layers:ic::Star,fixed?pal.accent:pal.gold,16);
        string name=fixed?presetNames()[i].get():utf8(presetFiles[i-builtin].stem());
        text(row.sub(40,0,w-53,35),name,14,pal.text,Strong);
        if(hot(row))pointer();
        if(hit(row)){
            if(fixed)applyPreset(masterPreset(i));else loadRack(presetFiles[i-builtin]);
            close();return;
        }
    }
    scrollbar(list.end(5),presetScroll,(total+1)/2,rows);
    text(r.foot(22),tr("Выбор пресета заменит устройства текущего канала. Ctrl + Z отменит замену.","A preset replaces the current channel rack. Ctrl + Z restores the previous rack."),12.8f,pal.muted);
}
}

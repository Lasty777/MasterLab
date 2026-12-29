#include "studio.hpp"
namespace ml::ui {
namespace {
struct Recovery {
    vector<string> warnings;
    vector<std::pair<Id,Slot>> ready;
    void prepare(Project& project,const Paths& paths,const Preferences& prefs,const Progress& cb,float start=0){
        int n=project.missingPlugins(),i=0;
        if(!n)return;
        project.eachBus([&](Bus& bus){
            for(auto& slot:bus.fx)if(slot.missing()){
                progress(cb,start+(1.f-start)*i++/n);
                Chain chain{slot};
                reconnect(chain,project.rate,paths,prefs,warnings);
                if(!chain.front().missing())ready.emplace_back(bus.id,std::move(chain.front()));
            }
        });
        progress(cb,1.f);
    }
    void install(Project& project){
        for(auto& [id,fx]:ready)if(auto* b=project.bus(id))
            if(auto* s=findSlot(b->fx,fx.id);s&&s->missing()){
                s->plugin=std::move(fx.plugin);s->info=std::move(fx.info);
            }
    }
};
}
void Studio::scan(Files folders,bool append,plug::Refresh mode){
    if(recording())return;
    if(append&&mode==plug::Refresh::Changed)mode=plug::Refresh::Selected;
    stop();
    job(tr("Проверка VST2 и VST3","Scanning VST2 and VST3"),
        [this,folders=std::move(folders),mode,config=prefs,project=doc](const Progress& cb)mutable->Action{
        try{
            auto result=plug::discover(paths.binary,folders,config.pluginCache,config.plugins,mode,
                [&](float v){progress(cb,v*.9f);});
            config.plugins=std::move(result.found);config.pluginCache=std::move(result.cache);
            Recovery refresh;
            refresh.prepare(project,paths,config,cb,.9f);
            progress(cb,1);
            return [this,newList=std::move(config.plugins),cache=std::move(config.pluginCache),
                    refresh=std::move(refresh),launched=result.launched,skipped=result.reused]()mutable{
                prefs.plugins=std::move(newList);prefs.pluginCache=std::move(cache);
                refresh.install(doc);scanErrors=std::move(refresh.warnings);
                graphDirty=refreshParams=true;
                pluginDesk.opened=launched;pluginDesk.reused=skipped;pluginDesk.offset=0;
                pluginDesk.notice=fmt(tr("Проверено %d   ·   Из кэша %d   ·   Восстановлено %d",
                    "Probed %d   ·   Cached %d   ·   Restored %d"),launched,skipped,int(refresh.ready.size()));
                if(browserPage==2)libraryRefresh();
                savePrefs();
                settingsPage=2;show(Window::Settings);
            };
        }catch(const Cancelled&){return [this]{
            pluginDesk.notice=tr("Поиск отменён. Каталог сохранён.","Scan cancelled. Previous catalogue retained.");
            settingsPage=2;show(Window::Settings);
        };}
    });
}
void Studio::retryOffline(){
    if(recording())return;
    stop();
    job(tr("Восстановление отключённых VST","Restoring unavailable VSTs"),[this,config=prefs,project=doc](const Progress& cb)mutable->Action{
        Recovery recovery;recovery.prepare(project,paths,config,cb);
        return [this,recovery=std::move(recovery)]()mutable{
            recovery.install(doc);
            graphDirty=refreshParams=true;
            scanErrors=std::move(recovery.warnings);
            pluginDesk.notice=fmt(tr("Восстановлено %d    ·    Недоступно %d","Restored %d    ·    Unavailable %d"),
                int(recovery.ready.size()),int(scanErrors.size()));
            settingsPage=2;show(Window::Settings);
        };
    });
}
void Studio::reloadPlugin(Id busId,Id slotId){
    auto* b=doc.bus(busId);if(!b||recording())return;
    auto* m=findSlot(b->fx,slotId);if(!m||m->type!=Fx::Plugin)return;
    auto item=plug::resolvePlugin(m->info,prefs.plugins,prefs.relinkVst);
    if(!item){message(tr("Сначала просканируйте этот плагин","Scan this plug-in first"),true);return;}
    stop();
    job(tr("Перезагрузка VST","Reloading plug-in"),[this,busId,slotId,info=*item,instance=m->plugin,state=m->state,rate=doc.rate](const Progress& cb)mutable{
        if(instance&&instance->healthy())state=make_shared<vector<uint8_t>>(instance->save());
        progress(cb,.2f);
        auto fresh=plug::Bridge::create(paths.binary,info,rate,state?std::span<const uint8_t>(*state):std::span<const uint8_t>{});
        progress(cb,1.f);
        return [this,busId,slotId,info,instance,fresh,state]{
            auto* b=doc.bus(busId);if(!b)return;
            auto* m=findSlot(b->fx,slotId);if(!m||m->plugin!=instance)return;
            if(instance&&instance->healthy()&&instance->editorOpen())instance->closeEditor();
            m->info=info;m->state=state;m->plugin=fresh;
            updateProject();refreshParams=true;
            message(info.name+(state&&!state->empty()?tr(" · Настройки восстановлены"," · State restored"):
                tr(" · Начальные настройки"," · Initial settings")));
        };
    });
}
void Studio::starPlugin(const plug::Info& item){
    prefs.pluginCache.star(item);savePrefs();
}
void Studio::ignorePlugin(Path file,bool hide){
    prefs.pluginCache.ignore(prefs.plugins,file,hide);
    pluginDesk.offset=fxScroll=0;
    pluginDesk.notice=hide?tr("Модуль исключён. Открытые экземпляры продолжают работать.","Module excluded. Existing instances keep running."):"";
    if(browserPage==2)libraryRefresh();
    savePrefs();
    if(!hide)scan({file},true);
}
void Studio::pluginMenu(plug::Info item,R where){
    Choices list;
    list.emplace_back(tr("В избранном","Favorite"),[this,item]{starPlugin(item);},ic::Star,"",prefs.pluginCache.favorite(item));
    list.emplace_back(tr("Копировать путь","Copy path"),[this,item]{
        SDL_SetClipboardText(utf8(item.file).c_str());message(tr("Путь скопирован","Path copied"));
    },ic::Copy);
    list.emplace_back(tr("Проверить заново","Rescan module"),[this,item]{scan({item.file},true);},ic::RefreshCw);
    list.emplace_back();
    list.emplace_back(tr("Исключить модуль","Exclude module"),[this,item]{ignorePlugin(item.file,true);},ic::Ban);
    popup(std::move(list),where.a());
}
}

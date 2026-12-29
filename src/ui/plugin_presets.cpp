#include "studio.hpp"
#include "plug_preset.hpp"
namespace ml::ui {
void Studio::pluginPresets(R where){
    auto* m=effect();if(!m||m->type!=Fx::Plugin||m->missing())return;
    Choices menu;
    string type=m->info.kind==plug::Kind::Vst3?"VSTPRESET":"FXP";
    menu.emplace_back(tr("Загрузить пресет…","Load preset…"),[this]{storePlugin(false,false);},ic::FolderOpen);
    menu.emplace_back(tr("Сохранить в MLFX…","Save as MLFX…"),[this]{storePlugin(true,false);},ic::Save);
    menu.emplace_back(tr("Сохранить в ","Save as ")+type+"…",[this]{storePlugin(true,true);},ic::Save);
    menu.emplace_back();
    auto& c=comparePlugin;bool armed=m->id==c.id;
    menu.emplace_back(tr("Запомнить A","Capture A"),[this]{swapPlugin(0);},ic::Bookmark,"",armed&&bool(c.a));
    menu.emplace_back(tr("Запомнить B","Capture B"),[this]{swapPlugin(1);},ic::Bookmark,"",armed&&bool(c.b));
    menu.emplace_back(tr("Применить A","Recall A"),[this]{swapPlugin(2);},ic::RotateCcw,"",false,!armed||!c.a);
    menu.emplace_back(tr("Применить B","Recall B"),[this]{swapPlugin(3);},ic::RotateCcw,"",false,!armed||!c.b);
    menu.emplace_back();
    menu.emplace_back(tr("Очистить A и B","Clear A and B"),[this]{comparePlugin={};},ic::Trash2,"",false,!armed);
    menu.emplace_back(tr("Заводское состояние","Reset plug-in"),[this]{
        if(auto* f=effect())installState(bus().id,f->id,{},nullptr);
    },ic::RefreshCw);
    pop(std::move(menu),where,260);
}
void Studio::storePlugin(bool save,bool native){
    auto* m=effect();if(!m||m->type!=Fx::Plugin||m->missing()||recording())return;
    auto folder=paths.data/"Presets";
    auto id=m->id,busId=bus().id;
    string spec=m->info.kind==plug::Kind::Vst3?"vstpreset":"fxp";
    fs::create_directories(folder);
    if(save){
        auto ext=native?spec:string("mlfx");
        auto target=availableName(folder,safeName(m->info.name),"."+ext);
        choose(Pick::Save,tr("Пресет плагина","Plug-in preset"),ext,target,false,[this,busId,id](Files files){
            auto* b=doc.bus(busId);if(!b)return;
            auto* m=findSlot(b->fx,id);if(!m||m->type!=Fx::Plugin||m->missing())return;
            job(tr("Сохраняю пресет","Saving preset"),[this,file=files.front(),host=m->plugin,info=m->info](const Progress& cb){
                progress(cb,.1f);plug::savePluginPreset(file,info,*host);
                return [this,file]{message(tr("Сохранён пресет · ","Saved preset · ")+utf8(file.filename()));};
            },false);
        });
    }else{
        choose(Pick::Open,tr("Пресет плагина","Plug-in preset"),"mlfx;"+spec,folder,false,[this,id,busId](Files files){
            installState(busId,id,files.front(),nullptr);
        });
    }
}
void Studio::swapPlugin(int action){
    auto* m=effect();if(!m||m->type!=Fx::Plugin||m->missing()||recording())return;
    auto& c=comparePlugin;
    bool second=(action&1)!=0;
    if(action<2){
        job(tr("Запоминаю настройки VST","Capturing settings"),[this,host=m->plugin,info=m->info,id=m->id,second](const Progress& cb){
            auto bytes=make_shared<const plug::State>(host->save());
            progress(cb,1.f);
            return [this,bytes,id,uid=info.uid,second]{
                auto& state=comparePlugin;
                if(id!=state.id||state.uid!=uid)state={id,uid};
                (second?state.b:state.a)=bytes;state.second=second;
                message(string(tr("Настройки сохранены в ","Settings captured in "))+(second?"B":"A"));
            };
        });
    }else if(c.id==m->id&&c.uid==m->info.uid){
        if(auto value=second?c.b:c.a)installState(bus().id,m->id,{},value,second);
    }
}
void Studio::installState(Id busId,Id slotId,Path file,shared_ptr<const vector<uint8_t>> data,bool second){
    auto* b=doc.bus(busId);if(!b||recording())return;
    auto* m=findSlot(b->fx,slotId);if(!m||m->type!=Fx::Plugin||m->missing())return;
    auto item=plug::resolvePlugin(m->info,prefs.plugins,prefs.relinkVst);
    if(!item){message(tr("Сначала включите плагин в каталоге","Enable this plug-in in the catalogue first"),true);return;}
    closeWriting();
    // Load in a fresh host first. An invalid preset must leave the live host and undo list intact.
    job(tr("Загружаю настройки плагина","Loading plug-in settings"),[this,busId,slotId,data,file,second,
        info=*item,host=m->plugin,rate=doc.rate](const Progress& cb){
        auto next=file.empty()?data:plug::loadPluginPreset(file,info);
        progress(cb,.1f);
        auto fresh=plug::Bridge::create(paths.binary,info,rate,next?std::span<const uint8_t>(*next):std::span<const uint8_t>{});
        auto verified=make_shared<const plug::State>(fresh->save());
        progress(cb,.75f);
        auto before=make_shared<const plug::State>(host->save());
        progress(cb,1);
        return [this,busId,slotId,info,host,fresh,before,verified,second,ab=bool(data),file]{
            auto* b=doc.bus(busId);if(!b)return;
            auto* m=findSlot(b->fx,slotId);if(!m||m->plugin!=host)return;
            bool open=host->editorOpen();
            m->state=before;
            rememberChange(info.name+tr(" · Настройки VST"," · Plug-in settings"));
            if(open)host->closeEditor();
            m->info=info;m->plugin=fresh;m->state=verified;
            if(open&&fresh->hasEditor())fresh->openEditor();
            refreshParams=true;pluginPage=0;
            if(ab)comparePlugin.second=second;
            auto name=ab?string(second?"B":"A"):file.empty()?string(tr("Сброс","Reset")):utf8(file.filename());
            message(info.name+" · "+name);
        };
    });
}
}

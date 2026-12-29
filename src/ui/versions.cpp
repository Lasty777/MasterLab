#include "studio.hpp"

namespace ml::ui {
void Studio::mixPanel(R r){
    if(live&&!nextFocus&&ctrl&&ImGui::IsKeyPressed(ImGuiKey_Z,false)){close();undo(shift);return;}
    if(live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Space,false)){
        if(transport.playing())pause();else play();
    }
    paragraph(r.top(52).shift(0,2),
        tr("Сохраняйте уровни, панораму, посылы, автоматизацию, эффекты и настройки VST. При переключении вариантов клипы остаются на своих местах.",
           "Save levels, pan, sends, automation, effects and VST settings. Switching snapshots leaves all clips in place."),14,pal.text);
    const bool ready=!recorder.active()&&!recordMidi&&!recordingSession;
    for(int i=0;i<4;i++){
        auto v=doc.versions[i];
        R row=r.sub(0,52+i*72,r.w,63);
        C col=colors[i];
        bool active=i==mixFocus&&v;
        box(row,active?blend(pal.graph,col,.07f):pal.graph,7);
        R id=row.sub(11,10,43,43);
        box(id,blend(pal.panel,col,.14f),6);
        text(id,string(1,char('A'+i)),20,col,Bold,Center);
        auto action=row.end(124).pad(8,14);
        if(!v){
            text(row.sub(69,0,row.w-204,63),tr("Свободно","Empty"),14,pal.faint);
            if(button(action,ic::Save,tr("Запомнить","Store"),ready?Fill:Disabled))
                storeMix(i,fmt(tr("Вариант %c","Snapshot %c"),'A'+i));
            continue;
        }
        R label=row.sub(69,7,row.w-332,26);
        text(label,v->name,15,active?col:pal.ink,Strong);
        hint(label,v->name);
        text(row.sub(69,32,label.w,21),fmt(tr("Дорожки  %d    ·    Эффекты  %d    ·    %.1f LUFS","Tracks  %d    ·    Devices  %d    ·    %.1f LUFS"),
             std::max(0,int(v->mix.size())-3),v->devices(),v->target),12.5f,pal.muted);
        R tools=row.end(252).pad(0,15);
        if(icon(tools.left(34),ic::Pencil,tr("Переименовать","Rename"),false,pal.muted,15)){
            returnTo=Window::Versions;
            prompt(tr("Название варианта","Snapshot name"),v->name,[this,i,v](string s){
                if(s.empty()||s==v->name)return;
                auto copy=make_shared<MixVersion>(*v);copy->name=std::move(s);
                auto current=mixFocus;
                rememberChange(tr("Название варианта","Rename snapshot"));
                doc.versions[i]=copy;mixFocus=current;
            });return;
        }
        if(icon(tools.sub(37,0,34,33),ic::Save,tr("Обновить текущими настройками","Overwrite with current settings"),false,pal.text,16)&&ready){
            ask(tr("Обновить вариант?","Replace snapshot?"),v->name,
                [this,i,v]{storeMix(i,v->name);},tr("Обновить","Replace"),[this]{show(Window::Versions);});
            return;
        }
        if(icon(tools.sub(74,0,34,33),ic::Trash2,tr("Удалить вариант","Delete snapshot"),false,pal.muted,16)){
            auto current=mixFocus;
            rememberChange(tr("Удаление варианта","Delete snapshot"));
            doc.versions[i].reset();if(current!=i)mixFocus=current;
        }
        if(button(action,ic::Check,tr("Применить","Recall"),!ready?Disabled:active?Active:Fill)){
            recallMix(i);return;
        }
    }
    auto foot=r.foot(34);
    toggle(foot.left(232),tr("Применять только мастер","Recall master only"),masterOnly);
    if(!ready)text(foot.sub(252,0,240,34),tr("Остановите запись","Stop recording first"),13,pal.gold);
    else text(foot.sub(260,0,248,34),tr("Для отмены нажмите Ctrl + Z","Press Ctrl + Z to undo"),13,pal.muted);
    if(button(foot.end(141),ic::Check,tr("Готово","Done"),Primary,{},14))close();
}
void Studio::storeMix(int i,string title){
    auto finish=[this,i](shared_ptr<const MixVersion> saved){
        rememberChange(tr("Запомнить микс","Store snapshot"));
        doc.versions[i]=std::move(saved);mixFocus=i;
        show(Window::Versions);
    };
    bool external=false;
    doc.eachBus([&](Bus& b){for(auto& m:b.fx)if(m.plugin)external=true;});
    if(!external){finish(doc.captureMix(std::move(title)));return;}
    job(tr("Запоминаю микс","Saving snapshot"),[copy=doc,title=std::move(title),finish](const Progress& cb){
        auto result=copy.captureMix(title);progress(cb,1);
        return [finish,result]{finish(result);};
    });
}
void Studio::recallMix(int i){
    auto saved=doc.versions[i];if(!saved)return;
    auto finish=[this,i,saved](Project&& next,const vector<string>& issues){
        if(!issues.empty()){
            string detail;
            for(auto& text:issues)if(detail.size()<440)detail+=text+"\n";
            info(tr("Не удалось загрузить вариант","Snapshot not applied"),detail);return;
        }
        rememberChange(tr("Применить вариант","Recall snapshot"));
        doc=std::move(next);mixFocus=i;envelopes.clear();
        normalizeSelection();refreshParams=true;pluginChanges.clear();
        show(Window::Versions);
    };
    Project next=doc;
    next.recallMix(*saved,masterOnly);
    if(!saved->external()){finish(std::move(next),{});return;}
    bool onlyMaster=masterOnly;
    job(tr("Загружаю вариант","Loading snapshot"),[this,finish,next=std::move(next),saved,onlyMaster](const Progress& cb)mutable{
        vector<string> issues;
        for(size_t j=0;j<saved->mix.size();j++){
            auto id=saved->mix[j].id;
            if(auto* b=next.bus(id);b&&(!onlyMaster||id==next.master.id))
                reconnect(b->fx,next.rate,paths,prefs,issues);
            progress(cb,float(j+1)/saved->mix.size());
        }
        return [finish,next=std::move(next),issues=std::move(issues)]()mutable{finish(std::move(next),issues);};
    });
}
}

#include "studio.hpp"
namespace ml::ui {
void Studio::moveSessionClip(Id clip,Id track,int scene,bool copy){
    auto [src,c]=doc.find(clip);
    auto* dest=doc.track(track);
    if(!src||!dest||!c||src->frozen||dest->frozen||scene<0||scene>=64)return;
    if(src==dest&&c->scene==scene)return;
    if(recordingSession){message(tr("Сначала завершите запись сцен","Finish recording the session first"));return;}
    if((src!=dest||copy)&&dest->sceneAt(scene)){
        message(tr("Выберите пустую ячейку","Choose an empty slot"));return;
    }
    rememberChange(copy?tr("Копия клипа в сцене","Copy session clip"):tr("Перемещение клипа","Move session clip"));
    Id selected=clip;
    if(src==dest&&!copy)putOnScene(*src,*c,scene);
    else{
        auto value=*c;
        value.id=selected=newId();value.scene=scene;value.sessionOnly=true;
        if(!copy){
            if(c->sessionOnly)std::erase_if(src->clips,[clip](const Clip& it){return it.id==clip;});
            else c->scene=-1;
        }
        dest->clips.emplace_back(std::move(value));dest->sort();
    }
    selectClip(selected);normalizeSelection();
}
void Studio::sceneMenu(int scene,V at){
    Choices list;
    list.emplace_back(tr("Название, цвет и переходы","Name, color and follow actions"),[this,scene]{configureFollow(scene);},ic::ChevronsRight);
    list.emplace_back(tr("Добавить в конец аранжировки","Append to arrangement"),[this,scene]{printScene(scene);},ic::ListPlus);
    list.emplace_back(tr("Дублировать сцену","Duplicate scene"),[this,scene]{
        int target=-1;
        for(int i=1;i<64;++i){
            int n=(scene+i)%64;
            if(!doc.scenes[n].name.empty()||doc.scenes[n].follow.kind!=FollowKind::Loop)continue;
            if(std::none_of(doc.tracks.begin(),doc.tracks.end(),[&](Track& t){return t.sceneAt(n);})){target=n;break;}
        }
        if(target<0){message(tr("Нет свободной сцены","No empty scene available"));return;}
        rememberChange(tr("Дублировать сцену","Duplicate scene"));
        doc.scenes[target]=doc.scenes[scene];
        if(!doc.scenes[target].name.empty())doc.scenes[target].name+=" 2";
        for(auto& t:doc.tracks)if(auto* c=t.sceneAt(scene)){
            auto copy=*c;copy.id=newId();copy.scene=target;copy.sessionOnly=true;
            t.clips.emplace_back(std::move(copy));t.sort();
        }
        sceneScroll=std::max(0,target-int(laneArea.h/48)+1);
    },ic::Copy);
    list.emplace_back();
    list.emplace_back(tr("Очистить сцену","Clear scene"),[this,scene]{
        if(recordingSession){message(tr("Завершите запись","End recording first"));return;}
        ask(tr("Очистить сцену?","Clear scene?"),tr("Клипы в аранжировке сохранятся. Клипы только этой сцены будут удалены.",
            "Clips in the arrangement will stay. Session-only clips in this scene will be removed."),
            [this,scene]{
                rememberChange(tr("Очистить сцену","Clear scene"));
                doc.scenes[scene]={};
                for(auto& t:doc.tracks){
                    std::erase_if(t.clips,[scene](const Clip& c){return c.scene==scene&&c.sessionOnly;});
                    for(auto& c:t.clips)if(c.scene==scene)c.scene=-1;
                }
                normalizeSelection();
            },tr("Очистить","Clear"));
    },ic::Trash2,"",false,false,pal.red);
    popup(std::move(list),at,285);
}
void Studio::configureFollow(int scene,Id clip){
    if(scene<0||scene>=64)return;
    followScene=scene;followClip=clip;
    const auto& row=doc.scenes[scene];
    auto* c=clip?doc.find(clip).second:nullptr;
    if(clip&&!c)return;
    draftFollow=c?c->follow:row.follow;draftColor=row.color;draftContinue=!row.stopEmpty;
    auto& label=c?c->name:row.name;
    std::snprintf(sceneName,sizeof sceneName,"%s",label.c_str());
    followCount=float(draftFollow.repeats);
    followLength=float(draftFollow.beats);
    followChance=draftFollow.chance*.01f;
    show(Window::Follow);
}
void Studio::followPanel(R b){
    auto row=[&](int i,const char* label){
        auto r=b.sub(0,i*46,b.w,34);
        text(r.left(221),label,14,pal.text);
        return r.end(r.w-227);
    };
    auto name=row(0,followClip?tr("Название клипа","Clip name"):tr("Название сцены","Scene name"));
    entry(name,"##scene",sceneName,sizeof sceneName,fmt("%02d",followScene+1).c_str(),false);
    auto action=row(1,tr("После повторов","After repeats"));
    vector<string> names={tr("Играть по кругу","Keep looping"),tr("Стоп","Stop"),tr("Следующая","Next"),
        tr("Предыдущая","Previous"),tr("Первая","First"),tr("Последняя","Last"),tr("Перейти к сцене","Jump to scene"),
        tr("Случайная","Random"),tr("Другая случайная","Random other"),tr("Перезапустить","Restart")};
    if(select(action,names[int(draftFollow.kind)]))options(action,names,int(draftFollow.kind),[this](int i){draftFollow.kind=FollowKind(i);});
    if(draftFollow.kind!=FollowKind::Loop){
        R duration=row(2,tr("Длина цикла","Cycle length"));
        auto lengthText=[](float v){return v?fmt(tr("%g долей","%g beats"),v):string(tr("По длительности","Automatic length"));};
        if(select(duration,lengthText(followLength))){
            Choices list;
            for(float n:{0.f,.25f,.5f,1.f,2.f,3.f,4.f,6.f,8.f,12.f,16.f,24.f,32.f,48.f,64.f,128.f,256.f})
                list.emplace_back(lengthText(n),[this,n]{followLength=n;},nullptr,"",n==followLength);
            pop(std::move(list),duration);
        }
        field(row(3,tr("Количество повторов","Repeat count")),followCount,valueParam(tr("Повторы","Repeats"),1,128,1,1),false);
        R chance=row(4,tr("Вероятность перехода","Follow probability"));
        fader(chance.left(chance.w-85).pad(4,4),followChance,valueParam(tr("Вероятность","Probability"),0,1,1,.01f,Unit::Percent),pal.accent,false,false);
        text(chance.end(76),percent(followChance),14,pal.accent,Mono,Right);
        if(draftFollow.kind==FollowKind::Jump){
            R jump=row(5,tr("Целевая сцена","Target scene"));
            auto label=[&](int i){return fmt("%02d   ",i+1)+doc.scenes[i].name;};
            if(select(jump,label(draftFollow.target))){
                Choices list;
                for(int i=0;i<64;++i)list.emplace_back(label(i),[this,i]{draftFollow.target=i;},nullptr,"",i==draftFollow.target);
                pop(std::move(list),jump);
            }
        }
    }else{
        R explain=b.sub(0,99,b.w,118);
        box(explain,pal.graph,7);
        glyph(explain.sub(15,9,25,30),ic::Repeat2,pal.mint,18);
        text(explain.sub(51,9,b.w-62,30),tr("Циклический запуск","Continuous looping"),14,pal.ink,Strong);
        paragraph(explain.sub(19,47,b.w-38,64),tr(
            "Выберите переход, чтобы после заданного числа повторов автоматически запустить другой клип или сцену. Вариант «Стоп» проигрывает материал один или несколько раз.",
            "Choose a follow action to launch another clip or scene after a number of repeats. Use Stop for a one-shot or a fixed number of loops."),14,pal.muted);
    }
    if(!followClip){
        auto swatches=row(6,tr("Цвет сцены","Scene color"));
        for(int i=-1;i<8;++i){
            R a=swatches.sub((i+1)*37,1,30,30);
            circ(a.cx(),a.cy(),9,i<0?pal.control:colors[i]);
            if(draftColor==i||hot(a))circ(a.cx(),a.cy(),12,pal.ink,1.4f);
            if(i<0)glyph(a,ic::Minus,pal.ink,14);
            if(hot(a))pointer();
            if(hit(a))draftColor=i;
        }
        toggle(b.sub(0,315,b.w,31),tr("В пустых ячейках продолжать текущий клип","Keep current clip playing in empty slots"),draftContinue);
    }else paragraph(b.sub(0,281,b.w,63),tr("Автоматический цикл равен длине клипа. При переходе пропускаются пустые ячейки этой дорожки.",
        "Automatic length uses the clip duration. Next and Previous skip empty slots on this track."),14,pal.muted);
    auto foot=b.foot(34);
    text(foot.left(foot.w-170),tr("Изменения вступят в силу при следующем запуске.","Changes take effect on the next launch."),12.8f,pal.muted);
    if(button(foot.end(161),ic::Check,tr("Применить","Apply"),Primary,{},14)){
        draftFollow.repeats=int(std::round(followCount));draftFollow.beats=followLength;draftFollow.chance=int(std::round(followChance*100));
        if(followClip){
            if(auto* c=doc.find(followClip).second){
                rememberChange(tr("Запуск клипа","Clip launch"));c->follow=draftFollow;if(sceneName[0])c->name=sceneName;
            }
        }else{
            rememberChange(tr("Сцена","Scene"));auto& s=doc.scenes[followScene];s.name=sceneName;s.follow=draftFollow;s.color=draftColor;s.stopEmpty=!draftContinue;
        }
        close();
    }
}
}

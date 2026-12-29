#include "studio.hpp"
#include "audio/duplicate.hpp"
namespace ml::ui {
void Studio::selectClip(Id id,bool focus){
    auto [t,c]=doc.find(id);
    if(!c)return;
    if(edit.clip!=id){selectedNote=0;selectedNotes.clear();pianoStart=0;stepPage=0;}
    edit.clip=id;edit.track=t->id;edit.clear();
    if(focus){
        tabId=c->midi?((t->instrument==Instrument::Drums||t->instrument==Instrument::Pads)?Tab::Steps:Tab::Piano):Tab::Clip;
        if(c->midi&&t->instrument==Instrument::Pads&&!c->notes.empty())stepBank=clamp(4+std::max(0,c->notes.front().key-4)/8*8,0,120);
        if(c->midi&&!c->notes.empty())baseKey=clamp(c->notes.front().key-5,0,119);
    }
}
void Studio::editTrack(Id id,const char* name,const std::function<void(Track&)>& fn){
    if(auto* t=doc.track(id)){rememberChange(name);fn(*t);t->sort();normalizeSelection();}
}
void Studio::editClip(Id id,const char* name,const std::function<void(Clip&)>& fn){
    auto [t,c]=doc.find(id);if(!t||!c)return;
    if(t->frozen){message(tr("Сначала разморозьте дорожку","Unfreeze this track first"),true);return;}
    rememberChange(name);fn(*c);c->constrain();t->sort();waves.erase(id);
}
void Studio::addTrack(bool midi,bool drums){
    if(doc.tracks.size()>=maxTracks){message(tr("Достигнут предел дорожек","Track limit reached"),true);return;}
    rememberChange(tr("Добавить дорожку","Add track"));edit.clear();
    auto& t=doc.addTrack(midi?(drums?tr("Ударные","Drums"):"MIDI"):"");
    edit.track=t.id;edit.clip=0;
    laneScroll=std::max(0,int(doc.tracks.size())-std::max(1,int(laneArea.h/laneH)));
    focusBus(t.id);
    if(midi){
        auto c=Clip::pattern(snap(cursor),doc.meterAt(snap(cursor)).quarters()*(drums?1:4),doc);
        c.scene=0;t.instrument=drums?Instrument::Drums:Instrument::Keys;
        t.clips.push_back(c);selectClip(c.id,true);
        monitor.armed=t.id;keyboard=true;octave=drums?3:4;baseKey=drums?33:55;
        if(doc.duration()>viewStart+span||doc.tracks.size()==1)fit();
    }else{
        monitor.armed=t.id;keyboard=false;tabId=Tab::Devices;
    }
}
void Studio::createMidi(Id id,double where,bool drums){
    auto* t=doc.track(id);if(!t){addTrack(true,drums);return;}
    if(t->frozen)return;
    rememberChange(tr("Создать MIDI-клип","Create MIDI clip"));
    auto c=Clip::pattern(where,doc.meterAt(where).quarters()*(drums?1:4),doc);
    if(drums)t->activate(Instrument::Drums);
    c.scene=t->freeScene();t->clips.push_back(c);t->sort();
    selectClip(c.id,true);monitor.armed=id;keyboard=true;focusBus(id);baseKey=drums?33:55;
    if(autoFit)fit();
}
void Studio::deleteTrack(Id id){
    auto* t=doc.track(id);if(!t||recordMidi||recorder.active())return;
    if(!t->clips.empty()){
        ask(tr("Удалить дорожку?","Delete track?"),t->name,[this,id]{
            rememberChange(tr("Удалить дорожку","Delete track"));
            std::erase_if(doc.tracks,[id](auto& t){return t.id==id;});doc.pruneLinks();
            normalizeSelection();focusBus(0);
        },tr("Удалить","Delete"));
    }else{
        rememberChange(tr("Удалить дорожку","Delete track"));
        std::erase_if(doc.tracks,[id](auto& t){return t.id==id;});doc.pruneLinks();
        normalizeSelection();focusBus(0);
    }
}
void Studio::cloneTrack(Id id){
    auto* t=doc.track(id);if(!t||doc.tracks.size()>=maxTracks)return;
    auto copy=duplicateTrack(*t,paths,doc.rate);
    rememberChange(tr("Копия дорожки","Duplicate track"));
    edit.track=copy.id;edit.clip=copy.clips.empty()?0:copy.clips.front().id;
    doc.tracks.insert(doc.tracks.begin()+(t-doc.tracks.data())+1,std::move(copy));focusBus(edit.track);
}
void Studio::moveTrack(Id id,int delta){
    auto* t=doc.track(id);if(!t)return;
    int i=int(t-doc.tracks.data());int j=i+delta;
    if(j>=0&&j<int(doc.tracks.size())){rememberChange(tr("Перемещение дорожки","Move track"));std::swap(doc.tracks[i],doc.tracks[j]);}
}
void Studio::addMarker(double time){
    prompt(tr("Новый маркер","New marker"),fmt(tr("Метка %d","Marker %d"),int(doc.markers.size())+1),[this,time](string title){
        rememberChange(tr("Новый маркер","New marker"));doc.markers.push_back({time,title});
        std::sort(doc.markers.begin(),doc.markers.end(),[](auto& a,auto& b){return a.time<b.time;});
    },timecode(time));
}
void Studio::editMarker(int index){
    if(index>=int(doc.markers.size()))return;
    auto& m=doc.markers[index];
    prompt(tr("Маркер","Marker"),m.title,[this,index](string s){
        rememberChange(tr("Маркер","Marker"));
        if(s.empty())doc.markers.erase(doc.markers.begin()+index);
        else doc.markers[index].title=s;
    },tr("Чтобы удалить маркер, очистите название.","Leave the name empty to remove this marker."));
}
void Studio::pickClip(Id id,bool toggle,bool preserve){
    auto [t,c]=doc.find(id);if(!t||!c)return;
    const bool multiple=edit.multi();
    if(toggle&&current()&&edit.clip!=id&&!edit.range()){
        if(!multiple)edit.clips.clear();
        edit.clips.insert(edit.clip);
        if(edit.clips.contains(id))edit.clips.erase(id);
        else{edit.clips.insert(id);edit.track=t->id;edit.clip=id;}
    }else if(toggle&&edit.clip==id&&multiple){
        edit.clips.erase(id);
        edit.clip=*edit.clips.begin();
        if(auto* dest=doc.find(edit.clip).first)edit.track=dest->id;
    }else if(preserve&&multiple&&edit.selected(id)){
        edit.clip=id;edit.track=t->id;
    }else selectClip(id);
    if(edit.clips.size()<2)edit.clips.clear();
}
void Studio::changeGroup(bool reverse){
    auto* primary=current();if(!primary)return;
    auto muted=!primary->muted;
    auto selection=session?edit:linked::expand(doc,edit,reverse?linked::Scope::Clips:linked::Scope::Levels);
    if(!session)for(auto& t:doc.tracks)if(t.frozen&&linked::group(doc,t.id))
        for(auto& c:t.clips)if(selection.selected(c.id))throw Error(tr("Сначала разморозьте связанные дорожки","Unfreeze linked tracks first"));
    bool touched=false;
    for(auto& t:doc.tracks)if(!t.frozen)for(auto& c:t.clips){
        if(!selection.selected(c.id)||(reverse&&c.midi))continue;
        if(!touched)rememberChange(reverse?tr("Реверс","Reverse"):tr("Заглушить","Mute"));
        touched=true;
        if(reverse)c.reverse=!c.reverse;else c.muted=muted;
    }
}
void Studio::splitClip(bool nearZero){
    auto selection=linked::expand(doc,edit);
    auto rows=rowsFor(doc,selection);
    if(!edit.clip&&!edit.range()&&linked::group(doc,edit.track)){
        auto region=edit;region.a=0;region.b=1;rows=rowsFor(doc,region);
    }
    const double at=transport.playing()?cursor:edit.cursor;
    for(int i=rows.first;i<=rows.last;++i)if(rows.contains(i)&&doc.tracks[i].frozen&&linked::group(doc,doc.tracks[i].id)){
        message(tr("Разморозьте связанные дорожки","Unfreeze linked tracks first"),true);return;
    }
    bool touched=false;
    auto split=[&](double pos){
        // Use the focused microphone as the common reference for the cut.
        std::map<int,double> anchors;
        if(nearZero)if(auto* g=linked::group(doc,edit.track))if(auto* c=current();c&&c->src&&pos>c->start&&pos<c->end())
            anchors[g->index]=fade::zero(*c,pos,doc.rate);
        for(int i=rows.first;i<=rows.last;++i){
            if(!rows.contains(i))continue;
            auto& t=doc.tracks[i];if(t.frozen)continue;
            vector<Id> points;
            for(auto& c:t.clips)if(!c.sessionOnly&&pos>c.start+minSpan&&pos<c.end()-minSpan&&
                (selection.range()||selection.selected(c.id)||!selection.clip))points.push_back(c.id);
            for(auto id:points){
                double cut=pos;
                if(nearZero)if(auto* source=t.find(id)){
                    if(auto* g=linked::group(doc,t.id)){
                        auto prior=anchors.find(g->index);
                        if(prior==anchors.end())cut=anchors[g->index]=fade::zero(*source,pos,doc.rate);
                        else cut=prior->second;
                    }else cut=fade::zero(*source,pos,doc.rate);
                }
                if(!touched){rememberChange(tr("Разделить клип","Split clip"));touched=true;}
                if(!edit.clip&&!edit.range())edit.clip=id;
                t.split(id,cut,doc);
            }
        }
    };
    if(edit.range()){split(edit.b);split(edit.a);}
    else split(at);
    if(!touched)message(tr("Поставьте курсор внутри выбранного клипа","Place the cursor inside the selected clip"));
}
void Studio::copy(bool cut){
    clipboard.material=selectedMaterial(doc,edit,session);
    if(!clipboard.material.empty()){
        if(cut)remove();
        else message(tr("Скопировано","Copied"),false,1.3);
    }
}
void Studio::paste(bool duplicate){
    auto data=duplicate?selectedMaterial(doc,edit,session):ArrangementCopy{};
    auto& material=duplicate?data:clipboard.material;
    if(material.empty())return;
    const double at=duplicate?material.origin+material.length:edit.cursor;
    int first=duplicate?material.first:track()?rowOf(doc,edit.track):int(doc.tracks.size());
    if(!duplicate&&!session&&material.anchoredTrack&&material.anchoredTrack==edit.track)
        first=std::max(0,first-material.anchor);
    rememberChange(duplicate?tr("Дублирование","Duplicate"):tr("Вставка","Paste"));
    pasteMaterial(doc,edit,material,at,first,session);
    if(autoFit)fit();
}
void Studio::remove(bool ripple){
    if(!track()&&!edit.range())return;
    rememberChange(edit.range()?tr("Удалить диапазон","Remove region"):tr("Удалить клип","Remove clip"));
    removeMaterial(doc,edit,ripple);
    normalizeSelection();
}
void Studio::slice(bool all){
    if(all){timeEdit(TimeEdit::Erase);return;}
    if(!edit.range())return;
    auto rows=rowsFor(doc,edit);
    for(int i=rows.first;i<=rows.last;++i)if(rows.contains(i)&&doc.tracks[i].frozen){
        message(tr("Разморозьте выбранные дорожки","Unfreeze selected tracks"),true);return;
    }
    rememberChange(tr("Обрезка по выделению","Crop selection"));
    for(int i=rows.first;i<=rows.last;++i){
        if(!rows.contains(i))continue;
        auto& t=doc.tracks[i];auto clips=t.portion(edit.a,edit.b,doc);
        for(auto& c:clips)c.moveTo(c.start+edit.a,doc);
        for(auto& c:t.clips)if(c.sessionOnly)clips.push_back(c);
        t.clips=std::move(clips);t.sort();
    }
    edit.clear();normalizeSelection();
}
void Studio::timeEdit(TimeEdit op){
    if(session||recording())return;
    if(op!=TimeEdit::Paste&&!edit.range()){message(tr("Сначала выделите время","Select time first"));return;}
    if(op==TimeEdit::Paste&&clipboard.material.empty())return;
    auto name=op==TimeEdit::Erase?tr("Удалить время","Delete time"):op==TimeEdit::Repeat?tr("Повторить время","Duplicate time"):
        op==TimeEdit::Paste?tr("Вставить со сдвигом","Paste time"):tr("Вставить тишину","Insert silence");
    if(std::any_of(doc.tracks.begin(),doc.tracks.end(),[](auto& t){return bool(t.frozen);})){
        message(tr("Сначала разморозьте дорожки","Unfreeze tracks first"),true);return;
    }
    rememberChange(name);
    editTime(doc,edit,op,&clipboard.material);
    normalizeSelection();if(autoFit)fit();
}
void Studio::joinSelection(){
    if(session||recording()||(!edit.range()&&!current()))return;
    if(transport.playing())pause();
    job(tr("Объединяю клипы","Consolidating clips"),[this,p=doc,e=edit](const Progress& cb)mutable{
        consolidate(p,e,paths,cb);
        return [this,p=std::move(p),e=std::move(e)]()mutable{
            rememberChange(tr("Объединить клипы","Consolidate"));
            doc=std::move(p);edit=std::move(e);waves.clear();normalizeSelection();
        };
    });
}
void Studio::toggleFreeze(Id id){
    auto* t=doc.track(id);if(!t)return;
    if(t->frozen){
        editTrack(id,tr("Разморозить","Unfreeze"),[](Track& t){t.frozen.reset();t.frozenFile.clear();});return;
    }
    if(t->midiOut.enabled()&&t->midiOut.hardwareOnly){
        message(tr("Запишите звук внешнего инструмента перед заморозкой или измените выход MIDI","Record the hardware instrument before freezing or change the MIDI output"),true,6);
        return;
    }
    if(t->end()<=0){message(tr("Нет клипов для заморозки","No clips to freeze"),true);return;}
    if(recorder.active()||recordMidi)return;
    stop();
    job(tr("Замораживаю дорожку","Freezing track"),[this,id,data=doc](const Progress& cb)mutable{
        data.capturePlugins(true);
        auto file=freezeTrack(std::move(data),id,paths,paths.data/"Freeze",[&](float v){progress(cb,.85f*v);});
        auto src=Source::read(file,paths.cache,[&](float v){progress(cb,.85f+.15f*v);});
        return [this,id,src]{
            editTrack(id,tr("Заморозить","Freeze"),[&](Track& t){t.frozen=src;t.frozenFile=src->file;});
            if(id==monitor.armed)monitor.armed=0;
            message(tr("Дорожка заморожена. Эффекты можно вернуть через меню дорожки.","Track frozen. You can unfreeze it in the track menu."));
        };
    });
}
void Studio::trackMenu(Id id,V where){
    auto* t=doc.track(id);if(!t)return;
    edit.track=id;
    if(!t->find(edit.clip))edit.clip=t->clips.empty()?0:t->clips.front().id;
    Choices m;
    m.emplace_back(tr("Переименовать","Rename"),[this,id]{
        prompt(tr("Имя дорожки","Track name"),doc.track(id)->name,[this,id](string v){editTrack(id,tr("Имя","Name"),[&](Track& t){t.name=v;});});
    },ic::Pencil,"F2");
    m.emplace_back(tr("Цвет","Color"),[this,id]{
        Choices list;
        constexpr Text names[]={{"Мята","Mint"},{"Лаванда","Lavender"},{"Синий","Blue"},{"Персик","Peach"},{"Роза","Rose"},{"Зелёный","Green"},{"Жёлтый","Yellow"},{"Голубой","Sky"}};
        for(int i=0;i<8;++i)list.emplace_back(names[i].get(),[this,id,i]{editTrack(id,tr("Цвет","Color"),[i](Track& t){t.color=i;});},ic::CircleDot,"",doc.track(id)->color==i,false,colors[i]);
        popup(std::move(list),mouse);
    },ic::Palette);
    m.emplace_back(string(tr("Выход · ","Output · "))+doc.bus(t->output)->name,[this,id,where]{outputMenu(id,{where.x,where.y,170,0});},ic::Route,"›");
    m.emplace_back(tr("Матрица посылов","Send matrix"),[this,id]{openSends(id);},ic::Grid2x2,"Ctrl Alt S");
    m.emplace_back(tr("Группы и маршрутизация","Groups and routing"),[this,id]{if(auto* t=doc.track(id))openRoutes(t->output);},ic::Network,"F3");
    m.emplace_back(tr("Связанный монтаж","Linked editing"),[this,id]{openLinks(id);},ic::Link2,"Ctrl Alt L",doc.linkFor(id)!=nullptr,recording());
    m.emplace_back(tr("Эффекты канала","Track devices"),[this,id]{focusBus(id,true);},ic::SlidersHorizontal);
    m.emplace_back(tr("Автоматизация","Automation"),[this,id,where]{if(auto* t=doc.track(id))chooseAutomation({where.x,where.y,170,0},*t);},ic::Spline);
    m.emplace_back(tr("Превратить в сэмплер","Load a sample"),[this,id]{selectSampler(id);},ic::Piano);
    m.emplace_back(t->frozen?tr("Разморозить","Unfreeze"):tr("Заморозить","Freeze"),[this,id]{toggleFreeze(id);},ic::Snowflake);
    m.emplace_back(tr("Выход MIDI…","MIDI output…"),[this]{openMidiOut();},ic::Cable,"Ctrl Shift O",t->midiOut.enabled(),recording());
    m.emplace_back(tr("Выравнивание громкости","Gain riding"),[this,id]{openRider(id);},ic::ChartSpline,"Ctrl Alt R");
    m.emplace_back(tr("Сдвиг и фаза…","Delay and phase…"),[this,id]{openPhase(id);},ic::AlignHorizontalSpaceAround,"Ctrl Shift F");
    m.emplace_back(tr("Автокроссфейды","Auto crossfades"),[this,id]{editTrack(id,tr("Кроссфейды","Crossfades"),[](Track& t){autoCrossfade(t,2);});},ic::GitMerge);
    m.emplace_back();
    m.emplace_back(tr("Поднять","Move up"),[this,id]{moveTrack(id,-1);},ic::ArrowUp);
    m.emplace_back(tr("Опустить","Move down"),[this,id]{moveTrack(id,1);},ic::ArrowDown);
    m.emplace_back(tr("Дублировать дорожку","Duplicate track"),[this,id]{cloneTrack(id);},ic::Copy);
    m.emplace_back(tr("Удалить дорожку","Delete track"),[this,id]{deleteTrack(id);},ic::Trash2,"",false,false,pal.red);
    popup(std::move(m),where);
}
void Studio::clipMenu(Id id,V where){
    auto [t,c]=doc.find(id);if(!t||!c)return;
    Choices m;
    m.emplace_back(tr("Открыть редактор","Edit clip"),[this,id]{selectClip(id,true);},ic::Pencil);
    m.emplace_back(tr("Огибающие","Envelopes"),[this,id]{selectClip(id,false);openClipCurves();},ic::Spline,"Ctrl Alt E",false,bool(t->frozen));
    m.emplace_back(tr("Название","Rename"),[this,id]{prompt(tr("Имя клипа","Clip name"),current()->name,[this,id](string v){editClip(id,tr("Имя","Name"),[&](Clip& c){c.name=v;});});},ic::Tag,"F2");
    m.emplace_back(c->muted?tr("Включить","Activate"):tr("Заглушить","Deactivate"),[this]{changeGroup();},ic::VolumeX,"0");
    m.emplace_back(tr("Зациклить клип","Loop clip"),[this]{toggleLoop();},ic::Repeat2,"Ctrl L");
    m.emplace_back();
    m.emplace_back(tr("Разделить у курсора","Split at cursor"),[this]{splitClip();},ic::Scissors,"Ctrl B");
    m.emplace_back(tr("Дублировать","Duplicate"),[this]{paste(true);},ic::Copy,"Ctrl D");
    m.emplace_back(tr("Объединить клипы","Consolidate"),[this]{joinSelection();},ic::Merge,"Ctrl Shift J");
    m.emplace_back(tr("Монтаж дублей","Comp takes"),[this]{openTakes();},ic::Layers,"Ctrl Shift R");
    m.emplace_back(tr("Копировать","Copy"),[this]{copy();},ic::Clipboard,"Ctrl C");
    if(!c->midi){
        m.emplace_back();
        m.emplace_back(tr("Фейды и переходы","Fades and crossfades"),[this,id]{openFades(id);},ic::GitMerge,"Ctrl Alt F",false,bool(t->frozen)||!c->src);
        m.emplace_back(tr("Реверс","Reverse"),[this]{changeGroup(true);},ic::FlipHorizontal,"R",c->reverse);
        m.emplace_back(tr("Нарезать на пэды","Slice to pads"),[this]{openSlicer();},ic::Grid2x2,"Ctrl J");
        m.emplace_back(tr("Спектральная чистка…","Spectral cleanup…"),[this]{openRepair();},ic::ScanLine,"Ctrl H");
        m.emplace_back(tr("Метки Warp","Warp markers"),[this]{warpDialog();},ic::AlignHorizontalSpaceAround,"Ctrl W");
        m.emplace_back(tr("Темп и высота","Time and pitch"),[this]{stretch();},ic::MoveHorizontal);
        m.emplace_back(tr("Разделить на дорожки…","Separate into stems…"),[this]{stemDialog();},ic::Split);
        m.emplace_back(tr("Определить ритм","Detect tempo and hits"),[this]{analyzeTempo();},ic::Timer);
        m.emplace_back(tr("Заменить исходник","Replace source"),[this,id]{relink(id);},ic::FileSearch);
    }
    m.emplace_back(tr("Удалить клип","Delete clip"),[this]{remove();},ic::Trash2,"Del",false,false,pal.red);
    popup(std::move(m),where);
}
}

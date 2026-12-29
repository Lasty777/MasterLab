#include "templates.hpp"
#include "audio/instruments.hpp"

namespace ml {
const TemplateInfo& starterInfo(Workspace page){
    static constexpr TemplateInfo entries[]={
        {{"Мастеринг","Mastering"},{"Стерео · Mid/Side · True Peak","Stereo · Mid/Side · True peak"},
          {"Добавьте готовый микс и откройте Ctrl + M для настройки тембра и ширины. F5 открывает банк референсов, F6 измеряет весь мастер.","Add your stereo mix. Open Ctrl + M for tone and width controls, F5 for references and F6 for full master analysis."},0},
        {{"Ритм и бас","Drums and bass"},{"Драм-машина · бас · клавиши","Drum machine · bass · keys"},
          {"Расставьте удары в сетке шагов. Два пустых MIDI-клипа уже подключены к Poly. Компрессор баса получает сигнал от ударных.","Add hits on the step grid. Two empty MIDI clips are ready to play Poly. Drums feed the bass compressor's sidechain."},1},
        {{"Синтез звука","Sound design"},{"Poly · арпеджиатор · 4 макроса","Poly · arpeggiator · 4 macros"},
          {"Играйте с клавиатуры начиная с A. Меняйте тембр в Poly, включите арпеджиатор в цепочке или двигайте макросы через Ctrl + M.","Play from the A key. Edit the Poly patch, turn on the arpeggiator in the rack or adjust the macros with Ctrl + M."},2},
        {{"Многодорожечный микс","Multitrack mix"},{"8 каналов · 3 группы","8 channels · 3 groups"},
          {"Перетащите партии на подготовленные дорожки. В микшере уже есть группы ритма, инструментов и вокала, а также два посыла.","Drop stems onto the prepared tracks. The mixer has rhythm, instruments and vocal groups plus two sends."},3},
        {{"Запись вокала","Vocal tracking"},{"Соло · дубли · бэки · минус","Lead · doubles · backing · bed"},
          {"Выберите вход через Ctrl + R и включите запись клавишей F9. Для отбора фраз из дублей нажмите Ctrl + Shift + R.","Choose the input with Ctrl + R and start recording with F9. Open Ctrl + Shift + R to comp phrases from different takes."},4},
        {{"Живой сет","Live set"},{"4 сцены · 4 инструмента","4 scenes · 4 instruments"},
          {"Заполните пустые клипы нотами. Запускайте сцены в такт или записывайте переключения клавишей F9. Tab вернёт аранжировку.","Enter notes in the empty clips. Launch scenes in sync or record your launches with F9. Press Tab for the arrangement."},5},
        {{"Подкаст","Podcast"},{"2 микрофона · перебивки · фон","2 speakers · cues · bed"},
          {"Загрузите дорожки диалога или запишите их по очереди. Подложка приглушается по голосу ведущего. Целевая громкость −16 LUFS.","Drop in the dialogue tracks or record each in turn. The host's voice ducks the background bed. The target is −16 LUFS."},6},
        {{"Звук для видео","Audio for video"},{"48 кГц · речь · музыка · шумы","48 kHz · speech · music · Foley"},
          {"Перенесите видео на первую дорожку для извлечения звука. Добавьте речь, атмосферу и эффекты. Экспорт создаст звуковой файл.","Drop video on the first track to extract audio, then add speech, ambience and effects. Export produces an audio file."},7}
    };
    static_assert(std::size(entries)==int(Workspace::Count));
    return entries[clamp(int(page),0,int(Workspace::Count)-1)];
}
namespace {
void voice(Track& t){
    t.fx={Fx::Filter,Fx::Eq,Fx::Comp,Fx::DeEss};t.mono=true;t.volume=-3.f;
    t.fx[0].p[0]=76;t.fx[2].p[1]=2.5f;t.fx[2].p[2]=9;
}
void knob(Bus& b,int i,Id slot,int arg,Text title,float lo,float hi){
    auto& link=b.mapMacro(i,slot,arg);
    auto* m=findSlot(b.fx,slot);
    auto def=link.range(*m);
    float a=def.normalized(lo),z=def.normalized(hi),v=def.normalized(m->p[arg]);
    link.low=lo;link.high=hi;
    b.macros.dials[i].name=title.get();b.macros.dials[i].value=clamp(100*(v-a)/(z-a),0.f,100.f);
}
}
Project createStarter(Workspace page,const Preferences& prefs){
    Project p;
    p.title=starterInfo(page).title.get();
    p.rate=prefs.rate;p.target=prefs.target;p.ceiling=prefs.ceiling;
    p.master.fx={Fx::Eq,Fx::Limiter};
    auto add=[&](Text name,Id group=0)->Track&{
        auto& t=p.addTrack(name.get());t.output=group;return t;
    };
    auto midi=[&](Text name,int preset,int bars,int count=1)->Track&{
        auto& t=add(name);
        if(preset>=0){
            auto& m=t.fx.emplace_back(Fx::Poly);synth::load(m,preset);t.activate(Instrument::Poly,m.id);
        }else t.instrument=Instrument::Drums;
        for(int i=0;i<count;++i){
            auto& c=t.clips.emplace_back(Clip::pattern(0,bars*p.signature.quarters(),p.bpm));
            c.scene=i;c.name=t.name+(count>1?fmt(" %02d",i+1):"");
            c.sessionOnly=count>1;
        }
        t.volume=-4;
        return t;
    };
    switch(page){
    case Workspace::Master:{
        auto& b=p.master;
        b.fx={Fx::Eq,Fx::Dynamic,Fx::Comp,Fx::Tilt,Fx::Stereo,Fx::FourBand,Fx::Saturate,Fx::Clipper,Fx::Limiter};
        b.fx[0].p[4]=1;b.fx[0].p[6*7+4]=2;
        for(int i:{1,2,5,6,7})b.fx[i].enabled=false;
        b.fx[6].oversampling=4;b.fx[7].oversampling=4;
        knob(b,0,b.fx[3].id,0,{"Тон","Tone"},-3,3);
        knob(b,1,b.fx[4].id,0,{"Ширина","Width"},60,140);
        knob(b,2,b.fx[0].id,1,{"Низ Mid","Mid lows"},-4,4);
        knob(b,3,b.fx[0].id,43,{"Верх Side","Side highs"},-4,4);
        b.macros.store(0,tr("Исходный","Neutral"));
        break;
    }
    case Workspace::Beat:{
        auto drums=midi({"Ударные","Drums"},-1,2).id;
        auto& bass=midi({"Бас","Bass"},2,2);
        auto& duck=bass.fx.emplace_back(Fx::Comp);duck.sidechain=drums;duck.p[0]=-23;duck.p[2]=4;
        auto& keys=midi({"Клавиши","Keys"},8,2);keys.sends[0].amount=.13f;
        p.loop=true;p.loopEnd=2*p.bar();
        break;
    }
    case Workspace::Poly:{
        auto& t=midi({"Синтезатор","Synth"},6,4);
        t.fx.insert(t.fx.begin(),Slot(Fx::Arp));t.fx.front().enabled=false;
        t.fx.emplace_back(Fx::Chorus).mix=.12f;t.sends[0].amount=.12f;t.sends[1].amount=.07f;
        auto id=t.fx[1].id;
        knob(t,0,id,synth::Cutoff,{"Частота","Cutoff"},120,18000);
        knob(t,1,id,synth::PM,{"Фаза","Phase"},0,55);
        knob(t,2,id,synth::Release,{"Хвост","Tail"},30,4100);
        knob(t,3,id,synth::Spread,{"Стерео","Stereo"},0,100);
        t.macros.store(0,tr("Исходный","Initial"));
        p.loop=true;p.loopEnd=4*p.bar();
        break;
    }
    case Workspace::Mix:{
        auto rhythm=p.addGroup(tr("Ритм","Rhythm")).id;
        auto harmony=p.addGroup(tr("Инструменты","Instruments")).id;
        auto vocals=p.addGroup(tr("Вокал","Vocals")).id;
        for(auto& g:p.groups){g.fx={Fx::Eq,Fx::Comp};g.fx[1].enabled=false;}
        for(auto title:{Text{"Бочка","Kick"},Text{"Малый","Snare"},Text{"Перкуссия","Percussion"},Text{"Бас","Bass"}})add(title,rhythm).fx={Fx::Eq};
        add({"Гармония","Harmony"},harmony).fx={Fx::Eq};
        add({"Мелодия","Melody"},harmony).fx={Fx::Eq};
        add({"Лид-вокал","Lead vocal"},vocals).fx={Fx::Eq};
        add({"Бэк-вокал","Backing vocal"},vocals).fx={Fx::Eq};
        for(auto& t:p.tracks)t.volume=-6;
        break;
    }
    case Workspace::Vocals:{
        auto bus=p.addGroup(tr("Вокал","Vocals")).id;
        voice(add({"Лид-вокал","Lead vocal"},bus));
        for(int i=0;i<2;++i){
            auto& t=add(i?Text{"Дубль R","Double R"}:Text{"Дубль L","Double L"},bus);
            voice(t);t.pan=i?.55f:-.55f;t.volume=-9;t.sends[0].amount=.12f;
        }
        auto& backing=add({"Бэк-вокал","Backing vocal"},bus);
        voice(backing);backing.sends[0].amount=.16f;backing.volume=-10;
        add({"Минус","Backing track"}).volume=-7;
        p.groups.front().fx={Fx::Eq,Fx::Comp};p.groups.front().fx[1].enabled=false;
        break;
    }
    case Workspace::Live:{
        p.bpm=124;
        midi({"Ударные","Drums"},-1,1,4);
        midi({"Бас","Bass"},3,2,4);
        midi({"Пэд","Pad"},13,4,4).sends[0].amount=.23f;
        midi({"Лид","Lead"},4,2,4).sends[1].amount=.14f;
        const Text scenes[]={{"Вступление","Intro"},{"Секция A","Part A"},{"Секция B","Part B"},{"Финал","Outro"}};
        for(int i=0;i<4;++i){p.scenes[i].name=scenes[i].get();p.scenes[i].color=i;}
        break;
    }
    case Workspace::Speech:{
        p.target=-16;
        auto talk=p.addGroup(tr("Диалог","Dialogue")).id;
        auto& host=add({"Ведущий","Host"},talk);voice(host);
        auto key=host.id;voice(add({"Гость","Guest"},talk));
        auto& bed=add({"Подложка","Bed"});bed.volume=-12;
        auto& comp=bed.fx.emplace_back(Fx::Comp);comp.sidechain=key;comp.p[0]=-26;comp.p[1]=3;comp.p[3]=340;
        add({"Перебивки","Cues"}).volume=-7;
        break;
    }
    case Workspace::Picture:{
        p.rate=48000;
        auto fx=p.addGroup(tr("Пространство","Ambience")).id;
        add({"Звук из видео","Video audio"}).fx={Fx::Eq,Fx::Utility};
        voice(add({"Закадровая речь","Voice-over"}));
        add({"Атмосфера","Ambience"},fx).volume=-6.f;
        add({"Шумы","Foley"},fx).sends[0].amount=.1f;
        add({"Музыка","Music"}).volume=-7.f;
        break;
    }
    default:break;
    }
    p.master.fx.back().p[1]=p.ceiling;
    p.validateRouting();return p;
}
Project extractLayout(Project p,bool keepClips){
    if(keepClips)return p;
    p.album={};p.markers.clear();p.references={};p.referenceIndex=0;
    p.loop=false;p.loopStart=p.loopEnd=0;p.versions={};
    for(auto& t:p.tracks){
        t.clips.clear();t.takes.clear();t.frozen.reset();t.frozenFile.clear();
    }
    p.eachBus([](Bus& b){
        for(auto& l:b.lanes)l.points.clear();
        std::erase_if(b.lanes,[](auto& l){return l.midiCC<0;});
    });
    return p;
}
Path storeTemplate(Project p,const Paths& paths,string name,bool keepClips,const Progress& cb){
    auto dest=availableName(paths.data/"Templates",name,".mlab");
    p=extractLayout(std::move(p),keepClips);p.title=utf8(dest.stem());
    p.capturePlugins(true);
    collectProject(std::move(p),dest,cb);
    return dest;
}
vector<Path> userTemplates(const Paths& paths){
    vector<Path> list;std::error_code ec;
    for(fs::directory_iterator it(paths.data/"Templates",ec),end;it!=end&&!ec;it.increment(ec))
        if(it->is_regular_file(ec)&&ext(it->path())==".mlab")list.push_back(it->path());
    std::sort(list.begin(),list.end());return list;
}
}

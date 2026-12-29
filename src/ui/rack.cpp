#include "studio.hpp"
#include "audio/quality.hpp"
namespace ml::ui {
namespace {
const char* symbol(Fx type){
    switch(type){
        case Fx::Eq:case Fx::Tilt:case Fx::Dynamic:return ic::ChartSpline;
        case Fx::Graphic:return ic::SlidersVertical;
        case Fx::Filter:return ic::ListFilter;
        case Fx::FourBand:case Fx::Comp:case Fx::Multiband:case Fx::Gate:return ic::ChevronsDownUp;
        case Fx::DeEss:case Fx::Transient:return ic::Activity;
        case Fx::Saturate:case Fx::Exciter:return ic::Flame;
        case Fx::Rotate:case Fx::Stereo:case Fx::Imager:case Fx::Bass:return ic::AudioLines;
        case Fx::Clipper:case Fx::Limiter:return ic::ShieldCheck;
        case Fx::Arp:return ic::ChartNoAxesColumn;
        case Fx::Poly:return ic::Piano;
        case Fx::Plugin:return ic::Plug;
        case Fx::Spectral:return ic::AudioLines;
        case Fx::Parallel:return ic::GitFork;
        case Fx::Convolution:return ic::AudioWaveform;
        case Fx::Echo:return ic::AudioLines;
        case Fx::Room:return ic::Box;
        default:return ic::Waves;
    }
}
}
void Studio::focusBus(Id id,bool devices){
    rackId=id;
    auto& fx=bus().fx;
    auto* slot=findSlot(fx,lastSelected[bus().id]);
    if(!slot){
        for(auto& m:fx)if(m.type==Fx::Eq){slot=&m;break;}
        if(!slot&&!fx.empty())slot=&fx.front();
    }
    focusFx(slot?slot->id:0);
    rackScroll=0;
    for(int i=0;i<int(fx.size());++i)if(fx[i].id==selectedSlot&&i>4)rackScroll=i-4;
    if(devices)tabId=Tab::Devices;
}
void Studio::focusFx(Id id){
    if(id!=selectedSlot){
        plugParams.clear();refreshParams=true;pluginPage=0;pluginRevision=-1;pluginScroll=0;
    }
    lastSelected[bus().id]=selectedSlot=id;
}
void Studio::rack(R r){
    bool showChain=tabId==Tab::Devices;
    float side=clamp(r.w*.177f,192.f,238.f);
    if(showChain){
        R l=r.left(side);
        rackArea=l;panel(l);
        R top=l.top(compact?36:41).pad(8,5);
        auto& currentBus=bus();
        R name=top.left(top.w-34);
        bool master=isMaster();
        if(select(name,currentBus.name,tr("Цепочка выбранного канала","Select the channel to edit"),master?pal.mint:pal.text))rackMenu(name);
        if(icon(top.end(29),ic::Power,tr("Обход всей цепочки","Bypass entire chain"),false,currentBus.bypass?pal.faint:pal.mint)){
            rememberChange(tr("Обход эффектов","Bypass effects"));currentBus.bypass=!currentBus.bypass;
        }
        box(l.sub(1,top.bottom()-l.y+5,l.w-2,1),pal.line);
        R foot=l.foot(compact?44:49).pad(9,8);
        R list{l.x+8,top.bottom()+12,l.w-16,foot.y-top.bottom()-20};
        auto& slots=currentBus.fx;
        float h=clamp((list.h-3)/6.f,27.f,42.f);
        int visible=std::max(1,int(list.h/h));
        scroll(list,rackScroll,int(slots.size()),visible);
        if(slots.empty())text(list,tr("Цепочка пуста","No devices yet"),14,pal.muted,Regular,Center);
        for(int i=rackScroll;i<int(slots.size())&&i<rackScroll+visible;++i){
            auto& m=slots[i];
            R row=list.sub(0,(i-rackScroll)*h,list.w,h-3);
            bool on=m.id==selectedSlot;
            C tint=(m.missing()||(m.impulse&&m.impulse->missing()))?pal.red:on?pal.accent:m.enabled?pal.text:pal.faint;
            if(hot(row)||on)box(row,on?blend(pal.panel,pal.accent,.16f):pal.control,5);
            else box(row,alpha(pal.head,185),5);
            auto toggle=row.left(29);
            if(icon(toggle,ic::Power,m.enabled?tr("Выключить эффект","Bypass device"):tr("Включить эффект","Enable device"),false,m.enabled?pal.mint:pal.faint,14)){
                toggleDevice(m);
            }
            auto label=row.sub(30,0,row.w-58,row.h);
            if(m.parent){
                auto col=colors[clamp(m.branch,0,3)];
                auto badge=label.left(21);box(badge.pad(1,std::max(1.f,(badge.h-19)*.5f)),alpha(col,36),4);
                text(badge,fmt("%c",'A'+m.branch),12.5f,col,Strong,Center);
            }else glyph(label.left(21),symbol(m.type),tint,15);
            text(label.sub(27,0,label.w-27,row.h),m.type==Fx::Poly?"Poly":m.name(),13.5f,tint,Strong);
            if(hot(label)){pointer();hint(label,m.type==Fx::Plugin?m.info.vendor+" · "+m.info.label():device(m.type).summary.get());}
            if(hit(label)){
                focusFx(m.id);startDrag(690,float(i));
                if(dbl&&m.plugin)editor(m);
                if(dbl&&m.type==Fx::Parallel)openParallel(m.id);
            }
            if(context(row)||icon(row.end(26),ic::Ellipsis,tr("Меню устройства","Device actions"),false,on?pal.accent:pal.faint,15))moduleMenu(mouse,m.id);
        }
        if(active(690)&&over(list)){
            int next=clamp(int((mouse.y-list.y)/h)+rackScroll,0,int(slots.size())-1);
            if(next!=int(drag.value)){
                float y=list.y+h*(next-rackScroll+(next>drag.value?1:0))-2;
                box({list.x,y,list.w,2},pal.accent);
                if(released)defer([this,id=selectedSlot,d=next-int(drag.value)]{moveFx(id,d);});
            }
        }
        scrollbar(list.end(4).shift(5),rackScroll,int(slots.size()),visible);
        if(button(foot.left(foot.w-117),ic::Plus,foot.w<211?"":tr("Добавить","Add"),Active,tr("Добавить эффект или VST · Ctrl + F","Add a device or VST · Ctrl + F"),14)){
            effectsPage=0;show(Window::Effects);
        }
        if(button(foot.end(112).left(34),ic::Waves,{},currentBus.macros.modulators.empty()?Fill:Active,tr("Модуляция · Ctrl + Shift + U","Modulation · Ctrl + Shift + U"),17))openMotion();
        if(button(foot.end(73).left(34),ic::CircleGauge,{},currentBus.macros.mappings.empty()?Fill:Active,tr("Макросы цепочки · Ctrl + M","Rack macros · Ctrl + M"),17))openMacros();
        if(button(foot.end(34),ic::Layers,{},Fill,tr("Пресеты цепочки","Rack presets"),17))show(Window::Presets);
        r=r.end(r.w-side-6);
    }
    panel(r);
    const float h=compact?36:41;
    auto nav=r.top(h).pad(8,0);
    const struct {Tab t;const char* symbol;Text title;} tabs[]={
        {Tab::Devices,ic::SlidersHorizontal,{"Эффекты","Devices"}},{Tab::Spectrum,ic::ChartArea,{"Спектр","Spectrum"}},
        {Tab::Spectrogram,ic::ChartNoAxesColumn,{"Сонограмма","Spectrogram"}},{Tab::Loudness,ic::Activity,{"Громкость","Loudness"}},
        {Tab::Mixer,ic::SlidersVertical,{"Микшер","Mixer"}},{Tab::Clip,ic::AudioWaveform,{"Клип","Clip"}},
        {Tab::Piano,ic::Piano,{"Ноты","Piano roll"}},{Tab::Steps,ic::Grid2x2,{"Шаги","Steps"}}};
    float total=0;
    for(auto& e:tabs)total+=width(e.title.get(),13.5f,Strong)+20;
    float x=nav.x,room=nav.w-41;
    bool symbols=total+22*8<room;
    for(auto& e:tabs){
        float w=width(e.title.get(),13.5f,Strong)+20;
        w=symbols?w+22:w*std::min(room/total,1.08f);
        if(tab({x,nav.y,w,h},symbols?e.symbol:nullptr,e.title.get(),tabId==e.t)){
            tabId=e.t;
            if(tabId==Tab::Piano||tabId==Tab::Steps){
                if(auto* c=current();!c||!c->midi){
                    for(auto& t:doc.tracks)if(auto it=std::find_if(t.clips.begin(),t.clips.end(),[](auto& c){return c.midi;});it!=t.clips.end()){
                        selectClip(it->id);break;
                    }
                }
            }
        }
        x+=w;
    }
    if(icon({nav.right()-27,nav.cy()-13,27,26},expand?ic::Minimize2:ic::Expand,tr("Развернуть редактор · Shift + Tab","Expand editor · Shift + Tab"),expand))expand=!expand;
    box({r.x+1,r.y+h,r.w-2,1},pal.line);
    auto body=r.foot(r.h-h-2).inset(2);
    clip(body);
    switch(tabId){
        case Tab::Devices:devicesPanel(body);break;
        case Tab::Mixer:mixer(body);break;
        case Tab::Piano:roll(body);break;
        case Tab::Steps:steps(body);break;
        case Tab::Clip:clipPanel(body);break;
        default:analytics(body);break;
    }
    unclip();
}
void Studio::rackMenu(R r){
    Choices list;
    auto add=[&](Bus& b,const char* sym){
        list.emplace_back(b.name,[this,id=b.id]{focusBus(id);},sym,"",bus().id==b.id);
    };
    add(doc.master,ic::AudioWaveform);list.emplace_back();
    for(auto& t:doc.tracks)add(t,ic::AudioLines);
    if(!doc.tracks.empty())list.emplace_back();
    for(auto& g:doc.groups)add(g,ic::FolderTree);
    if(!doc.groups.empty())list.emplace_back();
    for(auto& a:doc.returns)add(a,ic::CornerDownRight);
    list.emplace_back();
    list.emplace_back(tr("Посылы и возвраты","Sends and returns"),[this]{openSends();},ic::Grid2x2,"Ctrl Alt S");
    list.emplace_back(tr("Маршрутизация","Routing"),[this]{openRoutes();},ic::Network,"F3");
    pop(std::move(list),r,208);
}
void Studio::moduleMenu(V where,Id id){
    auto* m=findSlot(bus().fx,id);
    if(!m)return;
    focusFx(id);
    Choices list;
    if(m->type==Fx::Parallel||m->parent)list.emplace_back(tr("Настроить цепи…","Edit chains…"),[this,id]{openParallel(id);},ic::GitFork,"Ctrl Shift K");
    if(m->branchable()){
        list.emplace_back(tr("Назначение цепи…","Chain routing…"),[this,id,where]{parallelOptions(id,where);},ic::Route,"›");
        if(!m->parent)list.emplace_back(tr("Добавить параллельную обработку","Wrap in parallel chains"),[this,id]{openParallel(id,true);},ic::GitFork);
    }
    if(m->type==Fx::Plugin){
        list.emplace_back(tr("Интерфейс VST","Plug-in window"),[this]{if(auto* m=effect())editor(*m);},ic::AppWindow);
        list.emplace_back(tr("Перезагрузить","Reload"),[this,id]{reloadPlugin(bus().id,id);},ic::RefreshCw);
    }else{
        list.emplace_back(tr("Сбросить параметры","Reset device"),[this]{if(auto* fx=effect()){rememberChange(fx->name());fx->reset();}},ic::RotateCcw);
        if(m->type!=Fx::Parallel)list.emplace_back(tr("Дублировать","Duplicate"),[this]{if(auto* fx=effect()){auto copy=*fx;copy.id=newId();insertFx(copy);}},ic::Copy);
    }
    list.emplace_back(tr("Поднять","Move up"),[this,id]{moveFx(id,-1);},ic::ArrowUp);
    list.emplace_back(tr("Опустить","Move down"),[this,id]{moveFx(id,1);},ic::ArrowDown);
    list.emplace_back();
    list.emplace_back(m->type==Fx::Parallel?tr("Развернуть последовательно","Unpack to serial"):tr("Удалить","Remove"),[this,id]{deleteFx(id);},ic::Trash2,"",false,false,pal.red);
    popup(std::move(list),where);
}
void Studio::toggleDevice(Slot& m){
    rememberChange(m.name());
    if(auto* t=doc.track(bus().id);t&&m.generator()&&!m.enabled){
        t->activate(m.type==Fx::Poly?Instrument::Poly:Instrument::External,m.id);
        return;
    }
    m.enabled=!m.enabled;
}
static int stage(const Slot& m){return m.type==Fx::Arp?0:m.generator()?1:2;}
void Studio::moveFx(Id id,int delta){
    auto& chain=bus().fx;
    auto* slot=findSlot(chain,id);
    if(!slot||chain.size()<2)return;
    auto i=int(slot-chain.data()),end=clamp(i+delta,0,int(chain.size())-1);
    if(slot->parent){
        while(end!=i&&(chain[end].parent!=slot->parent||chain[end].branch!=slot->branch))end+=end>i?-1:1;
    }else{
        while(i!=end&&stage(chain[end])!=stage(*slot))end+=end>i?-1:1;
        if(chain[end].parent&&chain[end].parent==slot->id&&end>i){
            while(end<int(chain.size())&&chain[end].parent==slot->id)++end;
            if(end>=int(chain.size()))return;
        }
        if(chain[end].parent){
            if(auto* root=findSlot(chain,chain[end].parent))end=int(root-chain.data());
        }
    }
    if(i==end)return;
    rememberChange(tr("Порядок эффектов","Device order"));
    int step=i<end?1:-1;
    while(i!=end){std::swap(chain[i],chain[i+step]);i+=step;}
    split::order(chain);
}
void Studio::deleteFx(Id id){
    auto& b=bus();
    rememberChange(tr("Удалить эффект","Remove effect"));
    auto* victim=findSlot(b.fx,id);bool generator=victim&&victim->generator();
    std::erase_if(b.fx,[id](auto& m){return m.id==id;});
    split::order(b.fx);
    if(generator)if(auto* t=doc.track(b.id))t->syncInstrument();
    std::erase_if(b.lanes,[id](auto& l){return l.slot==id;});
    b.pruneMacros();
    focusBus(b.id);
}
void Studio::insertFx(Slot m,bool instrument){
    auto& b=bus();
    if(b.fx.size()>=maxSlots)throw Error(tr("Слишком много устройств","Rack is full"));
    instrument|=m.generator();
    auto* track=doc.track(b.id);
    bool midi=instrument||m.type==Fx::Arp;
    if(midi&&!track)throw Error(tr("Выберите дорожку для MIDI","Choose a MIDI track"));
    if(midi&&track->frozen)throw Error(tr("Сначала разморозьте дорожку","Unfreeze this track first"));
    rememberChange(m.name());
    auto id=m.id;
    auto at=b.fx.end();
    if(midi){
        if(!recording()){
            panic();keyboard=true;monitor.armed=track->id;
        }
        if(instrument){
            m.enabled=true;
            track->activate(m.type==Fx::Poly?Instrument::Poly:Instrument::External,m.id);
        }
        at=std::find_if(b.fx.begin(),b.fx.end(),[](auto& f){return f.type!=Fx::Arp;});
    }else if(!b.fx.empty()&&!b.fx.back().parent&&b.fx.back().type==Fx::Limiter&&m.type!=Fx::Limiter)at=b.fx.end()-1;
    bool group=m.type==Fx::Parallel;
    b.fx.insert(at,std::move(m));split::order(b.fx);focusFx(id);tabId=Tab::Devices;
    if(group)openParallel(id);
    rackScroll=std::max(0,int(findSlot(b.fx,id)-b.fx.data())-4);
}
void Studio::loadRack(const Path& file){
    auto local=prefs;local.rate=doc.rate;
    Macros data;
    auto fx=loadPreset(file,paths,local,&data);
    applyPreset(std::move(fx),std::move(data));
}
void Studio::applyPreset(Chain chain,Macros data){
    auto& b=bus();
    if(!doc.track(b.id)&&std::any_of(chain.begin(),chain.end(),[](auto& m){return stage(m)<2;}))
        throw Error(tr("Пресет с инструментом требует отдельной дорожки","Select a track for this instrument rack"));
    rememberChange(tr("Цепочка эффектов","Device rack"));
    b.fx=std::move(chain);b.macros=std::move(data);macro={};
    if(auto* t=doc.track(b.id))t->syncInstrument();
    std::erase_if(b.lanes,[](auto& l){return l.target==Target::Parameter||l.target==Target::Macro;});
    focusBus(b.id,true);
}
void Studio::devicesPanel(R r){
    Slot* fx=effect();
    if(!fx&&!bus().fx.empty()){focusBus(bus().id);fx=effect();}
    if(fx){effectPanel(r,*fx);return;}
    auto* t=doc.track(bus().id);
    auto midi=t&&std::any_of(t->clips.begin(),t->clips.end(),[](const Clip& c){return c.midi;});
    if(midi){
        instrument(r.top(std::min(r.h*.45f,150.f)).inset(9),*t);
        r=r.foot(r.h-std::min(r.h*.45f,150.f));
    }
    glyph({r.cx()-28,r.cy()-57,56,41},ic::Blocks,pal.muted,28);
    text({r.x,r.cy()-10,r.w,20},tr("Добавьте устройство на канал","Add a device to this channel"),16,pal.text,Strong,Center);
    if(button({r.cx()-147,r.cy()+26,142,32},ic::Plus,tr("Эффекты","Devices"),Active)){effectsPage=0;show(Window::Effects);}
    if(button({r.cx()+5,r.cy()+26,142,32},ic::Plug,"VST2 / VST3",Fill)){effectsPage=1;show(Window::Effects);}
}
void Studio::effectPanel(R r,Slot& m){
    float h=compact?32:39;
    R head=r.top(h).pad(9,0);
    if(icon({head.x,head.cy()-13,27,26},ic::Power,tr("Обход эффекта","Bypass device"),false,m.enabled?pal.mint:pal.faint)){
        toggleDevice(m);
    }
    float right=head.right();
    auto take=[&](float w){right-=w+5;return R{right,head.cy()-12,w,24};};
    if(icon(take(26),ic::Ellipsis,tr("Действия","Actions")))moduleMenu(mouse,m.id);
    if(m.type!=Fx::Plugin&&icon(take(26),ic::RotateCcw,tr("Сбросить параметры","Reset device"))){
        rememberChange(m.name());m.reset();
    }
    if(m.type!=Fx::Limiter&&m.type!=Fx::Arp){
        float value=m.mix*100;
        auto target=take(60);
        if(field(target,value,valueParam("Mix",0,100,device(m.type).mix*100,1,Unit::Percent),true,tr("Доля эффекта","Dry/Wet"),pal.accent,false))m.mix=value*.01f;
        mappedIndicator(target,m,-1);
        if(context(target))quickMacro(m.id,-1);
        text(take(32),"Mix",12,pal.muted,Strong,Right);
    }
    if(m.parent){
        if(button(take(61),ic::GitFork,fmt("%c",'A'+m.branch),Fill,tr("К параллельным цепям","Back to chains"),13,colors[clamp(m.branch,0,3)]))openParallel(m.id);
    }
    if(m.type==Fx::Parallel&&button(take(131),ic::GitFork,tr("Настроить","Edit chains"),Active,"Ctrl + Shift + K"))openParallel(m.id);
    if(m.type==Fx::Poly)synthPreset(take(std::min(212.f,r.w*.32f)),m);
    if(m.type==Fx::Poly||m.type==Fx::Arp){
        if(auto* t=doc.track(bus().id)){
            bool on=keyboard&&monitor.armed==t->id;
            if(icon(take(28),ic::Keyboard,tr("Компьютерная MIDI-клавиатура · K","Computer MIDI keyboard · K"),on)&&!recording()){
                panic();keyboard=!on;monitor.armed=on?0:t->id;graphDirty=true;
            }
        }
        if(m.type==Fx::Poly&&r.w>720&&button(take(87),ic::ChartNoAxesColumn,"Arp",Fill,tr("Арпеджиатор · Ctrl + Shift + A","Arpeggiator · Ctrl + Shift + A")))
            defer([this,id=bus().id]{openInstrument(Fx::Arp,id);});
        if(m.type==Fx::Arp){
            bool valid=current()&&current()->midi&&track()&&track()->id==bus().id;
            if(button(take(146),ic::ListMusic,tr("В MIDI-клип","Print to MIDI"),valid?Active:Disabled,
                tr("Копия выбранного клипа на новой дорожке с текущими настройками арпеджиатора","Print the selected clip to a new track using the current arpeggiator settings")))
                defer([this]{arpPrint();});
        }
    }
    if(m.type==Fx::Eq){
        if(icon(take(27),meters.frozen?ic::Play:ic::Pause,tr("Пауза спектра","Freeze spectrum"),meters.frozen))meters.frozen=!meters.frozen;
        auto trace=[&](string_view title,bool& on,C col){
            R b=take(71);if(hot(b))pointer();if(hit(b))on=!on;
            circ(b.x+7,b.cy(),3.f,on?col:pal.border);
            text(b.sub(16,0,55,24),title,12,on?pal.text:pal.faint,Strong);
        };
        if(r.w>795&&icon(take(27),ic::ScanSearch,tr("Показать частотные пики · Удерживайте Shift над графиком","Show spectral peaks · Hold Shift over the plot"),peakCapture.locked,pal.mint)){
            peakCapture.locked=!peakCapture.locked;
            peakCapture.seen=0;peakCapture.slot=0;
        }
        if(r.w>735){trace(tr("После","Post"),meters.showPost,pal.mint);trace(tr("До","Pre"),meters.showPre,pal.accent);}
        if(r.w>853||(r.w>632&&r.w<=735))sourcePicker(take(124),true);
        if(r.w>582){
            auto analysis=take(26);
            if(icon(analysis,ic::ChartArea,tr("Спектр на входе и выходе эффекта","Device input and output spectra")))fftSettings(analysis);
        }
    }
    if((m.type==Fx::Spectral||m.type==Fx::FourBand||m.type==Fx::Comp||m.type==Fx::Gate||m.type==Fx::Echo||m.type==Fx::Convolution||m.type==Fx::Dynamic||m.type==Fx::DeEss||(m.type==Fx::Plugin&&m.plugin&&m.plugin->hasSidechain()))&&!doc.tracks.empty()){
        R side=take(std::min(175.f,head.w*.25f));
        auto* src=doc.track(m.sidechain);
        if(select(side,src?src->name:"Sidechain",tr("Источник боковой цепи","Sidechain source"))){
            Choices opts;
            auto add=[&](Id id,const string& name){
                opts.emplace_back(name,[this,id]{if(auto* m=effect()){rememberChange("Sidechain");m->sidechain=id;}},nullptr,"",id==m.sidechain);
            };
            add(0,tr("Свой сигнал","Internal"));
            for(auto& t:doc.tracks)if(t.id!=bus().id)add(t.id,t.name);
            pop(std::move(opts),side,201);
        }
    }
    for(auto& map:bus().macros.mappings)if(map.on&&map.slot==m.id){
        if(icon(take(27),ic::CircleGauge,tr("Связанные макросы · Ctrl + M","Linked macros · Ctrl + M"),true,colors[map.macro%8],16))openMacros(map.macro);
        break;
    }
    if(phaseChoice(m.type)){
        const bool automatic=phaseAutomated(m,bus());
        auto r=take(96);
        const char* labels[]={"IIR","FIR 2k","FIR 8k","FIR 16k"};
        if(select(r,automatic&&m.phase?"IIR · Auto":labels[m.phase],automatic?
                tr("При автоматизации полос используется IIR","Band automation uses IIR processing"):
                tr("Фаза эквалайзера и длина фильтра","EQ phase and filter length"))){
            Choices rows;
            for(int i=0;i<4;++i){
                Slot copy=m;copy.phase=i;copy.enabled=true;
                auto label=i?fmt(tr("Линейная · %d отсч.","Linear · %d taps"),linearLength(copy)):tr("Минимальная · IIR","Minimum · IIR");
                rows.emplace_back(label,[this,i]{if(auto* e=effect()){rememberChange(e->name());e->phase=i;}},
                    nullptr,fmt(tr("%.1f мс","%.1f ms"),latencyOf(copy,doc.rate)*1000./doc.rate),i==m.phase);
            }
            pop(std::move(rows),r,272);
        }
    }else if(rateChoice(m.type)){
        auto r=take(85);
        if(select(r,fmt("OS  %d×",oversample(m)),m.type==Fx::Limiter?
            tr("Передискретизация мягкого среза до ограничения","Oversample the soft clip stage before limiting"):
            tr("Передискретизация для снижения алиасинга","Oversampling to reduce aliasing"))){
            Choices rows;
            for(int n:{1,2,4,8}){
                Slot copy=m;copy.enabled=true;copy.oversampling=n;
                rows.emplace_back(n>1?fmt(tr("Передискретизация %d×","Oversampling %d×"),n):tr("Выкл. · 1×","Off · 1×"),
                    [this,n]{if(auto* e=effect()){rememberChange(e->name());e->oversampling=n;}},nullptr,
                    fmt(tr("%.2f мс","%.2f ms"),latencyOf(copy,doc.rate)*1000./doc.rate),n==oversample(m));
            }
            pop(std::move(rows),r,270);
        }
    }
    if(m.enabled&&m.type!=Fx::Arp&&m.type!=Fx::Poly&&right-head.x>168){
        auto r=take(31);
        bool enabled=!recording()&&transport.latency()<=maxCompareLag;
        auto gesture=controlId(r,m.id);
        if(enabled&&hit(r))startDrag(gesture,0);
        if(enabled&&active(gesture)&&down)deviceSolo=shift?AuditionMode::Input:alt?AuditionMode::Output:AuditionMode::Difference;
        string label=deviceSolo==AuditionMode::Input?"IN":deviceSolo==AuditionMode::Output?"OUT":"Δ";
        auto tip=tr("Удерживайте, чтобы услышать разницу. Shift — вход, Alt — выход. Только прослушивание.",
            "Hold for the difference. Shift for input, Alt for output. Monitoring only.");
        button(r,nullptr,label,!enabled?Disabled:deviceSolo!=AuditionMode::Mix?Active:Subtle,tip,13.7f,pal.mint);
    }
    text(head.sub(34,0,std::max(0.f,right-head.x-38),h),m.name(),15,pal.ink,Strong);
    R body=r.foot(r.h-h).pad(9,3);
    if(m.type==Fx::Parallel)parallelPreview(body,m);
    else if(m.type==Fx::Eq)eq(body,m);
    else if(m.type==Fx::Poly)synthPanel(body,m);
    else if(m.type==Fx::Arp)arpPanel(body,m);
    else if(m.type==Fx::Graphic)graphic(body,m);
    else if(m.type==Fx::FourBand)dynamicsBands(body,m);
    else if(m.type==Fx::Spectral)spectralPanel(body,m);
    else if(m.type==Fx::Limiter)limiterPanel(body,m);
    else if(m.type==Fx::Plugin)pluginPanel(body,m);
    else if(m.type==Fx::Convolution)irPanel(body,m);
    else if(m.type==Fx::Echo)echoPanel(body,m);
    else processor(body,m);
}
}

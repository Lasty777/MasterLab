#include "studio.hpp"
#include "audio/field_scan.hpp"
#include "audio/instruments.hpp"
#include "audio/spectral.hpp"
#include "audio/limiting.hpp"
namespace ml::ui {
// Offline fixture for validating the renderer. The audio is synthetic measurement data.
void Studio::testProject(){
    Project sample;sample.title=tr("Студия · Тестовый проект","Studio · Test project");
    sample.rate=48000;
    auto& eq=sample.master.fx[1];
    constexpr float gain[]={-1.6f,2.4f,-3.3f,-1.2f,1.7f,3.8f,-2.f,1.8f};
    for(int i=0;i<8;++i)eq.p[i*6+1]=gain[i];
    sample.master.fx[2].enabled=true;
    uint32_t seed=2305;
    auto random=[&](){seed=seed*1664525u+1013904223u;return (seed>>8)/8388608.f-1.f;};
    for(int i=0;i<4;++i){
        const char* names[]={tr("Импульсы","Transients"),tr("Свип","Sweep"),tr("Стереошум","Stereo noise"),tr("Сигнал","Signal")};
        auto& t=sample.addTrack(names[i]);
        t.sends[0].amount=.06f*i;t.pan=i==2?.25f:0;
        vector<Frame> buf(sample.rate*12);
        float lo=0,mid=0,env=0,goal=0;
        for(int j=0;j<int(buf.size());++j){
            double s=double(j)/sample.rate;
            float r=random(),z=random();
            if(j%(5302+484*i)==0)goal=std::pow(std::abs(random()),1.2f);
            env+=(goal-env)*.0008f;
            lo+=.016f*(r-lo);mid+=.13f*(z-mid);
            float l=0,h=0;
            if(i==0){double d=std::fmod(s,.42345);l=(.59f*std::sin(407*d+9*(1-std::exp(-d*66)))+r*.25f)*std::exp(-d*11);h=l*.8f+mid*.28f;}
            if(i==1){l=(.18f*std::sin(1100*std::pow(s+.1,1.45))+.51f*mid)*(.15f+.8f*env);h=l+lo*.41f;}
            if(i==2){l=(.23f*mid+.32f*lo+.09f*r)*(.25f+env);h=(.12f*r+lo*.64f)*(.18f+env);}
            if(i==3){l=(.22f*std::sin(13*s*s*s)+.06f*r)*env;h=l*.67f;}
            buf[j]={float(l),float(h)};
        }
        auto src=Source::fromPCM(std::move(buf),sample.rate,path(t.name+".wav"));
        int n=i==1?3:2;
        for(int k=0;k<n;++k){
            auto clip=Clip::audio(src,k*24./n+(k&&i==1?1.5:0));
            clip.duration=std::min(clip.duration,24./n-(k&&i==1?1.5:0));clip.scene=k;
            clip.fadeIn=.36f;clip.fadeOut=.75f;
            clip.name+=" 0"+std::to_string(k+1);
            t.clips.push_back(clip);
        }
        t.fx={Fx::Eq,Fx::Comp};
        auto* volume=t.lane(Target::Volume,0,0,true);
        volume->points={{0,-10},{4,0},{9,-3},{17,1},{21,-4},{24,-18}};
    }
    auto& m=sample.addTrack(tr("Контроль MIDI","MIDI check"));
    auto c=Clip::pattern(0,16,120);
    for(int k=0;k<21;++k)c.notes.push_back({k*.75,.25+(k%4)*.125,48+(k*7+3)%14,60+(k*27)%60});
    c.muted=true;c.scene=0;m.clips.push_back(c);
    sample.markers={{0,tr("Старт","Start")},{8,tr("Секция A","Section A")},{16,tr("Секция B","Section B")}};
    setDocument(std::move(sample));span=25;viewStart=0;autoFit=false;cursor=edit.cursor=9.207;laneH=80;
    MixGraph graph(doc,monitor,true);
    AudioBlock buf;
    VisualBlock shot;
    double start=clock;
    for(int j=0;j<485;++j){
        graph.render(j*1024,1024,buf);
        shot.count=1024;shot.master=buf.master;shot.before=buf.before;shot.levels=buf.levels;
        double t=start+(j-485)*1024./doc.rate;
        meters.add(shot,t);meters.update(t,.021333f,false);
    }
    meters.report=meters.meter.read(true);
    meters.frozen=true;
}
void Studio::setScreenshot(int page){
    if(!testing)return;
    close();hideMenu();clock=now();
    if(page==0)return;
    bool useEnglish=(page==11||page==13||page==17||page==82||page==84||page==87||page==90||page==92||page==94||page==97||page==106||page==107||page==111||page==113||page==116||page==118||page==121||page==124||page==126||page==129||page==131||page==133||page==135||page==137||page==139||page==141||page==144||page==147||page==149||page==151||page==153||page==155||page==157||page==159||page==162||page==164||page==166||page==168||page==170||page==172||page==174||page==176||page==178||page==180||page==182||page==184||page==186||page==188||page==190||page==192||page==194||page==196||page==198||page==200||page==202||page==204||page==206||page==208||page==210||page==212||page==214||page==216||page==218||page==220||page==222||page==224||page==226||page==228||page==230||page==232||page==234||page==236||page==238||page==240||page==242||page==244||page==246||page==248||page==250||page==252||page==254||page==256||page==258||page==260||page==262||page==264||page==266||page==268||page==270||page==272||page==274||page==276||page==278||page==280||page==282||page==284||page==286||page==288||page==290||page==292||page==294||page==296||page==298||page==300||page==302||page==304||page==306||page==308||page==310||page==312||page==314||page==316||page==318||page==320||page==322||page==324||page==326||page==328||page==330||page==332||page==334||page==336||page==338||page==340||page==342||page==344||page==346||page==348||page==350||page==352||page==354||page==356||page==358||page==360||page==362);
    bool init=!hasLoaded||useEnglish!=bool(english)||page==55||page>=74;
    prefs.english=english=useEnglish;
    if(init){testProject();hasLoaded=true;}
    tabId=Tab::Devices;expand=false;browser=false;automation=false;session=false;
    focusBus(0);focusFx(doc.master.fx[1].id);
    switch(page){
    case 132:case 133:case 134:case 135:{
        auto& m=doc.master.fx[1];
        m=Slot(page<=133?Fx::Convolution:Fx::Echo);
        if(m.impulse){
            auto ir=make_shared<Impulse>();ir->preset=page==132?1:3;
            ir->slope=-19;ir->size=125;ir->attack=24;ir->start=.008;ir->end=1.19;
            ir->reverse=page==133;m.impulse=ir;
        }else{m.p[4]=64;spaceView.color=page==135;}
        expand=page==133||page==135;
        focusFx(m.id);break;
    }
    case 128:case 129:case 130:case 131:{
        auto& v=assistant;v={};
        v.config.preset(page>=130?MasterStyle::Speech:MasterStyle::Warm);
        if(page==129)v.config.target=-8;
        v.study=make_shared<MasterStudy>(measureMaster(doc,paths));
        v.result=make_shared<MasterResult>(makeMaster(*v.study,v.config,paths));
        v.from=2;v.to=14;v.head=4.5;v.autoLoop=false;v.serial=revision;
        v.view=page==129?1:page>=130?2:0;
        if(page==131)v.config.width=105;
        show(Window::Assistant);break;
    }
    case 123:case 124:case 125:case 126:case 127:{
        bool effect=page==125||page==126;
        auto& t=doc.tracks.front();auto& eq=t.fx.front();
        eq.p[1]=3.5f;eq.p[7]=-5;eq.p[25]=2.4f;
        focusBus(t.id);focusFx(eq.id);
        spectrumSource=t.id;
        spectrumOther=page==127?0:doc.tracks[1].id;
        tabId=effect?Tab::Devices:page==127?Tab::Spectrogram:Tab::Spectrum;
        expand=page==124||page==126;
        if(page==127){spectrumSource=0;break;}
        prefs.scopeSize=3;meters.analyzer.configure(doc.rate,8192,0);
        meters.traceId=effect?eq.id:t.id;meters.otherId=spectrumOther;meters.clearTrace();meters.frozen=false;
        MixGraph graph(doc,monitor,true);
        AudioBlock out;VisualBlock z;z.source=meters.traceId;z.other=meters.otherId;z.count=1024;
        for(int i=0;i<80;i++){
            graph.render(91200+i*1024,1024,out,nullptr,&z);
            z.master=out.master;z.levels=out.levels;
            double time=clock+(i-80)*1024./doc.rate;
            meters.add(z,time);meters.update(time,.02133f,false);
        }
        meters.frozen=true;
        break;
    }
    case 119:case 120:case 121:{
        openCommands();if(page!=119)SDL_strlcpy(commands.input,page==120?"микс":"shift",sizeof commands.input);break;
    }
    case 122:show(Window::Help);helpPage=1;break;
    case 115:case 116:case 117:case 118:{
        openTemplates();selectStarter(page==115?0:page==116?2:page==117?3:5);break;
    }
    case 110:case 111:case 112:case 113:case 114:{
        browser=true;browserPage=page==111?2:page==112?1:3;
        laneScroll=1;catalog.measuredVersion=revision;
        listing.clear();catalog.reader.cancelScan();catalog.info={};catalog.selected.clear();previewFile.clear();
        if(page==111){
            libraryDevices(false);catalog.kind=int(MediaKind::Patch);
        }else{
            for(auto& t:doc.tracks)if(t.clips.front().src){
                listing.push_back({t.clips.front().file,utf8(t.clips.front().file.filename()),MediaKind::Audio});
                if(listing.size()!=3)prefs.browser.assign(listing.back().key(),int(listing.size()));
            }
            if(page==112)libraryDevices(false);
            catalog.kind=0;
        }
        refreshSearch();
        catalog.pos=0;catalog.selected=listing[catalog.visible.front()].key();
        if(page!=111){
            previewFile=listing.front().file;
            catalog.info={previewFile,doc.tracks[0].clips[0].src,"","",120,.88f,-15,true};catalog.start=2.84;
        }
        if(page==114)libraryFavorites(listing.front(),{225,246});
        break;
    }
    case 100:case 101:case 102:case 103:case 104:case 105:case 106:case 107:case 108:case 109:{
        auto& t=doc.tracks.back();
        selectClip(t.clips.front().id);laneScroll=3;
        openInstrument(Fx::Poly,t.id);
        synth::load(*effect(),6);
        polyPage=(page-100)%5;
        if(page==105||page==107||page==109){
            openInstrument(Fx::Arp,t.id);
            auto& args=effect()->p;
            args[0]=2;args[3]=3;args[4]=27;args[6]=1;
        }
        expand=page==106||page==109;
        break;
    }
    case 136:case 137:{
        for(int i=0;i<10;++i){
            auto& d=dj.set.decks.emplace_back();d.clip=doc.tracks[i%4].clips[0];
            d.bpm=d.detected=float(117+i*1.35);d.confidence=i==6?.3f:.86f;
            d.lufs=-13.6f-i%4*1.2f;d.key=(21+i*7)%24;
            d.start=0;d.stop=d.clip.duration;
        }
        djPair(1);dj.row=1;dj.listing=true;
        show(Window::AutoMix);break;
    }
    case 359:case 360:case 361:case 362:{
        archives={};auto& a=archives;
        a.current=archive::describe(doc);
        if(page<=360)for(int i=0;i<9;++i){
            auto& e=a.index.items.emplace_back();
            e.stats=a.current;e.source=tr("Тестовый проект.mlab","Studio test.mlab");e.title=doc.title;
            e.slot=i==1||i==4||i==7?0:i+1;
            e.name=i==1?tr("Перед финальным лимитером","Before final limiting"):i==4?tr("Основной баланс","Main balance"):tr("Первый монтаж","First arrangement");
            e.token=i+1;e.stamp=1796505350000LL-1792000LL*i;e.bytes=793251-i*22031;
            if(i%3==1){e.stats.clips-=2;e.stats.devices+=3;e.stats.notes+=15;e.stats.channels[2].volume=-2.4;e.stats.channels[1].volume=-4.5;
                e.stats.channels[1].duration=18;e.stats.channels[1].clips=1;}
            if(i>=3)e.stats.bpm=110;
            a.index.bytes+=e.bytes;
        }
        a.row=1;show(Window::Archive);break;
    }
    case 355:case 356:case 357:case 358:{
        prefs.navigator=2;doc.loop=true;doc.loopStart=8;doc.loopEnd=12.5;
        navigator.history.marks[0]=currentView();navigator.history.save(currentView());
        span=9;viewStart=6.75;follow=false;
        navigator.history.marks[1]=currentView();
        if(page>=357){viewStart=8.75;span=2.2;laneH=124;browser=true;edit.a=9;edit.b=9.5;edit.allRows=true;}
        break;
    }
    case 353:case 354:{
        auto source=paths.binary/"fixture3.vst3";
        if(!SDL_getenv("MASTERLAB_TEST_EDITOR")||!fs::is_regular_file(source))break;
        auto& m=doc.master.fx.emplace_back(Fx::Plugin);
        m.info=plug::Bridge::inspect(paths.binary,source).at(0);prefs.plugins={m.info};
        m.plugin=plug::Bridge::create(paths.binary,m.info,doc.rate);
        m.plugin->set(0,.52f);focusBus(0);focusFx(m.id);
        plugSearch={};plugSearch.slot=m.id;plugSearch.host=m.plugin;plugSearch.dirty=true;
        plugSearch.rows=m.plugin->parameters(0);
        show(Window::VstParameters);break;
    }
    case 349:case 350:case 351:case 352:{
        auto source=paths.binary/"fixture3.vst3";
        if(!SDL_getenv("MASTERLAB_TEST_EDITOR")||!fs::is_regular_file(source))break;
        auto& m=doc.master.fx.emplace_back(Fx::Plugin);
        m.info=plug::Bridge::inspect(paths.binary,source).at(0);prefs.plugins={m.info};
        m.plugin=plug::Bridge::create(paths.binary,m.info,doc.rate);
        m.plugin->set(0,.56f);comparePlugin={m.id,m.info.uid,make_shared<vector<uint8_t>>(m.plugin->save())};
        focusBus(0);focusFx(m.id);expand=page>=351;
        break;
    }
    case 343:case 344:case 345:case 346:case 347:case 348:{
        pluginDesk={};prefs.pluginCache={};prefs.plugins.clear();
        // Illustrative entries only. These pages never inspect installed modules.
        for(int i=0;i<8;++i){
            bool legacy=i==1||i==4;
            auto file=path("D:/Audio/VST")/path(fmt("Lab %02d",i)+(legacy?".dll":".vst3"));
            auto& d=prefs.pluginCache.records[file];
            if(i==2){d.error=tr("Превышено время ожидания","Plug-in timed out");continue;}
            if(i==4){d.ignored=true;continue;}
            d.pinned=i==3;
            auto& p=prefs.plugins.emplace_back();
            p.file=file;p.uid=fmt("%08x",i+11);p.kind=legacy?plug::Kind::Vst2:plug::Kind::Vst3;
            p.name=fmt("Lab %02d",i);p.vendor=tr("Тестовый модуль","Test fixture");p.instrument=i==3||i==6;
            if(i==1||i==3)prefs.pluginCache.star(p);
        }
        if(page<=346){
            settingsPage=2;pluginDesk.page=page>=345;show(Window::Settings);
        }else{effectCategory=0;effectsPage=1;show(Window::Effects);}
        break;
    }
    case 339:case 340:case 341:case 342:{
        dj={};
        for(int i:{0,1,2}){
            auto d=scanDeck(doc.tracks[i].clips[0]);
            d.bpm=d.detected=float(120+i*6);d.confidence=.89f;
            dj.set.decks.push_back(std::move(d));
        }
        djPair(0);dj.set.links[0].bars=1;
        if(page>=341){dj.set.links[0].speed=DJSpeed::Free;dj.set.links[0].seconds=1.35f;}
        show(Window::AutoMix);djCompare(false);if(page>=341)djPick(0);break;
    }
    case 96:case 97:case 98:case 99:{
        if(page!=98)for(int i=0;i<4;++i){
            auto& d=dj.set.decks.emplace_back();d.clip=doc.tracks[i].clips[0];
            d.bpm=d.detected=float(120+i*6);d.confidence=.84f;d.lufs=-13.6f-i*2.7f;d.key=21+i*3;d.start=0;d.stop=d.clip.duration;
            d.key%=24;
        }
        djPair(0);
        if(!dj.set.links.empty()){
            dj.set.links[0].bars=2;
            if(page==99)dj.set.links[0].speed=DJSpeed::Free;
        }
        show(Window::AutoMix);break;
    }
    case 93:case 94:case 95:{
        auto& t=doc.tracks[0];auto* l=t.lane(Target::Volume,0,0,true);
        l->points={{0,-61,.71f},{4,0,-.76f},{10,-36,.6f},{18,0,.68f},{24,-56}};
        setAutomation(t.id,{Target::Volume});
        auto& other=doc.tracks[1];
        other.lane(Target::Pan,0,0,true)->fill(0,24,-.7,.7,LaneShape::Sine,3);
        envelopes[other.id]={Target::Pan};
        edit.a=2;edit.b=18;edit.track=t.id;
        if(page!=95){openEnvelope(t,{Target::Volume});shapeEdit.low=-49;shapeEdit.high=-4;}
        break;
    }
    case 91:case 92:{
        auto& b=doc.master;
        auto map=[&](int i,int effect,int arg,float a,float z){
            auto& m=b.mapMacro(i,b.fx.at(effect).id,arg);m.low=a;m.high=z;
        };
        map(0,1,7,-2,3);map(0,1,37,-1,2);map(0,2,0,-12,-28);map(0,3,0,85,125);
        map(1,1,31,-3,4);map(2,1,13,-4,4);map(3,3,2,-3,4);
        map(4,2,5,0,3);map(5,2,2,1,45);map(6,1,1,0,4);map(7,5,0,-2,4);
        auto& d=b.macros;
        Text names[]={{"Тон","Tone"},{"Воздух","Air"},{"Тембр","Color"},{"Ширина","Width"},{"Подъём","Boost"},{"Атака","Attack"},{"Низ","Bass"},{"Лимитер","Limiter"}};
        for(int i=0;i<8;++i){d.dials[i].name=names[i].get();d.dials[i].value=31+i*3;}
        d.dials[7].protect=true;
        d.store(0,tr("Мягко","Soft"));d.randomize(522,24);d.store(1,tr("Ярко","Bright"));
        d.randomize(300,25);d.store(2,tr("Широко","Wide"));
        d.morph(0,1,.43f);b.applyMacros();
        b.lane(Target::Macro,0,0,true)->midiCC=34;b.lane(Target::Macro,0,0)->midiChannel=1;
        openMacros();macro.morph=43;break;
    }
    case 89:case 90:{
        doc.album.title="MasterLab";doc.album.artist=tr("Проверка оформления","Layout check");
        doc.album.artFile=paths.assets/"masterlab.png";
        doc.album.artwork=readArtwork(doc.album.artFile);
        albumPage=2;show(Window::Album);break;
    }
    case 86:case 87:case 88:{
        selectClip(doc.tracks[1].clips.front().id);
        repair={};
        auto& o=repair.options;o.start=1.5;o.end=4.8;o.low=260;o.high=2800;o.gain=-15;
        if(page==87){
            o.kind=RepairKind::Noise;o.start=0;o.end=.53;o.profile=learnNoise(*current(),o);
            o.start=2.2;o.end=6.1;o.low=0;o.high=24000;
        }
        if(page==88)o.kind=RepairKind::Hum;
        repair.image=make_shared<const SpectrumImage>(analyzeSpectrum(*current(),0,current()->duration,o.channel,1360,362));
        show(Window::Repair);break;
    }
    case 83:case 84:case 85:{
        openQueue();queueUi.source=0;
        queueUi.preset.mask=(1u<<1)|(1u<<4)|(1u<<7);
        queueUi.preset.settings.normalize=true;
        queueUi.preset.settings.report=true;
        queueUi.preset.validate();
        queueUi.formats=page==85;
        renders.pause(true);
        if(!renders.pending())renders.add(RenderPlan::capture(doc,queueUi.preset,screenshotDir,false));
        break;
    }
    case 81:case 82:{
        prefs.english=english=page==82;
        for(int i=0;i<4;++i){
            auto& target=doc.references[i];target.src=doc.tracks[i].clips[0].src;target.file=target.src->file;
            if(i==1){target.start=2.5;target.end=8.75;}
            target.analysis=make_shared<const Analysis>(scanSource(*target.src,{},target.start,target.end));
        }
        switchReference(1);report=*doc.references[2].analysis;hasScan=true;scanIsExport=false;
        matchMany=true;show(Window::Reference);break;
    }
    case 79:case 80:{
        auto& t=doc.tracks.front();auto& c=t.clips.front();
        selectClip(c.id);edit.a=2;edit.b=9.5;monitor.armed=t.id;
        if(page==79){prefs.record.source=RecordSource::Audio;prefs.record.range=RecordSpan::Loop;prefs.record.bars=1;recordSettings();break;}
        for(int i=0;i<5;++i){
            auto a=doc.tracks[i%4].clips[0];
            a.name=fmt(tr("Дубль %d","Take %d"),i+1);
            a.start=0;a.duration=12;a.fadeOut=.25f;a.constrain();
            addTake(t,std::move(a));
        }
        openTakes();takes.selected=1;takes.a=3.5;takes.b=6.125;
        break;
    }
    case 78:{
        selectClip(doc.tracks.back().clips.front().id);tabId=Tab::Piano;expand=true;
        midiLane=pitchBend;
        for(int i=0;i<190;++i)setController(current()->controllers,pitchBend,i/12.,8192+int(5310*std::sin(.135*i)));
        break;
    }
    case 74:case 75:case 76:case 77:{
        selectClip(doc.tracks.front().clips.front().id);
        sliceDivider=16;sliceSelected=5;slices=slicePoints(*current(),{},sliceDivider,0);
        if(page==74){show(Window::Slice);break;}
        commitSlices();
        if(page==76){close();tabId=Tab::Steps;expand=true;}
        if(page==77){
            auto& t=doc.tracks.back();t.sampler=t.pads[36].src;t.sampleFile=t.pads[36].file;
            t.sample.mode=SampleMode::Loop;t.sample.filter=SampleFilter::LowPass;
            t.sample.start=.1;t.sample.end=.8;t.sample.loopStart=.3;t.sample.loopEnd=.6;
            openSampler(t.id,-1);
        }
        break;
    }
    case 71:case 72:case 73:{
        selectClip(doc.tracks.back().clips.front().id);tabId=Tab::Piano;
        doc.key={2,2,true,true,true};
        expand=true;
        if(page!=73){
            openTransform(page==71?Transform::Repeat:Transform::Groove);
            if(page==72)transformSource(current()->id);
        }
        break;
    }
    case 68:{
        auto& m=doc.master.fx[1];m=Slot(Fx::FourBand);focusFx(m.id);
        dynamicsBand=1;
        MixGraph graph(doc,monitor,false);
        AudioBlock buf;
        for(int i=0;i<40;++i)graph.render(238000+i*512,512,buf);
        if(buf.levels.multi)meters.bandsByDevice[m.id]=buf.levels.bands[0];
        break;
    }
    case 69:doc.master.fx[1]=Slot(Fx::Eq);doc.master.fx[1].phase=2;focusFx(doc.master.fx[1].id);break;
    case 70:doc.master.fx[1]=Slot(Fx::Clipper);doc.master.fx[1].oversampling=4;focusFx(doc.master.fx[1].id);break;
    case 2:session=true;break;
    case 3:tabId=Tab::Mixer;break;
    case 4:tabId=Tab::Spectrum;break;
    case 5:tabId=Tab::Loudness;break;
    case 6:tabId=Tab::Spectrogram;break;
    case 7:selectClip(doc.tracks.back().clips.front().id);tabId=Tab::Piano;break;
    case 8:selectClip(doc.tracks.back().clips.front().id);tabId=Tab::Steps;break;
    case 9:selectClip(doc.tracks.front().clips.front().id);tabId=Tab::Clip;automation=true;break;
    case 10:show(Window::Settings);break;
    case 11:settingsPage=1;show(Window::Settings);break;
    case 12:show(Window::Effects);break;
    case 13:show(Window::Export);break;
    case 14:show(Window::Presets);break;
    case 15:{
        auto& fx=doc.master.fx[2];fx.p[0]=-24;fx.enabled=true;
        focusFx(fx.id);meters.reset(doc.rate);meters.traceId=fx.id;
        MixGraph graph(doc,monitor,true);AudioBlock out;VisualBlock z;z.source=fx.id;z.count=1024;
        for(int i=0;i<372;++i){
            graph.render(i*1024,1024,out,nullptr,&z);
            z.master=out.master;z.levels=out.levels;
            double t=clock+(i-372)*1024./doc.rate;
            meters.add(z,t);meters.update(t,.02133f,false);
        }
        meters.frozen=true;break;
    }
    case 16:show(Window::Help);break;
    case 17:break;
    case 18:settingsPage=2;show(Window::Settings);break;
    case 19:settingsPage=3;show(Window::Settings);break;
    case 20:settingsPage=4;show(Window::Settings);break;
    case 335:case 336:case 337:case 338:{
        settingsPage=7;show(Window::Settings);cadence=Cadence{};
        prefs.eco=page>=337;prefs.adaptive=true;prefs.fps=60;
        for(int n=0;n<240;++n){
            double t=1.+n*(prefs.eco?1./30:1./60);
            auto pulse=[](double t,double center){double a=(t-center)*.42;return std::exp(-a*a);};
            double ms=(prefs.eco?9.:4.)+1.4*std::sin(n*.19)+1.2*std::sin(n*2.7)+
                .8*std::sin(n*.051)+13*pulse(n,92)+8*pulse(n,151)+4*pulse(n,161)+11*pulse(n,201);
            cadence.sample(t,t+std::max(1.,ms)*.001);
        }
        cadence.cap=prefs.eco?30:60;
        break;
    }
    case 329:case 330:case 331:case 332:case 333:case 334:{
        recall={};
        if(page<=330){openReplay();break;}
        auto& m=transport.replay();
        m.arm(doc.rate,30,page>=333);
        auto& a=*doc.tracks.front().clips.front().src;
        auto& b=*doc.tracks[1].clips.front().src;
        int n=std::min<int64_t>(a.count,doc.rate*4);
        for(int i=0;i<4;++i){
            auto& src=i%2?b:a;
            auto data=std::span<const Frame>(src.samples,n);
            m.push(doc.rate,i,doc.rate*3*i,false,data,data);
        }
        auto snapshot=make_shared<Replay::Snapshot>(m.snapshot());
        auto signal=Source::fromPCM(std::move(snapshot->samples),doc.rate);
        recall.clip=Clip::audio(signal);recall.index=snapshot;
        recall.a=8.28;recall.b=11.84;recall.span=16;
        if(page>=333){recall.snap=true;recall.a=9.42;recall.b=10.17;recall.left=8.9;recall.span=2;}
        show(Window::Replay);
        break;
    }
    case 325:case 326:case 327:case 328:{
        scanIsExport=false;
        FieldScan scanner(doc.rate);
        auto feed=[&](std::span<const Frame> signal){scanner.add(signal);};
        if(page<=326){
            auto& a=*doc.tracks[0].clips.front().src;
            auto& b=*doc.tracks[2].clips.front().src;
            vector<Frame> values(a.count);
            for(int i=0;i<a.count;++i){
                auto t=double(i)/a.rate;
                auto signal=a[i]+b[i]*.32f;
                float high=float(.12*std::sin(2*pi*2890*t)*(.55+.35*std::sin(t*3)));
                float mid=float(.22*std::sin(2*pi*1350*t)*(.73+.24*std::cos(t*3.1)));
                float low=float(.08*std::sin(2*pi*159*t)*std::sin(t*.7));
                signal.l+=mid+high+low;
                signal.r+=mid-high+low;
                if((t>2&&t<2.8)||(t>7.5&&t<8))signal.r=-signal.r*.89f;
                values[i]=signal;
            }
            report=scanSource(*Source::fromPCM(std::move(values),doc.rate),{},0,0,feed);
        }else report=analyze(doc,paths,{}, {},feed);
        report.field=scanner.finish();hasScan=true;
        show(Window::Report);
        qc.page=3;
        if(!report.field->peaks.empty()){qc.fieldPeak=0;qcFocus(report.field->peaks.front().seconds);}
        break;
    }
    case 313:case 314:case 315:case 316:{
        peakCapture={};peakCapture.locked=true;
        expand=page>314;
        break;
    }
    case 317:case 318:case 319:case 320:case 321:case 322:case 323:case 324:{
        tabId=Tab::Spectrogram;heat={};
        heat.palette=(page-317)/2;
        if(page==319||page==320){heat.first=.20f;heat.last=.72f;heat.gain=6;}
        if(page>=321){expand=true;heat.gain=-6;}
        break;
    }
    case 307:case 308:case 309:case 310:case 311:case 312:{
        openImaging();imageRoute(0);
        auto& d=imaging;
        d.mode=(page-307)/2;d.ms=d.mode==1;d.time=d.mode==1?4:2;
        d.hold=true;
        auto& a=*doc.tracks[1].clips.front().src;
        auto& b=*doc.tracks[2].clips.front().src;
        vector<Frame> values(a.count);
        for(int i=0;i<a.count;++i){
            auto t=double(i)/a.rate;
            float w=float(.57+.41*std::sin(4.5*t)+.21*std::sin(t*2.7));
            auto signal=a[i]*.66f+b[i]*(w*.74f);
            float extra=float(.67*std::exp(-std::pow((t-6.4)*1.7,2))+.12*std::sin(.22*t*t));
            signal.r-=signal.l*(1.9f*extra);
            values[i]=signal;
        }
        d.analysis.push(values);d.serial=a.count;
        ScopeBlock trace{};
        for(int i=0;i<4;++i)meters.analyzer.push(trace,{values.data()+values.size()-(4-i)*1024,1024});
        meters.analyzer.compute(0);
        break;
    }
    case 299:case 300:case 301:case 302:case 303:case 304:case 305:case 306:{
        filesView={};auto& d=filesView;
        if(page>=305){show(Window::Media);break;}
        auto a=doc.tracks.front().clips.front().src;
        doc.ref().src=doc.tracks[0].clips[0].src;doc.ref().file=path("Reference/Mix 04.wav");
        doc.tracks[4].sampleFile=path("Samples/Probe.wav");doc.tracks[4].sampler=a;
        d.rows=media::inventory(doc);d.serial=revision;
        for(int i=0;i<int(d.rows.size());++i){
            auto& m=d.rows[i];m.key.file=path("D:/Sessions/Studio 04/Audio")/m.key.file;
            m.stamp.bytes=uint64_t(m.stamp.count*8+44);d.uses+=m.uses;
            if(i<2){
                if(!i&&page<303){
                    auto file=path("D:/Archive/Selected/Take_A.wav");
                    d.plan.emplace(m.key,media::Choice{{file},m.stamp,m.src,{},page<301});
                }
                m.src.reset();m.missing=true;++d.missing;
            }
        }
        d.summary=tr("Проверено 8   ·   Совпадений 1","Checked 8   ·   Matched 1");
        d.position=3.7;show(Window::Media);break;
    }
    case 289:case 290:case 291:case 292:case 293:case 294:case 295:case 296:case 297:case 298:{
        openZones(page==295||page==296?Id(-1):doc.tracks.back().id);
        auto& d=zones;
        if(page==295||page==296)break;
        for(int i=0;i<11;++i){
            auto& t=doc.tracks[i%4];auto& c=t.clips[0];
            int pitch=24+9*i;
            auto next=multisample::create({c.file,c.src,{.mode=SampleMode::Loop},t.name+"  "+noteName(pitch)},pitch);
            next.zone.start=.031;next.zone.end=.91;next.zone.loopStart=.32;next.zone.loopEnd=.68;
            next.zone.cutoff=5400;next.zone.filter=SampleFilter::LowPass;next.zone.sustain=68;
            next.zone.attack=11;next.zone.release=380;next.zone.gain=-4.5;
            if(page>=297){next.sequence=4;next.step=i%4+1;next.muted=i%3==1;next.releaseKey=i==1;}
            d.bank.push_back(std::move(next));
        }
        d.layout=1;
        multisample::spread(d.bank,3,false);
        if(page==291||page==292){multisample::spread(d.bank,5,true);d.view=1;d.layout=3;}
        if(page==293||page==294)d.view=2;
        if(page>=297){d.messages={"delay","sw_last (muted)","fil_type=lpf_4p"};d.layout=4;}
        zoneChoose(4);
        break;
    }
    case 283:case 284:case 285:case 286:case 287:case 288:{
        balancing={};auto& d=balancing;
        if(page>=285){
            auto& g=doc.addGroup(tr("Ритм","Rhythm"));
            doc.tracks[0].output=doc.tracks[1].output=g.id;
            doc.tracks[3].lane(Target::Trim,0,0,true)->points={{0,1},{5,-3}};
            d.config.mode=page<287?BalanceMode::Absolute:BalanceMode::Peak;
            if(page<287)d.config.scope=BalanceScope::Top;
            d.config.headroom=-9;d.config.target=-24;
            d.selected=page<287?5:3;d.sort=page<287?0:3;
        }else{
            d.config.focus=doc.tracks.front().id;
            d.config.gap=1.f;d.config.fine[doc.tracks[1].id]=1.7f;
            doc.tracks[2].volume=-6;doc.tracks[2].lanes.clear();
            d.selected=1;
        }
        edit.a=.65;edit.b=10.4;d.scope=1;d.head=3.4;d.serial=revision;
        d.study=make_shared<MixStats>(scanChannels(doc,paths,{edit.a,edit.b}));
        d.computed=d.config;d.plan=suggestBalance(*d.study,d.config);
        if(page<287){
            auto preview=doc;
            applyBalance(preview,*d.study,d.plan);
            d.verified=analyze(preview,paths,{edit.a,edit.b}).wet;
        }
        show(Window::Balance);break;
    }
    case 275:case 276:case 277:case 278:case 279:case 280:case 281:case 282:{
        openPatterns();
        if(page==279||page==280)break;
        patternAdd(1);
        auto x=doc.patterns.back();
        x.steps=32;x.swing=13;x.name=tr("Проверка динамики","Dynamics check");
        auto& rows=x.rows.edit();
        for(int i=0;i<8;++i){
            auto& row=rows[i];
            row.cycle=i==2?7:i==6?12:0;
            for(int j=0;j<x.steps;++j){
                auto& s=row.steps[j];s.active=(j*19+3*i)%11<3+i%3;
                if(i==3)s.active=(j%7)!=5;
                s.velocity=43+(i*3+j*29)%80;s.chance=(i+j)%3?100:75;
                s.repeat=(j+5*i)%13?1:3;s.shift=(j*11+i*5)%42-21;
            }
        }
        patterns::store(doc,x);doc.track(x.rows.front().track)->mute=true;
        board.row=3;board.pulses=5;board.copies=4;
        if(page==277||page==278){board.attribute=3;board.columns=32;}
        patterns::place(doc,x,0,4);board.at=doc.seconds(32);
        if(page==281||page==282){board.row=2;board.attribute=4;}
        break;
    }
    case 269:case 270:case 271:case 272:case 273:case 274:{
        auto& t=doc.tracks.front();
        auto* lane=t.lane(Target::Volume);
        writer.settings.mode=page<271?WriteMode::Touch:WriteMode::Latch;
        writer.lastBus=t.id;writer.last={Target::Volume};writer.before=8.5;writer.after=12.4;writer.count=1;
        AutomationTake pen;
        pen.start(*lane,t.volume,0,18,.16,.01f);
        for(int i=0;i<80;++i)pen.write(8.5+3.9*i/79.,float(-8.-.18*i+std::sin(.136*i)*5+.4*std::cos(.4*i)));
        pen.render(*lane,12.4,true);
        automation=true;viewStart=6;span=10;
        if(page<=272)openWriter();else tabId=Tab::Mixer;
        break;
    }
    case 263:case 264:case 265:case 266:case 267:case 268:{
        prefs.controls={};
        if(page<=266){
            using namespace surface;
            auto& profile=prefs.controls;profile.enabled=true;
            profile.set({{Kind::Key,1,0},Command::PlayPause});
            profile.set({{Kind::Key,2,0},Command::Stop});
            profile.set({{Kind::CC,17,1},Command::Volume,Place::Bank,0,0,surface::Mode::Pickup,.16f,.86f});
            profile.set({{Kind::CC,18,1},Command::Pan,Place::Bank,0,0,surface::Mode::Twos});
            profile.set({{Kind::CC,19,1},Command::Send,Place::Bank,0,1});
            profile.set({{Kind::CC,20,1},Command::Macro,Place::Master,0,3});
            profile.set({{Kind::CC,21,1},Command::Cross});
            profile.fill({{Kind::Note,36,10},Command::Scene},8);
            openDesk();deskEdit(page<=264?2:7);
            deskInput(desk.draft.source,94);
        }else openDesk();
        break;
    }
    case 257:case 258:case 259:case 260:case 261:case 262:{
        auto sr=doc.rate;
        vector<Frame> s(sr*12),guide(sr*12);
        for(int i=0;i<sr*12;++i){
            double t=double(i)/sr;
            float env=float((.65+.21*std::sin(t*11)+.13*std::sin(t*25))*(.4+.22*std::cos(t*3)+.16*std::sin(t*.72)));
            env*=float(.0006+std::pow(std::min(1.,std::abs(std::sin(t*1.63))*.95),1.25));
            float v=env*float(std::sin(t*2*pi*811));
            s[i]={v,v*.75f};
            float a=std::fmod(t+.4,3.8)<2.6?.18f*float(std::sin(t*2*pi*563)):0;
            guide[i]={a,a};
        }
        auto& t=doc.tracks[0];auto& u=doc.tracks[1];
        t.clips={Clip::audio(Source::fromPCM(std::move(s),sr))};
        u.clips={Clip::audio(Source::fromPCM(std::move(guide),sr))};
        t.fx.clear();u.fx.clear();t.name=tr("Сигнал","Signal");u.name=tr("Импульсы","Pulses");
        openRider(t.id);
        int preset=page<=258?0:page<=260?5:4;
        riderSource(t.id,u.id,0);
        rider.preset=preset;rider.options.preset(preset);
        rider.scan=make_shared<ride::Analysis>(ride::analyze(doc,t.id,preset?u.id:0,0,12,paths));
        rider.draft=make_shared<ride::Result>(ride::design(*rider.scan,rider.options));
        rider.calculated=rider.options;rider.span=12;rider.end=12;rider.head=7.6;break;
    }
    case 249:case 250:case 251:case 252:case 253:case 254:case 255:case 256:{
        const Fx fx[]={Fx::Echo,Fx::Comp,Fx::Chorus,Fx::Phaser,Fx::Delay,Fx::Room,Fx::Eq,Fx::Spectral,Fx::Saturate,Fx::Tremolo};
        int n=(page==251||page==252)?12:6;
        for(int i=0;i<n-2;++i)doc.addReturn({},fx[i%int(std::size(fx))]);
        auto group=doc.addGroup(tr("Общий план","Ambience")).id;
        doc.tracks[0].output=doc.tracks[1].output=group;
        for(int i=0;i<int(doc.tracks.size())+1;++i){
            auto& b=i<int(doc.tracks.size())?static_cast<Bus&>(doc.tracks[i]):doc.groups.front();
            for(int k=0;k<n;++k){
                if((k+2*i)%5<2)b.sends[k].amount=toGain(-3.f-((7*i+11*k)%19));
                if(i==2&&k==0)b.sends[k].pre=true;
            }
        }
        auto& b=doc.tracks[1];
        b.sends[2]={.38f,-.2f,true,false};b.sends[0]={.14f,.15f,false,true};
        auto* lane=doc.tracks[0].lane(Target::SendB,0,0,true);lane->set(0,.35f);lane->set(10,.02f);
        auxPair=2;
        if(page<=252)openSends(b.id,2);
        else if(page<=254){expand=true;tabId=Tab::Mixer;}
        else{show(Window::Export);exportMode=5;}
        break;
    }
    case 243:case 244:case 245:case 246:case 247:case 248:{
        auto& t=doc.tracks.back();auto& c=t.clips[0];
        selectClip(c.id);tabId=Tab::Piano;expand=true;
        if(page>=247){prefs.midiChannel=17;settingsPage=5;show(Window::Settings);break;}
        auto& notes=c.notes.edit();baseKey=40;
        for(int i=0;i<10;++i){
            if(i%3==0)continue;
            mpe::Gesture g;
            if(i==2){
                g.lines[0]={{0,-.7f,.45f},{.16,.0f,-.2f},{.38,.1f,-.39f},{.58,1.35f,.2f},{.73,.46f,.45f},{.9,0},{1,.1f}};
                g.lines[1]={{0,46,-.57f},{.25,92,.61f},{.34,68,-.46f},{.59,112,-.24f},{.78,62,.35f},{1,22}};
                g.lines[2]={{0,3,-.24f},{.13,68,.59f},{.45,118,.2f},{.62,94,-.44f},{.79,110,-.4f},{1,0}};
                notes[i].release=68;
            }else{
                g.lines[i%3]={{0,float(5*i),.38f},{.3,float(110-i*6),-.54f},{1,float(i*11)}};
            }
            mpe::replace(notes[i],g);
        }
        selectedNote=notes[2].id;selectedNotes={notes[1].id,selectedNote,notes[4].id};
        if(page<=244){openExpression();fingersEdit.grid=16;expressionPoint(0,3);}
        break;
    }
    case 237:case 238:case 239:case 240:case 241:case 242:{
        auto& tt=doc.tracks;
        for(int i:{0,2,3}){
            for(int j=0;j<3;++j)addTake(tt[i],tt[i].clips[0]);
        }
        linked::assign(doc,{1,tr("Микрофоны","Microphones"),{tt[0].id,tt[2].id,tt[3].id}});
        selectClip(tt[0].clips[0].id);
        if(page<=238)openLinks();
        else if(page<=240){edit.a=2.65;edit.b=7.15;laneH=76;tabId=Tab::Mixer;expand=false;}
        else openTakes();
        break;
    }
    case 229:case 230:case 231:case 232:case 233:case 234:case 235:case 236:{
        auto& t=doc.tracks.front();auto& a=t.clips[0];auto& b=t.clips[1];
        auto& input=doc.tracks[2].clips[0];
        b.src=input.src;b.name=input.name;
        if(page!=231&&page!=232){
            a.duration=6.5;a.offset=.2;b.start=6.5;b.offset=2.;b.duration=8.;
        }
        edit.track=t.id;edit.clip=a.id;edit.cursor=a.end();openFades(a.id,b.id);
        auto& d=fadeDraft;d.opt.lengthMs=1430;d.opt.a=Curve::EqualSmooth;d.opt.bendA=.14f;
        if(page==231||page==232){d.opt.linked=false;d.opt.b=Curve::Line;d.opt.bendB=-.36f;d.activeB=true;}
        if(page==233||page==234){fadeStart(fade::Mode::In);d.opt.a=Curve::Smooth;d.opt.bendA=-.2f;}
        if(page==235||page==236){d.opt.lengthMs=850;fadeRebuild();fadeApply();span=3;viewStart=5;laneH=124;}
        else fadeRebuild();
        break;
    }
    case 221:case 222:case 223:case 224:case 225:case 226:case 227:case 228:{
        auto& m=doc.master.fx.back();m=Slot(Fx::Limiter);focusFx(m.id);
        int preset=page<223?3:page<225?5:page<227?6:1;
        limiting::preset(m,preset);
        m.p[limiting::Input]=13.8f;m.p[limiting::Ceiling]=-1.15f;
        limiterPage=page==223||page==224||page==225||page==226;
        expand=page==225||page==226;
        MixGraph graph(doc,monitor,false);
        AudioBlock buf;VisualBlock z;z.source=m.id;z.count=1024;
        meters.traceId=m.id;meters.frozen=false;meters.clearTrace();
        for(int i=0;i<332;++i){
            graph.render(20000+i*1024,1024,buf,nullptr,&z);
            z.master=buf.master;z.levels=buf.levels;
            double t=clock+(i-332)*1024./doc.rate;
            meters.add(z,t);meters.update(t,.0213333f,false);
        }
        meters.frozen=true;
        break;
    }
    case 213:case 214:case 215:case 216:case 217:case 218:case 219:case 220:{
        auto& m=doc.master.fx[1];m=Slot(Fx::Spectral);focusFx(m.id);
        int preset=page<215?1:page<217?3:page<219?6:0;
        spectral::preset(m,preset);
        m.resolution=4096;m.p[spectral::Threshold]=-56;
        if(page==213||page==214){
            m.p[spectral::Low]=183;m.p[spectral::High]=15500;
            m.p[spectral::Contrast]=4;m.p[spectral::FocusHz]=2800;
        }
        if(preset==3)m.sidechain=doc.tracks[1].id;
        spectralPage=page==217||page==218||preset==3;
        expand=page==217||page==218;
        MixGraph graph(doc,monitor,false);
        AudioBlock buf;VisualBlock z;z.source=m.id;z.count=512;
        meters.traceId=m.id;meters.frozen=false;meters.clearTrace();
        for(int i=0;i<70;++i){
            graph.render(234000+i*512,512,buf,nullptr,&z);
            z.master=buf.master;z.levels=buf.levels;
            double t=clock+(i-70)*512./doc.rate;
            meters.add(z,t);meters.update(t,.0106667f,false);
        }
        meters.transform(.13f,false);meters.frozen=true;
        break;
    }
    case 201:case 202:case 203:case 204:case 205:case 206:case 207:case 208:case 209:case 210:case 211:case 212:{
        auto& a=prefs.audio;
        a={};
        if(page<=204||page>=207){
            a.asio={"USB Interface 8",44100,128,8,8,64,1024,-1,96,164};
            for(int i=0;i<8;++i){
                a.asio.inputNames[i]=fmt("Line %d",i+1);
                a.asio.outputNames[i]=fmt("Analog %d",i+1);
            }
            a.cuePair=1;a.inputPair=1;a.periods=2;
        }
        settingsPage=page==203||page==204?6:1;
        show(Window::Settings);
        if(page>=207){
            calibration.open=true;
            if(page==209||page==210){
                auto reported=doc.rate*260./44100;
                IOCheck result;result.rate=doc.rate;result.applied=reported;
                result.residual={50.23,50.43,50.3};result.correction=-50300./doc.rate;
                result.spread=200./doc.rate;result.correlation=.987f;result.peakDb=-31.7f;
                calibration.result=result;
            }
            if(page>=211)calibration.why=tr("Тестовый сигнал не найден. Проверьте кабель, каналы и уровень линейного входа.",
                                    "Test signal not found. Check the cable, channels and line input level.");
        }
        break;
    }
    case 193:case 194:case 195:case 196:case 197:case 198:case 199:case 200:{
        bool midi=page==195||page==196||page>=199;
        auto& t=midi?doc.tracks.back():doc.tracks[0];
        auto& c=t.clips[0];selectClip(c.id,true);focusBus(t.id);
        tabId=midi?Tab::Piano:Tab::Clip;
        if(page>=199){
            for(auto& n:c.notes.edit()){n.deviation=96-n.velocity;n.release=127-n.velocity;}
            midiLane=page==199?-1:-2;expand=true;break;
        }
        openClipCurves();
        if(page<=196){
            auto& d=curveDraft;curveChange();
            auto& a=d.edit.data.lanes;
            if(midi){
                a[0].curve.fill(0,1,53,113,LaneShape::Triangle,2);
                a[1].period=12;
                a[1].curve.points={{0,0,0,true},{.125,7,0,true},{.25,-2,0,true},{.375,0,0,true},{.5,12,0,true},{.75,7,0,true},{.875,5,0,true},{1,0}};
                a[3].curve.fill(0,1,40,90,LaneShape::Rise,1);
                curveTarget(1);d.edit.node=3;d.shape=6;
            }else{
                a[0].period=8;
                a[0].curve.points={{0,-16,-.58f},{.1125f,-3,.41f},{.25,-8,.42f},{.375,-2,.54f},{.493f,-14,-.27f},{.61,-3,0},{.75,-1,-.38f},{.875,-7,.6f},{1,-16}};
                a[1].curve.fill(0,1,-1,1,LaneShape::Sine,2);
                a[2].period=16;
                a[2].curve.fill(0,1,.65f,1.35f,LaneShape::Triangle,1);
                curveTarget(0);d.edit.node=4;
            }
        }
        break;
    }
    case 187:case 188:case 189:case 190:case 191:case 192:{
        Timebase demo=Timebase::build({{0,106,{4,4}},{8,106,{0,0},true},{16,132,{7,8}},
            {23,116,{0,0},true},{30,145,{4,4}},{38,126,{0,0},true},{46,101,{0,0}}});
        if(page<=188){
            openTempoMap();
            tempoChange();conductor.timing=demo;conductor.marks=demo.tempoPoints();
            tempoSelect(3);tempoFit();
        }else if(page<=190){doc.changeTimebase(demo);prefs.showSeconds=false;fit();}
        else openTempoMap();
        break;
    }
    case 179:case 180:case 181:case 182:case 183:case 184:case 185:case 186:motionDemo(page);break;
    case 171:case 172:case 173:case 174:case 175:case 176:case 177:case 178:controlDemo(page);break;
    case 163:case 164:case 165:case 166:case 167:case 168:case 169:case 170:{
        parallelPreset(page<=164?2:page<=166?3:page<=168?0:1);
        auto& m=*effect();
        parallel.lane=1;m.p[split::selector]=52;
        meters.bandsByDevice[m.id].levels={.44f,.24f,.62f,.34f};
        if(page==167||page==168)close();
        break;
    }
    case 161:case 162:{
        openMidiOut();
        outputEdit.devices={{"USB MIDI · Keys",0},{"USB MIDI · Drums",1}};
        outputEdit.destinations[0]={"USB MIDI · Keys",SyncMode::Position,-7.f};
        outputEdit.destinations[1]={"USB MIDI · Drums",SyncMode::Start,3.f};
        outputEdit.enabled={true,true};
        auto& rows=outputEdit.tracks;
        rows[0].port=1;rows[0].channel=9;rows[0].hardware=true;
        rows[1].port=0;rows[1].channel=2;rows[1].transpose=-12;
        rows[3].port=0;rows[3].channel=4;
        break;
    }
    case 158:case 159:case 160:{
        prefs.record.source=RecordSource::Multi;
        if(page==160){show(Window::Record);break;}
        show(Window::InputMatrix);
        draftDevice="USB Audio · 8 in / 8 out";inputs={{draftDevice,48000,256,8}};
        draftInputs[0].track=doc.tracks[0].id;draftInputs[0].gain=-3;draftListen[0]=true;
        draftInputs[1].track=doc.tracks[1].id;draftInputs[1].gain=1.5f;
        draftInputs[2]={doc.tracks[2].id,2,-6,true,true};
        draftInputs[3]={0,4,0,true,true};
        draftInputs[4]={0,6,0,true,false};
        break;
    }
    case 156:case 157:{
        auto& a=doc.tracks[0];auto& b=doc.tracks[1];
        b.clips={a.clips[0]};b.clips[0].id=newId();b.clips.front().start=239./doc.rate;
        b.fx={Fx::Utility};b.fx[0].p[1]=b.fx[0].p[2]=1;b.fx[0].p[4]=0;
        a.name=tr("Ближний микрофон","Close mic");b.name=tr("Комнатный микрофон","Room mic");
        edit.a=0;edit.b=2;edit.track=b.id;
        openPhase(b.id);auto& view=alignment;
        auto pair=phaseSignals(doc,a.id,b.id,paths,{0,2});
        view.signals=make_shared<const PhaseSignals>(std::move(pair));
        view.result=make_shared<const PhaseResult>(measurePhase(*view.signals,view.scan));
        phaseEdit(view.result->delayMs,view.result->invert);
        view.samples=page==156;view.overlay=page==157;phaseFit();break;
    }
    case 154:case 155:{
        show(Window::Performance);
        doc.tracks[0].fx[0].phase=1;
        auto& fx=doc.tracks[1].fx.emplace_back(Fx::Saturate);fx.oversampling=4;
        MixGraph graph(doc,monitor,false);
        AudioBlock out;ScopeBlock scope;WorkProfile cost;scope.profile=&cost;
        for(int i=0;i<800;++i){
            graph.render(i*512,512,out,nullptr,&scope);
            dsp.add(cost,0);
        }
        dsp.effects=page==155;dsp.order=1;dsp.hold=true;break;
    }
    case 150:case 151:case 152:case 153:{
        vector<Frame> buf(8*doc.rate);double phase=0;
        for(int i=0;i<int(buf.size());++i){
            double t=i/double(doc.rate),j=std::floor(t*1.65),part=t*1.65-j;
            double f=235+118*std::sin(.265*j)+23*std::cos(j*1.06);
            f*=1.+.017*std::sin(t*33)+.008*std::sin(12*t)+.06*std::exp(-part*17);
            phase+=f*2*pi/doc.rate;
            float v=float((.3*std::sin(phase)+.1*std::cos(2*phase))*clamp(8*std::min(part,.84-part),0.,1.));
            buf[i]={v,v*.94f};
        }
        auto& c=doc.tracks.front().clips.front();
        c=Clip::audio(Source::fromPCM(std::move(buf),doc.rate));
        c.name=tr("Тест высоты","Pitch sweep");edit.clip=c.id;edit.track=doc.tracks.front().id;
        tune={};tune.scan.key={0,1};
        tune.study=make_shared<PitchStudy>(studyPitch(c,tune.scan));
        tuneFit(true);tuneSelect(4,true);
        tuneRemember();tune.study->move(4,65);tune.head+=.23;
        tune.tab=page>=152;show(Window::Tune);break;
    }
    case 146:case 147:case 148:case 149:{
        settingsPage=6;
        prefs.audio={};
        if(page!=147){
            prefs.audio.output="Interface USB";
            prefs.audio.input="Interface USB";
            prefs.audio.cuePair=1;prefs.audio.inputPair=1;
            prefs.audio.room.profile=ListenProfile::Headphones;prefs.audio.room.mix=25;
        }
        if(page==148){showCross();monitor.pfl={doc.tracks.front().id,doc.tracks[2].id};break;}
        show(Window::Settings);
        inputs={{"Interface USB",48000,512,4}};
        outputs={{"Interface USB",48000,512,8},{"Monitor B",48000,512,2}};
        if(page==149){prefs.audio.cuePair=0;prefs.audio.cueOutput="Monitor B";prefs.audio.room.profile=ListenProfile::Pocket;}
        break;
    }
    case 143:case 144:case 145:{
        showCross();
        doc.tracks[0].crossGroup=doc.tracks[1].crossGroup=-1;
        doc.tracks[2].crossGroup=doc.tracks[3].crossGroup=1;
        doc.tracks[1].sends[1].pre=true;doc.tracks[1].sends[1].amount=.37f;
        doc.tracks[0].sends[0].amount=.23f;doc.tracks[2].sends[0].amount=.14f;
        doc.master.crossfade=-.28f;doc.master.crossLaw=page==143?CrossLaw::Soft:CrossLaw::Power;
        auto& motion=*doc.master.lane(Target::Crossfade,0,0,true);
        motion.midiCC=22;motion.set(0,-1);motion.set(24,1);
        if(page==145)setAutomation(doc.master.id,{Target::Crossfade});
        break;
    }
    case 21:case 138:case 139:case 140:case 141:case 142:{
        scanIsExport=false;
        if(page==140||page==141){
            constexpr int sr=48000;
            vector<Frame> buf(14*sr);
            for(size_t j=0;j<buf.size();++j){
                double t=j/double(sr);
                float tone=float((.25+.06*std::sin(t*3)+.02*std::sin(t*7))*std::sin(2*3.141592653589793*330*t));
                buf[j]=t<1?Frame{}:t<4?Frame{tone,tone}:t<6.2?Frame{tone,-tone}:t<9?Frame{tone*.04f,tone}:t<11?Frame{tone+.02f,tone}:Frame{tone,tone*.85f};
            }
            buf[sr*3+496]={1.031f,.65f};buf[sr*13+278]={.97f,.5f};
            report=scanSource(*Source::fromPCM(std::move(buf),sr));
        }else report=analyze(doc,paths);
        hasScan=true;show(Window::Report);
        qc.page=page==142?2:page>=140?1:0;
        if(qc.page==1&&qc.rows.size()>=4){
            qc.selected=qc.rows[3];qcFocus(qc.check.list[qc.selected].focus);
        }
        break;
    }
    case 22:show(Window::Stretch);break;
    case 23:show(Window::Generator);break;
    case 24:show(Window::Reference);break;
    case 25:browser=true;break;
    case 26:expand=true;tabId=Tab::Mixer;break;
    case 27:expand=true;tabId=Tab::Piano;selectClip(doc.tracks.back().clips.front().id);break;
    case 28:expand=true;tabId=Tab::Steps;selectClip(doc.tracks.back().clips.front().id);break;
    case 29:show(Window::Tempo);break;
    case 67:{
        selectClip(doc.tracks[0].clips[0].id,true);warpDialog();
        for(double at:{1.23,2.32,3.8,5.58,7.9,10.22}){
            int i=warp.map.insert(at);warp.map.move(i,std::round(at*2));
        }
        warp.selected=1;break;
    }
    case 64:case 65:case 66:{
        session=true;
        doc.scenes[0].name=tr("Вступление","Intro");doc.scenes[0].color=0;
        doc.scenes[1].name=tr("Секция A","Section A");doc.scenes[1].color=2;
        doc.scenes[2].name=tr("Переход","Break");doc.scenes[2].color=6;
        doc.scenes[0].follow={FollowKind::Jump,2,2,75,8};
        doc.tracks[0].clips[0].follow={FollowKind::Next,1,1,100,0};
        if(page==65)configureFollow(0);
        if(page==66)configureFollow(0,doc.tracks.front().clips.front().id);
        break;
    }
    case 62:case 63:{
        if(doc.groups.empty()){
            Id instruments=doc.addGroup(tr("Инструменты","Instruments")).id;
            Id sections=doc.addGroup(tr("Партии","Parts"),instruments).id;
            doc.tracks[0].output=instruments;doc.tracks[1].output=sections;doc.tracks[2].output=sections;
            doc.group(instruments)->fx={Fx::Comp,Fx::Stereo};
            doc.group(sections)->fx={Fx::Eq};
        }
        if(page==62)openRoutes(doc.groups.back().id);
        else{tabId=Tab::Mixer;expand=true;}
        break;
    }
    case 60:doc.album={tr("Сессия 01","Session 01"),"MasterLab","Electronic","2026",""};albumPage=0;show(Window::Album);break;
    case 61:albumFiles.clear();for(auto& t:doc.tracks)if(!t.clips.empty()&&t.clips[0].src)albumFiles.push_back(t.clips[0].file);
        albumPage=1;show(Window::Album);break;
    case 59:edit.cursor=0;codecSpan=15;codecFormat=8;codec=compareCodec(doc,paths,{0,15},8);codecHead=4.2;show(Window::Codec);break;
    case 58:doc.versions[0]=doc.captureMix("Основной мастер");doc.versions[1]=doc.captureMix("Тёплый · −14 LUFS");mixFocus=1;show(Window::Versions);break;
    case 57:selectClip(doc.tracks.front().clips.front().id);tabId=Tab::Clip;stemDialog();break;
    case 56:settingsPage=5;show(Window::Settings);break;
    case 55:{
        auto* lane=doc.master.lane(Target::Parameter,doc.master.fx[1].id,19,true);
        lane->points={{0,0},{3,.4f},{8,-1},{13,1.4f},{16,0},{23,-1.7f}};
        setAutomation(doc.master.id,{Target::Parameter,doc.master.fx[1].id,19});break;
    }
    case 30:doc.master.fx[1]=Slot(Fx::Graphic);focusFx(doc.master.fx[1].id);break;
    default:if(page>=31&&page<31+int(Fx::Plugin)){doc.master.fx[1]=Slot(Fx(page-31));focusFx(doc.master.fx[1].id);}
    }
}
void Studio::screenshot(string name){
    auto* surface=SDL_RenderReadPixels(renderer,nullptr);
    if(!surface)throw Error(SDL_GetError());
    bool ok=SDL_SavePNG(surface,utf8(screenshotDir/path(name+".png")).c_str());
    SDL_DestroySurface(surface);
    if(!ok)throw Error(SDL_GetError());
}
}

#include "studio.hpp"
#include "audio/workers.hpp"

namespace ml::ui {
void Studio::refreshAudioList(){
    auto& d=prefs.audio.asio;
    if(d){
        inputs={{d.name,d.rate,d.block,d.inputs}};
        outputs={{d.name,d.rate,d.block,d.outputs}};
    }else{
        inputs=devices(true);outputs=devices(false);
    }
}
void Studio::audioDriver(string name,bool panel){
    driverError.clear();
    auto& a=prefs.audio;
    if(recording())return;
    if(transport.playing())pause();
    catalog.player.stop();catalog.requestPlay=false;
    if(name.empty()){
        if(a.asio){
            a.asio={};a.recordOffset=0;a.cueOutput.clear();a.cuePair=-1;a.mainPair=0;a.inputPair=-1;
            a.periods=std::max(2,a.periods);prefs.record.monitor=false;listenInputs={};
            transport.configure(a);refreshAudioList();monitor.pfl.clear();
        }
        return;
    }
    const auto back=settingsPage;
    auto title=panel?tr("Закройте панель ASIO, чтобы продолжить","Close the ASIO panel to continue"):
                     tr("Проверяю интерфейс ASIO","Checking the ASIO interface");
    job(title,[this,name=std::move(name),panel,back](const Progress& cb)->Action{
        try{
            transport.releaseDevices();
            auto d=card::query(name,panel,cb);
            return [this,d=std::move(d),back]()mutable{
                auto& a=prefs.audio;
                if(d.name!=a.asio.name){
                    a.mainPair=0;a.inputPair=0;a.cuePair=-1;a.cueOutput.clear();
                    a.nativeBuffer=true;a.recordOffset=0;listenInputs={};prefs.record.monitor=false;
                }
                if(2*a.mainPair+1>=d.outputs)a.mainPair=0;
                if(2*a.cuePair+1>=d.outputs||a.cuePair==a.mainPair)a.cuePair=-1;
                if(a.inputPair<0||2*a.inputPair+1>=d.inputs)a.inputPair=0;
                a.asio=std::move(d);transport.configure(a);
                settingsPage=back;show(Window::Settings);
            };
        }catch(const Cancelled&){
            return [this,back]{settingsPage=back;show(Window::Settings);};
        }catch(const std::exception& e){
            return [this,why=string(e.what()),back]{driverError=why;settingsPage=back;show(Window::Settings);};
        }
    });
}
void Studio::selectDriver(R row){
    auto& a=prefs.audio;
    auto& d=a.asio;
    string driver=SDL_GetCurrentAudioDriver()?SDL_GetCurrentAudioDriver():"—";
    for(auto& c:driver)c=char(std::toupper(static_cast<unsigned char>(c)));
    auto system=tr("Системный звук","System audio");
    auto role=row.left(170);
    text(role,tr("Аудиодрайвер","Audio driver"),15,pal.ink,Strong);
    auto pick=row.sub(182,0,row.w-(d?263:223),row.h);
    string label=d?"ASIO   ·   "+d.name:string(system)+"   ·   "+driver;
#ifdef _WIN64
    if(select(pick,label,label,d?pal.mint:pal.text)){
        Choices rows;
        rows.emplace_back(system,[this]{audioDriver({});},ic::Speaker,driver,!d);
        for(auto& name:drivers)rows.emplace_back(name,[this,name]{audioDriver(name);},ic::Cable,"ASIO",d.name==name);
        if(drivers.empty())rows.emplace_back(tr("ASIO x64 не найден","No x64 ASIO drivers found"),Action{},ic::Info,"",false,true);
        pop(std::move(rows),pick,pick.w);
    }
#else
    box(pick,pal.control,5);text(pick.pad(12,0),label,13.2f,pal.text,Strong);
#endif
    if(d&&icon(row.end(75).left(32),ic::SlidersHorizontal,tr("Панель драйвера ASIO","ASIO control panel"))){
        audioDriver(d.name,true);return;
    }
    if(icon(row.end(34),ic::RefreshCw,tr("Обновить список и параметры устройства","Refresh devices and properties"))){
        if(d){audioDriver(d.name);return;}
        drivers=card::names();refreshAudioList();driverError.clear();
    }
}
void Studio::workerChoice(R rect,bool preview){
    auto n=prefs.audio.threads;
    auto active=preview&&dsp.blocks?fmt("   ·   %d",dsp.workers):string{};
    auto tag=n?fmt("%d",n):string(tr("Авто","Auto"));
    if(select(rect,tag+active,tr("Число потоков для аудио. В автоматическом режиме простые проекты работают на одном потоке.",
                                  "Audio workers. Auto keeps light projects on a single thread."),pal.mint)){
        Choices rows;
        for(int i=0;i<=AudioWorkers::limit;++i){
            if(i>AudioWorkers::available()&&i!=n)continue;
            string label=i==0?tr("Автоматически","Automatic"):i==1?tr("Один поток","Single thread"):fmt(tr("До %d потоков","Up to %d threads"),i);
            rows.emplace_back(label,[this,i,preview]{
                prefs.audio.threads=i;
                if(preview){
                    transport.configure(prefs.audio);graphDirty=true;
                    int order=dsp.order;bool effects=dsp.effects;
                    dsp={};dsp.order=order;dsp.effects=effects;
                }
            },i?ic::Cpu:ic::WandSparkles,"",n==i);
        }
        pop(std::move(rows),rect,215);
    }
}
void Studio::audioSettings(R r){
    if(calibration.open){calibrationPanel(r);return;}
    auto& a=prefs.audio;auto& d=a.asio;
    selectDriver(r.top(34));
    if(modal!=Window::Settings)return;
    auto fieldR=[&](int y,const char* name,int w){
        auto row=r.sub(0,y,r.w,31);
        text(row.left(row.w-w-8),name,13.7f,pal.text);
        return row.end(w);
    };
    auto deviceChoice=[&](bool input){
        auto& current=input?a.input:a.output;
        auto& all=input?inputs:outputs;
        R b=fieldR(input?88:48,input?tr("Вход записи","Recording input"):tr("Выход звука","Playback output"),346);
        if(d){
            auto& chosen=input?a.inputPair:a.mainPair;
            int n=input?d.inputs:d.outputs;
            auto& labels=input?d.inputNames:d.outputNames;
            auto label=[&](int k){
                if(n<1)return string(tr("Нет входов","No inputs"));
                if(n==1)return string("1   ·   ")+labels[0];
                int index=clamp(2*k,0,6);string name=fmt("%d / %d",index+1,index+2);
                if(!labels[index].empty())name+="    "+labels[index]+"   /   "+labels[index+1];
                return name;
            };
            if(n<2){text(b.pad(7,0),label(0),13.5f,pal.muted);return;}
            if(select(b,label(chosen),label(chosen))){
                Choices rows;
                for(int i=0;i<n/2;++i){
                    bool disabled=!input&&i==a.cuePair;
                    rows.emplace_back(label(i),[&chosen,i]{chosen=i;},nullptr,disabled?"Cue":"",chosen==i,disabled);
                }
                pop(std::move(rows),b,b.w);
            }
            return;
        }
        auto system=tr("Системное устройство","System default");
        if(select(b,current.empty()?system:current,current)){
            Choices rows;
            rows.emplace_back(system,[this,input]{chooseDevice(input,{});},nullptr,"",current.empty());
            for(auto& dev:all)rows.emplace_back(dev.name,[this,input,name=dev.name]{chooseDevice(input,name);},
                nullptr,dev.rate?fmt("%.1fk",dev.rate*.001):"",dev.name==current);
            pop(std::move(rows),b,b.w);
        }
    };
    deviceChoice(false);deviceChoice(true);
    auto def=fieldR(134,tr("Частота новых проектов","Default sample rate"),229);
    if(select(def,fmt("%d Hz",prefs.rate))){
        Choices rows;
        for(int rate:{32000,44100,48000,88200,96000,176400,192000})
            rows.emplace_back(fmt("%d Hz",rate),[this,rate]{prefs.rate=rate;},nullptr,"",rate==prefs.rate);
        pop(std::move(rows),def);
    }
    auto block=fieldR(173,tr("Размер блока","Processing block"),229);
    auto sizeLabel=[](int n){return fmt(tr("%d сэмплов","%d samples"),n);};
    string native=d?fmt(tr("Драйвер   ·   %d","Driver   ·   %d"),d.block):"";
    if(select(block,d&&a.nativeBuffer?native:sizeLabel(a.block))){
        Choices rows;
        if(d)rows.emplace_back(native,[this]{prefs.audio.nativeBuffer=true;},ic::Cable,"",a.nativeBuffer);
        for(int n:{64,128,256,512,1024}){
            bool valid=!d||(n==d.block||(d.granularity!=0&&n>=d.minimum&&n<=d.maximum&&
                        (d.granularity<1||(n-d.minimum)%d.granularity==0)));
            if(valid)rows.emplace_back(sizeLabel(n),[this,n]{prefs.audio.block=n;prefs.audio.nativeBuffer=false;},
                                      nullptr,"",(!d||!a.nativeBuffer)&&a.block==n);
        }
        pop(std::move(rows),block);
    }
    auto cpus=fieldR(212,tr("Блоков в очереди","Queued blocks"),350);
    auto periods=cpus.left(81);
    text(cpus.sub(93,0,124,31),tr("Потоки DSP","DSP threads"),13.7f,pal.text,Strong,Center);
    workerChoice(cpus.end(126),false);
    if(select(periods,std::to_string(a.periods))){
        Choices rows;
        for(int n:{1,2,3,4,5,6,8})if(n!=1||d)
            rows.emplace_back(std::to_string(n),[this,n]{prefs.audio.periods=n;},nullptr,"",n==a.periods);
        pop(std::move(rows),periods);
    }
    auto offset=fieldR(251,tr("Поправка позиции записи","Recording offset"),229);
    if(button(offset.left(108),nullptr,fmt(tr("%+.3f мс","%+.3f ms"),a.recordOffset),Fill,
        tr("Отрицательное значение сдвигает запись раньше","Negative values move recordings earlier"))){
        prompt(tr("Поправка записи, мс","Recording offset, ms"),fmt("%.4f",a.recordOffset),[this](string v){
            std::replace(v.begin(),v.end(),',','.');
            size_t end=0;
            auto value=std::stod(v,&end);
            if(!std::isfinite(value)||v.find_first_not_of(" \t",end)!=string::npos)
                throw Error(tr("Введите величину в миллисекундах","Enter a value in milliseconds"));
            prefs.audio.recordOffset=clamp(value,-500.,500.);show(Window::Settings);
        });return;
    }
    if(button(offset.end(114),ic::Cable,tr("Измерить","Measure"),Subtle,
        tr("Калибровка с помощью линейного кабеля","Calibrate with a line cable"),13,pal.mint)){
        if(transport.playing())pause();
        catalog.player.stop();catalog.requestPlay=false;
        calibration={};calibration.open=true;return;
    }
    auto flags=r.sub(0,291,r.w,30);
    toggle(flags.left(d?273:r.w),d?tr("Частота по первому файлу","Use first file rate"):
           tr("Для пустого проекта брать частоту первого файла","Match sample rate of the first file in an empty project"),prefs.askRate,
           tr("В пустом проекте использовать частоту первого файла","Use the first file's rate in an empty project"));
    if(d)toggle(flags.end(292),tr("Компенсация входа и выхода","Input and output compensation"),a.compensateIO,
        tr("Сдвигать запись на сумму задержек, указанных драйвером","Correct takes by the sum of input and output delays reported by the driver"));
    auto boxR=r.foot(100);
    box(boxR,pal.graph,7);
    auto info=boxR.pad(14,9);
    auto labels=info.top(18),values=info.sub(0,19,info.w,26);
    auto detail=[&](int i,const char* title,const string& value,C col){
        auto w=info.w*.25f;
        text(labels.sub(i*w,0,w-6,labels.h),title,12.2f,pal.muted,Strong);
        text(values.sub(i*w,0,w-6,values.h),value,15.2f,col,Mono);
    };
    int rate=d?d.rate:doc.rate;
    int blockSize=d&&a.nativeBuffer?d.block:a.block;
    auto ms=[](double time){return fmt(tr("%.2f мс","%.2f ms"),time);};
    detail(0,tr("Проект","Project"),fmt("%d Hz",doc.rate),pal.text);
    detail(1,tr("Очередь","Queue"),ms(a.periods*blockSize*1000./std::max(1,rate)),pal.mint);
    detail(2,d?tr("Устройство","Interface"):tr("Буфер","Buffer"),
        d?fmt("%d Hz",d.rate):transport.deviceBuffer()?sizeLabel(transport.deviceBuffer()):"—",pal.text);
    detail(3,d?tr("Вход + выход","Input + output"):tr("Обработка","Processing"),
        d?ms((d.inputLatency+d.outputLatency)*1000./std::max(1,d.rate)):ms(1000.*transport.latency()/doc.rate),pal.accent);
    string note=d?(doc.rate!=d.rate?tr("Частоты различаются. Звук пересчитывается во время работы.","Rates differ. Audio is resampled during playback and recording."):
                 tr("Пары каналов и Cue можно выбрать на вкладке «Мониторинг».","Set output pairs and Cue on the Monitoring tab.")):
                 tr("При щелчках в звуке увеличьте размер блока или длину очереди.","For dropouts, increase the block size or queue length.");
    if(!driverError.empty())note=driverError;
    text(info.foot(24),note,12.9f,driverError.empty()?pal.muted:pal.gold);
    hint(info.foot(24),note);
}
}

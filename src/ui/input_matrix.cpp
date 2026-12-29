#include "studio.hpp"

namespace ml::ui {
void Studio::inputMatrix(R r){
    // A gain field may return from the numerical editor.
    returnTo=Window::Record;
    auto first=r.top(34);
    const char* system=tr("Вход по умолчанию","Default input");
    auto device=first.left(357);
    auto switchDevice=[this](string value){
        if(value!=draftDevice){draftDevice=std::move(value);draftListen={};}
    };
    if(prefs.audio.asio){
        box(device,pal.control,5);text(device.pad(11,0),"ASIO   ·   "+draftDevice,13.4f,pal.text,Strong);
        hint(device,tr("Сменить драйвер можно в настройках аудио","Select a driver in Audio preferences"));
    }else if(select(device,draftDevice.empty()?system:draftDevice,draftDevice)){
        Choices list;
        list.emplace_back(system,[switchDevice]{switchDevice({});},ic::Mic,"",draftDevice.empty());
        for(auto& d:inputs)list.emplace_back(d.name,[switchDevice,name=d.name]{switchDevice(name);},ic::Cable,
            d.channels?fmt("%d ch · %g kHz",d.channels,d.rate*.001):"",d.name==draftDevice);
        pop(std::move(list),device);
    }
    int channels=0,rate=0;
    for(auto& d:inputs)if(d.name==draftDevice){channels=d.channels;rate=d.rate;}
    if(draftDevice.empty()){
        SDL_AudioSpec s{};
        if(SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_RECORDING,&s,nullptr)){
            channels=s.channels;rate=s.freq;
        }
    }
    auto format=first.sub(370,0,162,34);
    text(format,channels?fmt(tr("%d кан.  ·  %g кГц","%d ch  ·  %g kHz"),channels,rate*.001):tr("Проверка при записи","Checked on record"),13,channels?pal.mint:pal.muted,Strong);
    auto setLayout=[&](bool stereo){
        draftInputs=defaultInputs();draftListen={};
        auto n=channels?std::min(maxInputs,channels):maxInputs;
        for(int i=0;i<maxInputs;++i){
            auto& in=draftInputs[i];
            in.armed=i<(stereo?n/2:n);
            if(stereo&&i<maxInputs/2){in.stereo=true;in.channel=2*i;}
        }
    };
    if(button(first.end(335).left(108),nullptr,tr("Все моно","All mono"),Fill,tr("Назначить по одному входу на каждую дорожку","Assign one input per track")))setLayout(false);
    if(button(first.end(219).left(123),nullptr,tr("Стереопары","Stereo pairs"),channels==1?Disabled:Fill))setLayout(true);
    if(button(first.end(88),ic::RotateCcw,tr("Сброс","Reset"),Subtle)){
        draftInputs=defaultInputs();draftListen={};
    }
    auto title=[&](float x,float w,const char* s){text(r.sub(x,44,w,28),s,12.5f,pal.muted,Strong,Center);};
    title(6,46,"#");title(61,74,"REC");title(150,149,tr("Канал","Input"));
    title(334,280,tr("Дорожка","Destination"));title(630,118,tr("Усиление","Gain"));
    title(752,116,tr("Мониторинг","Monitor"));
    int count=0,listen=0;
    string warning;
    int newTracks=0;
    std::set<Id> used;
    for(int i=0;i<maxInputs;++i){
        auto& in=draftInputs[i];
        R row=r.sub(0,76+i*43.f,r.w,40);
        box(row,blend(pal.graph,pal.panel,in.armed?.14f:.68f),5);
        text(row.sub(6,0,46,row.h),fmt("%02d",i+1),14,in.armed?pal.text:pal.muted,Mono,Center);
        auto arm=row.sub(61,5,74,30);
        if(button(arm,ic::CircleDot,in.armed?tr("Вкл","On"):tr("Выкл","Off"),in.armed?Danger:Subtle,
            tr("Готовность к записи","Arm for recording"),12.5f)){
            in.armed=!in.armed;draftListen[i]=false;
        }
        auto ch=row.sub(150,5,149,30);
        auto label=[](int n,bool stereo){
            return stereo?fmt(tr("Стерео  %d–%d","Stereo  %d–%d"),n+1,n+2):fmt(tr("Моно  %d","Mono  %d"),n+1);
        };
        bool missing=channels&&in.channel+int(in.stereo)>=channels;
        if(select(ch,label(in.channel,in.stereo),{},missing&&in.armed?pal.gold:0)){
            Choices list;
            auto add=[&](int n,bool stereo){
                list.emplace_back(label(n,stereo),[this,i,n,stereo]{
                    auto& next=draftInputs[i];next.channel=n;next.stereo=stereo;draftListen[i]=false;
                },ic::AudioLines,"",in.stereo==stereo&&in.channel==n,channels&&n+int(stereo)>=channels);
            };
            for(int j=0;j<maxInputs;++j)add(j,false);
            for(int j=0;j<maxInputs;j+=2)add(j,true);
            pop(std::move(list),ch,187);
        }
        auto dest=row.sub(334,5,280,30);
        glyph(row.sub(300,0,33,row.h),ic::ArrowRight,in.armed?pal.accent:pal.muted,16);
        auto* t=doc.track(in.track);
        const char* create=tr("Новая дорожка","New track");
        if(select(dest,t?t->name:create,{},t&&t->frozen?pal.gold:0)){
            Choices list;
            list.emplace_back(create,[this,i]{draftInputs[i].track=0;draftListen[i]=false;},ic::Plus,"",!t);
            for(auto& target:doc.tracks)list.emplace_back(target.name,[this,i,id=target.id]{
                draftInputs[i].track=id;draftListen[i]=false;
            },ic::AudioLines,"",t==&target,bool(target.frozen));
            pop(std::move(list),dest);
        }
        field(row.sub(630,5,118,30),in.gain,valueParam(tr("Усиление, дБ","Gain, dB"),-36,24,0,.1f,Unit::dB),false,{},in.armed?pal.gold:pal.muted);
        if(button(row.sub(770,5,81,30),ic::Headphones,draftListen[i]?tr("Вкл","On"):tr("Выкл","Off"),!in.armed?Disabled:draftListen[i]?Active:Subtle,
            tr("Слышать вход через эффекты дорожки при записи","Listen through track effects while recording"),12.5f))
            draftListen[i]=!draftListen[i];
        if(!in.armed)continue;
        ++count;if(draftListen[i])++listen;
        if(!t)++newTracks;
        bool duplicate=t&&!used.insert(t->id).second;
        if(!warning.empty())continue;
        if(missing)warning=fmt(tr("Строка %d. Выберите доступный канал.","Row %d. Choose an available input."),i+1);
        else if(duplicate)warning=tr("Назначьте отдельную дорожку каждому входу.","Select a separate destination track per input.");
        else if(t&&t->frozen)warning=tr("Сначала разморозьте выбранную дорожку.","Unfreeze the destination track first.");
    }
    if(!count)warning=tr("Включите хотя бы одну строку REC.","Arm at least one row with REC.");
    if(channels>maxInputs)warning=tr("Выберите устройство с 1–8 входами.","Choose a device with 1 to 8 inputs.");
    if(int(doc.tracks.size())+newTracks>maxTracks)warning=tr("Недостаточно свободных дорожек.","Not enough free tracks.");
    auto note=r.sub(0,427,r.w,35);
    glyph(note.left(30),listen?ic::Headphones:ic::Info,listen?pal.gold:pal.muted,17);
    text(note.sub(38,0,note.w-38,35),listen?
        tr("Для мониторинга используйте наушники. Эффекты дорожек не попадают в файлы.",
           "Use headphones to avoid feedback. Track effects are excluded from the recorded files."):
        tr("F9 включает запись. Входы сохраняются в проекте. Мониторинг при открытии всегда выключен.",
           "F9 starts recording. The input layout is saved with the project. Monitoring starts off when you reopen it."),
        13,listen?pal.gold:pal.muted);
    auto foot=r.foot(35);
    text(foot.left(554),warning.empty()?fmt(tr("Дорожек · %d      Новых · %d      WAV 32-bit float","Tracks · %d      New · %d      WAV 32-bit float"),count,newTracks):warning,
         13.5f,warning.empty()?pal.mint:pal.gold,Strong);
    if(button(foot.end(294).left(113),nullptr,tr("Отмена","Cancel"),Fill)){close();return;}
    if(button(foot.end(171),ic::Check,tr("Применить","Apply"),warning.empty()?Primary:Disabled)||
        (warning.empty()&&live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Enter,false))){
        if(doc.inputs!=draftInputs){
            rememberChange(tr("Входы записи","Recording inputs"));doc.inputs=draftInputs;
        }
        if(!prefs.audio.asio&&prefs.audio.input!=draftDevice){
            chooseDevice(true,draftDevice);transport.configure(prefs.audio);
        }
        listenInputs=draftListen;close();
    }
}
}

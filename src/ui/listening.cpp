#include "studio.hpp"

namespace ml::ui {
namespace {
string channels(int pair){return pair<0?tr("Авто","Auto"):fmt("%d / %d",pair*2+1,pair*2+2);}
int channelCount(const vector<DeviceInfo>& choices,const string& name){
    for(auto& d:choices)if(d.name==name)return clamp(d.channels,1,8);
    return 2;
}
}
void Studio::assignPFL(Id id){
    auto& chosen=monitor.pfl;
    auto it=std::find(chosen.begin(),chosen.end(),id);
    if(!id)chosen.clear();
    else if(it!=chosen.end())chosen.erase(it);
    else{
        if(!shift)chosen.clear();
        chosen.push_back(id);
    }
    graphDirty=true;
}
void Studio::chooseDevice(bool capture,string name){
    auto& a=prefs.audio;
    if(capture){
        if(name!=a.input){a.recordOffset=0;a.input=std::move(name);a.inputPair=-1;listenInputs={};prefs.record.monitor=false;}
    }else if(name!=a.output){
        a.recordOffset=0;a.output=std::move(name);a.mainPair=0;
        a.cueOutput.clear();a.cuePair=-1;
    }
}
void Studio::listenMenu(R at){
    auto& a=prefs.audio;
    Choices menu;
    for(int i=0;i<int(ListenProfile::Count);++i){
        auto v=ListenProfile(i);
        menu.emplace_back(profileName(v),[this,v]{
            prefs.audio.room.profile=v;transport.monitoring(prefs.audio.room);savePrefs();
        },v==ListenProfile::Headphones?ic::Headphones:ic::Speaker,"",v==a.room.profile);
    }
    menu.emplace_back();
    if(a.dual()){
        if(!monitor.pfl.empty())menu.emplace_back(tr("Сбросить Cue","Clear Cue"),[this]{assignPFL(0);},ic::VolumeX);
        menu.emplace_back(tr("Метроном в Cue","Metronome to Cue"),[this]{
            auto& m=prefs.audio.room;m.privateClick=!m.privateClick;transport.monitoring(m);
            graphDirty=true;savePrefs();
        },ic::Timer,"",a.room.privateClick);
    }
    menu.emplace_back(tr("Настроить выходы…","Configure outputs…"),[this]{settingsPage=6;show(Window::Settings);},ic::Settings2,"Ctrl Shift H");
    pop(std::move(menu),at,248);
}
void Studio::roomSettings(R r){
    auto& a=prefs.audio;auto& m=a.room;
    const auto was=m;
    auto row=[&](int y,int height=32){return r.sub(0,y,r.w,height);};
    auto pairPicker=[&](R b,bool input,int count,int& pair,int exclude=-1){
        if(select(b,channels(pair),tr("Пара каналов","Channel pair"))){
            Choices opts;
            if(input&&!a.asio)opts.emplace_back(tr("Свести в стерео","Downmix"),[&pair]{pair=-1;},nullptr,"",pair<0);
            for(int j=0;j<std::max(1,count/2);++j)
                opts.emplace_back(channels(j),[&pair,j]{pair=j;},nullptr,"",j==pair,j==exclude);
            pop(std::move(opts),b,132);
        }
    };
    auto device=[&](R b,bool in){
        if(a.asio){
            box(b,pal.control,5);text(b.pad(11,0),"ASIO   ·   "+a.asio.name,13.4f,pal.text,Strong);
            hint(b,tr("Сменить интерфейс можно на вкладке «Аудио»","Change the interface on the Audio tab"));
            return;
        }
        auto& current=in?a.input:a.output;
        auto& all=in?inputs:outputs;
        auto system=tr("Системное устройство","System default");
        if(select(b,current.empty()?system:current,current)){
            Choices rows;
            rows.emplace_back(system,[this,in]{chooseDevice(in,{});},nullptr,"",current.empty());
            for(auto& d:all)rows.emplace_back(d.name,[this,in,name=d.name]{chooseDevice(in,name);},nullptr,fmt("%d ch",d.channels),current==d.name);
            pop(std::move(rows),b);
        }
    };
    auto label=[&](R b,const char* s,C tint){text(b.left(150),s,13.7f,tint,Strong);};
    auto name=[&](R b){return b.sub(156,0,b.w-260,b.h);};
    auto top=row(0,22);
    text(top,tr("Пары каналов","Channel pairs"),15,pal.ink,Strong);
    if(button(top.end(143),ic::RefreshCw,tr("Обновить","Refresh"),Subtle,{},12)){
        if(a.asio){audioDriver(a.asio.name);return;}
        refreshAudioList();
    }
    int outs=channelCount(outputs,a.outputName()),ins=a.asio?a.asio.inputs:channelCount(inputs,a.input);
    auto main=row(32);label(main,tr("Основной выход","Main output"),pal.mint);
    device(name(main),false);
    pairPicker(main.end(96),false,outs,a.mainPair,a.separate()?-1:a.cuePair);
    auto cue=row(72);label(cue,tr("Наушники · Cue","Headphones · Cue"),pal.accent);
    auto title=a.dual()?(a.separate()?a.cueOutput:tr("Другая пара основного выхода","Other main device pair")):tr("Выключено","Off");
    auto dest=a.dual()?name(cue):cue.end(cue.w-156);
    if(select(dest,title,title)){
        Choices rows;
        rows.emplace_back(tr("Выключено","Off"),[&a]{a.cueOutput.clear();a.cuePair=-1;},nullptr,"",!a.dual());
        if(a.asio||!a.output.empty()){
            rows.emplace_back(tr("Другая пара основного выхода","Other main device pair"),[&a]{
                a.cueOutput.clear();a.cuePair=a.mainPair?0:1;
            },ic::Headphones,fmt("%d ch",outs),a.dual()&&!a.separate(),outs<4);
            for(auto& d:outputs)if(!a.asio&&d.name!=a.output)rows.emplace_back(d.name,[&a,name=d.name]{a.cueOutput=name;a.cuePair=0;},
                nullptr,fmt("%d ch",d.channels),d.name==a.cueOutput,d.channels<2);
            if(rows.size()==2&&outs<4)rows.emplace_back(tr("Требуется ещё одна стереопара","Another stereo pair is needed"),Action{},nullptr,"",false,true);
        }else rows.emplace_back(tr("Сначала выберите основной выход по имени","First choose a named main output"),Action{},nullptr,"",false,true);
        pop(std::move(rows),dest);
    }
    if(a.dual())pairPicker(cue.end(96),false,a.separate()?channelCount(outputs,a.cueOutput):outs,a.cuePair,a.separate()?-1:a.mainPair);
    auto input=row(112);label(input,tr("Вход записи","Recording input"),pal.text);
    device(name(input),true);
    if(ins<2)text(input.end(96),ins==1?tr("Моно","Mono"):"—",13,pal.muted,Strong,Center);
    else pairPicker(input.end(96),true,ins,a.inputPair);
    auto section=row(157,111);
    box(section,pal.graph,6);
    if(a.dual()){
        auto inner=section.pad(12,7);
        auto slider=[&](R b,const char* s,float& v,const Param& p,C color){
            text(b.left(160),s,13,pal.text,Strong);
            fader(b.sub(174,1,b.w-274,b.h-2),v,p,color,false,false);
            field(b.end(84),v,p,false,{},color);
        };
        slider(inner.top(26),tr("Громкость Cue","Cue level"),m.cueDb,valueParam(tr("Громкость Cue","Cue volume"),-72,0,-12,.1f,Unit::dB),pal.accent);
        slider(inner.top(26).shift(0,33),tr("Подмешать мастер","Blend in master"),m.mix,valueParam("Cue / Master",0,100,0,1,Unit::Percent),pal.mint);
        toggle(inner.foot(28).left(324),tr("Метроном только в наушниках","Metronome to Cue only"),m.privateClick);
        auto vu=inner.foot(28).end(203);
        auto scale=vu.left(137).pad(0,11);
        box(scale,pal.control,3);
        box(scale.left(scale.w*clamp((meters.peakCue+60)/60,0.f,1.f)),meters.peakCue>-.1f?pal.red:pal.mint,3);
        text(vu.end(58),level(meters.peakCue),12,pal.text,Mono,Right);
    }else{
        glyph(section.left(66),ic::Headphones,pal.accent,24);
        auto body=section.end(section.w-62).pad(8,11);
        text(body.top(24),tr("Отдельное прослушивание","Independent cue mix"),14,pal.ink,Strong);
        paragraph(body.foot(body.h-32),tr("Выберите основной выход по имени и второе устройство или другую пару. В микшере появятся кнопки наушников. Файлы из библиотеки тоже будут звучать в Cue.",
            "Select a named main output and another device or pair. Headphone buttons will appear in the mixer. Browser previews will also use Cue."),13.3f,pal.muted);
    }
    auto profile=row(283);
    label(profile,a.dual()?tr("Проверка в Cue","Cue profile"):tr("Прослушивание","Monitor profile"),pal.text);
    if(select(profile.end(profile.w-156),profileName(m.profile))){
        vector<string> names;
        for(int i=0;i<int(ListenProfile::Count);++i)names.emplace_back(profileName(ListenProfile(i)));
        options(profile.end(profile.w-156),names,int(m.profile),[this](int i){
            prefs.audio.room.profile=ListenProfile(i);transport.monitoring(prefs.audio.room);
        });
    }
    paragraph(row(321,34),profileHint(m.profile),13,pal.muted);
    auto band=row(353,30);
    if(m.profile==ListenProfile::Headphones){
        auto p=valueParam("Crossfeed",0,100,38,1,Unit::Percent);
        label(band,"Crossfeed",pal.accent);
        fader(band.sub(164,1,band.w-264,28),m.crossfeed,p,pal.accent,false,false);
        field(band.end(84),m.crossfeed,p,false,{},pal.accent);
    }else if(a.dual()){
        text(band,tr("В микшере удерживайте Shift, чтобы слушать несколько каналов вместе.","Shift-click headphones in the mixer to monitor multiple channels."),13,pal.muted);
    }
    if(was!=m)transport.monitoring(m);
    auto info=r.foot(41);
    paragraph(info,tr("Профиль влияет только на прослушивание. Пары каналов применяются после закрытия настроек.",
        "Profiles affect monitoring only. Channel routing takes effect when you close preferences."),13,pal.muted);
}
}

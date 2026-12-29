#include "studio.hpp"
namespace ml::ui {
void Studio::zoneMenu(R pos){
    auto& d=zones;
    if(d.bank.empty())return;
    Choices items;
    items.emplace_back(tr("Переименовать зону","Rename zone"),[this]{
        zoneStop();returnTo=Window::Zones;
        prompt(tr("Название зоны","Zone name"),zones.bank[zones.choice].name,[this](string value){
            if(!value.empty())zones.bank[zones.choice].name=value;
        });
    },ic::Pencil);
    items.emplace_back(tr("Заменить источник","Replace sample"),[this]{
        zoneStop();
        choose(Pick::Open,tr("Сэмпл","Sample"),mediaFilter(),prefs.mediaPath,false,[this](Files files){zoneLoad(std::move(files),true);});
    },ic::FolderOpen);
    items.emplace_back(tr("Создать копию","Duplicate zone"),[this]{
        auto& d=zones;
        auto next=d.bank[d.choice];next.token=newId();next.name+=" 2";
        d.bank.insert(d.bank.begin()+d.choice+1,std::move(next));d.refresh=true;
        zoneChoose(d.choice+1);
    },ic::Copy,"",false,d.bank.size()>=maxLayers);
    for(int dir:{-1,1}){
        int next=d.choice+dir;
        items.emplace_back(dir<0?tr("Переместить выше","Move up"):tr("Переместить ниже","Move down"),
            [this,next]{
                std::swap(zones.bank[zones.choice],zones.bank[next]);
                zoneChoose(next);zones.refresh=true;
            },dir<0?ic::ArrowUp:ic::ArrowDown,"",false,next<0||next>=int(d.bank.size()));
    }
    items.emplace_back();
    auto& row=d.bank[d.choice];
    auto option=[&](const char* title,bool SampleLayer::*field){
        items.emplace_back(title,[this,field]{
            auto& flag=zones.bank[zones.choice].*field;flag=!flag;zones.refresh=true;
        },nullptr,"",row.*field);
    };
    option(tr("Играть при отпускании","Trigger on release"),&SampleLayer::releaseKey);
    option(tr("Петля до отпускания","Exit loop on release"),&SampleLayer::sustainLoop);
    option(tr("Квадратичная динамика","Squared velocity response"),&SampleLayer::quadratic);
    items.emplace_back(tr("Заглушить другие зоны","Mute other zones"),[this]{
        auto& d=zones;
        for(int i=0;i<int(d.bank.size());++i)d.bank[i].muted=i!=d.choice;
        d.refresh=true;
    },ic::VolumeX);
    items.emplace_back(tr("Включить все зоны","Unmute all zones"),[this]{
        for(auto& row:zones.bank)row.muted=false;
        zones.refresh=true;
    },ic::Volume2);
    items.emplace_back();
    items.emplace_back(tr("Удалить зону","Remove zone"),[this]{
        auto& d=zones;
        zoneStop();d.bank.erase(d.bank.begin()+d.choice);
        zoneChoose(d.choice);d.refresh=true;
    },ic::Trash2,"",false,false,pal.red);
    pop(std::move(items),pos,253);
}
void Studio::zoneFromSource(R pos){
    using namespace multisample;
    Choices choices;
    auto ready=[this](SampleLayer layer){
        if(zones.bank.size()>=maxLayers)return;
        zones.bank.push_back(std::move(layer));zones.view=0;zones.refresh=true;
        zoneChoose(int(zones.bank.size())-1);
    };
    for(auto& source:doc.tracks)for(auto& part:source.clips)if(!part.midi&&part.src){
        choices.emplace_back(source.name+" / "+part.name,[this,id=part.id,ready]{
            auto* c=doc.find(id).second;
            if(!c||!c->src)return;
            auto split=sliceToPads(*c,doc,std::array<double,1>{0.});
            auto next=multisample::create(split.pads.begin()->second,int(zones.first));
            next.name=c->name;next.zone.mode=SampleMode::Gate;
            ready(std::move(next));
        },ic::AudioWaveform,timecode(part.duration,false));
    }
    for(auto& t:doc.tracks){
        if(t.sampler)choices.emplace_back(t.name+" · "+utf8(t.sampleFile.filename()),[this,id=t.id,ready]{
            if(auto* t=doc.track(id);t&&t->sampler){
                auto row=multisample::create({t->sampleFile,t->sampler,t->sample,utf8(t->sampleFile.stem())},int(t->sample.root));
                row.zone.attack=t->attack;row.zone.release=t->release;ready(std::move(row));
            }
        },ic::Piano);
        if(!t.pads.empty())choices.emplace_back(t.name+fmt(tr(" · Пэды %d"," · %d pads"),int(t.pads.size())),[this,id=t.id,ready]{
            if(auto* t=doc.track(id))for(auto& [key,pad]:t->pads)if(pad.src){
                auto row=multisample::create(pad,key);row.keys={key,key};ready(std::move(row));
            }
        },ic::Grid2x2,"",false,zones.bank.size()+t.pads.size()>maxLayers);
        if(t.id!=zones.target&&!t.layers.empty())choices.emplace_back(t.name+fmt(tr(" · Зоны %d"," · %d zones"),int(t.layers.size())),
            [this,id=t.id,ready]{
                if(auto* t=doc.track(id))for(auto row:t->layers){row.token=newId();ready(std::move(row));}
            },ic::Layers,"",false,zones.bank.size()+t.layers.size()>maxLayers);
    }
    if(choices.empty())message(tr("Сначала добавьте звук или загрузите сэмплы из папки","Add a sound to the project or load samples from disk"));
    else pop(std::move(choices),pos,314);
}
}

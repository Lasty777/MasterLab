#include "surface.hpp"

namespace ml::surface {
const char* title(Command c){
    static constexpr Text descriptions[]={
        {"Старт и пауза","Play or pause"},{"Воспроизвести","Play"},{"Остановить","Stop"},{"В начало","Rewind"},
        {"Цикл","Loop"},{"Метроном","Metronome"},{"Задать темп · TAP","Tap tempo"},{"Перейти к маркеру","Go to marker"},
        {"Предыдущий маркер","Previous marker"},{"Следующий маркер","Next marker"},
        {"Запустить сцену","Launch scene"},{"Запустить ячейку","Launch slot"},{"Остановить дорожку сцены","Stop track clips"},
        {"Остановить все клипы","Stop all clips"},{"Вернуться к аранжировке","Back to arrangement"},
        {"Предыдущие 8 дорожек","Previous 8 tracks"},{"Следующие 8 дорожек","Next 8 tracks"},
        {"Выбрать дорожку","Select track"},{"Заглушить","Mute"},{"Соло","Solo"},{"Обход эффектов","Bypass effects"},
        {"Моно канала","Channel mono"},{"Приглушить монитор","Dim monitor"},{"Монитор в моно","Monitor in mono"},
        {"Мастер до и после","Master before / after"},
        {"Уровень","Volume"},{"Панорама","Pan"},{"Ширина","Width"},{"Коррекция уровня","Gain trim"},
        {"Посыл","Send"},{"Макрос","Macro"},{"Кроссфейдер","Crossfader"}
    };
    static_assert(std::size(descriptions)==int(Command::Count));
    return descriptions[clamp(int(c),0,int(Command::Count)-1)].get();
}
const char* modeName(Mode m){
    switch(m){
        case Mode::Direct:return tr("Прямое управление","Direct");
        case Mode::Pickup:return tr("Подхват","Pickup");
        case Mode::Twos:return tr("Энкодер · 1 / 127","Encoder · 1 / 127");
        case Mode::Offset:return tr("Энкодер · 65 / 63","Encoder · 65 / 63");
        default:return tr("Энкодер · 1 / 65","Encoder · 1 / 65");
    }
}
bool Input::valid()const{
    if(kind==Kind::Key)return number>=0&&number<keyCount&&number!=20&&channel>=0&&channel<=1; // keep K for the piano
    return (kind==Kind::CC||kind==Kind::Note)&&number>=0&&number<(kind==Kind::Note?128:120)&&channel>=1&&channel<=16;
}
bool Mapping::strip()const{
    return command==Command::Slot||command==Command::StopTrack||
        (command>=Command::Select&&command<=Command::Mono)||(continuous()&&command!=Command::Cross);
}
int Mapping::positions()const{
    if(!strip())return 1;
    switch(place){
        case Place::Track:return maxTracks;
        case Place::Bank:return bankSize;
        case Place::Selected:return 1;
        default:break;
    }
    if(command==Command::Slot||command==Command::StopTrack||command==Command::Select)return 0;
    if(place==Place::Group)return maxGroups;
    if(command==Command::Send)return 0;
    if(place==Place::Return)return maxReturns;
    if(place==Place::Master&&command!=Command::Mute&&command!=Command::Solo)return 1;
    return 0;
}
int Mapping::arguments()const{
    switch(command){
        case Command::Slot:case Command::Scene:return 64;
        case Command::Marker:return 128;
        case Command::Macro:return macroCount;
        case Command::Send:return maxReturns;
        default:return 1;
    }
}
bool Mapping::valid()const{
    return source.valid()&&int(command)>=0&&command<Command::Count&&(!continuous()||source.kind==Kind::CC)
        &&int(place)>=0&&int(place)<=lastPlace&&index>=0&&index<positions()&&argument>=0&&argument<arguments()
        &&int(mode)>=0&&mode<=Mode::Sign&&low>=0&&low<=1&&high>=0&&high<=1&&(!continuous()||std::abs(high-low)>.00001f)
        &&steps>=4&&steps<=4096;
}
Id Mapping::resolve(const Project& p,Id selected,int page)const{
    if(!strip()||place==Place::Master)return p.master.id;
    if(place==Place::Selected)return p.track(selected)?selected:0;
    if(place==Place::Group)return index>=0&&index<int(p.groups.size())?p.groups[index].id:0;
    if(place==Place::Return)return index>=0&&index<int(p.returns.size())?p.returns[index].id:0;
    int n=index+(place==Place::Bank?bankSize*clamp(page,0,pages-1):0);
    return n>=0&&n<int(p.tracks.size())?p.tracks[n].id:0;
}
int Profile::find(Input src)const{
    for(size_t i=0;i<items.size();++i)if(items[i].source==src)return int(i);
    return -1;
}
bool Profile::set(Mapping binding,int replace){
    if(!binding.valid()||replace>=int(items.size())||replace< -1)return false;
    int i=find(binding.source);
    if(replace<0){
        if(i>=0||items.size()>=capacity)return false;
        items.push_back(binding);
    }else{
        if(i>=0&&i!=replace)return false;
        items[replace]=binding;
    }
    return true;
}
bool Profile::fill(Mapping binding,int count){
    if(count<1||count>bankSize||!binding.valid()||(!binding.strip()&&binding.arguments()==1))return false;
    auto proposed=*this;
    for(int i=0;i<count;++i){
        if(!proposed.set(binding))return false;
        ++binding.source.number;
        if(binding.strip()&&binding.positions()>1)++binding.index;
        else ++binding.argument;
    }
    items.swap(proposed.items);return true;
}
Move Tracker::feed(const Mapping& m,Id id,int value,float current){
    if(id!=destination){*this={};destination=id;}
    if(!id||value<0||value>127)return {};
    int before=std::exchange(previous,value);
    bool pressed=value>=(m.source.kind==Kind::CC?64:1);
    bool held=std::exchange(down,pressed);
    if(!m.continuous())return {pressed&&!held,false,pressed?1.f:0.f};
    float range=m.high-m.low;
    float low=std::min(m.high,m.low),high=std::max(m.high,m.low);
    float v=m.low+range*float(value)/127;
    if(m.mode==Mode::Pickup){
        float from=m.low+range*float(before)/127;
        float tolerance=std::abs(range)*.51f/127.f+.0001f;
        bool crossed=before>=0&&(from-current)*(v-current)<=0;
        bool pickup=std::abs(last-current)<=.0001f||std::abs(v-current)<=tolerance||crossed;
        if(!pickup)return {false,true,v};
    }else if(m.mode!=Mode::Direct){
        int increment=m.mode==Mode::Twos?(value<64?value:value-128):
                      m.mode==Mode::Offset?value-64:value<64?value:64-value;
        if(!increment)return {};
        v=current+increment*range/m.steps;
    }
    last=clamp(v,low,high);
    return {std::abs(last-current)>.0000001f,false,last};
}
}

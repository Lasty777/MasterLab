#include "model.hpp"

namespace ml {
void Branches::constrain(int rate){
    count=clamp(count,2,4);
    mode=SplitMode(clamp(int(mode),0,int(SplitMode::Count)-1));
    float low=35,cap=std::min(21500.f,.46f*rate);
    for(int i=0;i<3;++i){
        cuts[i]=clamp(std::isfinite(cuts[i])?cuts[i]:low,low,cap/std::pow(1.05f,float(2-i)));
        low=std::min(cap,cuts[i]*1.05f);
    }
}
string Branches::name(int i)const{
    if(i<0||i>3)return {};
    if(!names[i].empty())return names[i];
    if(mode==SplitMode::MidSide&&i<2)return i?"Side":"Mid";
    if(mode==SplitMode::LeftRight&&i<2)return i?tr("Правый","Right"):tr("Левый","Left");
    if(bands()&&i<size()){
        if(!i)return tr("Низ","Low");
        if(i==size()-1)return tr("Верх","High");
        if(size()==3)return tr("Середина","Mid");
        return i==1?tr("Нижняя середина","Low mid"):tr("Верхняя середина","High mid");
    }
    return fmt(tr("Цепь %c","Chain %c"),'A'+i);
}
namespace split {
const char* title(SplitMode m){
    constexpr Text titles[]={{"Смешивание","Blend"},{"Сумма","Sum"},{"Зоны выбора","Selector zones"},
        {"Mid / Side","Mid / Side"},{"Left / Right","Left / Right"},
        {"2 полосы","2 bands"},{"3 полосы","3 bands"},{"4 полосы","4 bands"}};
    return titles[clamp(int(m),0,int(SplitMode::Count)-1)].get();
}
Device definition(){
    Device device{{"Параллельные цепи","Parallel chains"},
        {"До четырёх цепей, зоны, стереоканалы и линейно-фазовое разделение частот",
         "Up to four lanes, chain selector, stereo routing and linear-phase crossovers"},
        {{{"Селектор","Selector"},0,127,0,.001f},{{"Выход","Output"},-48,18,0,.1f,Unit::dB}}};
    static constexpr Text titles[4][Stride]={
        {{"A · Уровень","A · Gain"},
         {"A · Панорама","A · Balance"},
         {"A · Ширина","A · Width"},
         {"A · Включить","A · On"},
         {"A · Соло","A · Solo"},
         {"A · Полярность","A · Invert"},
         {"A · Начало зоны","A · Zone start"},
         {"A · Конец зоны","A · Zone end"},
         {"A · Вход","A · Fade in"},
         {"A · Выход","A · Fade out"}},
        {{"B · Уровень","B · Gain"},
         {"B · Панорама","B · Balance"},
         {"B · Ширина","B · Width"},
         {"B · Включить","B · On"},
         {"B · Соло","B · Solo"},
         {"B · Полярность","B · Invert"},
         {"B · Начало зоны","B · Zone start"},
         {"B · Конец зоны","B · Zone end"},
         {"B · Вход","B · Fade in"},
         {"B · Выход","B · Fade out"}},
        {{"C · Уровень","C · Gain"},
         {"C · Панорама","C · Balance"},
         {"C · Ширина","C · Width"},
         {"C · Включить","C · On"},
         {"C · Соло","C · Solo"},
         {"C · Полярность","C · Invert"},
         {"C · Начало зоны","C · Zone start"},
         {"C · Конец зоны","C · Zone end"},
         {"C · Вход","C · Fade in"},
         {"C · Выход","C · Fade out"}},
        {{"D · Уровень","D · Gain"},
         {"D · Панорама","D · Balance"},
         {"D · Ширина","D · Width"},
         {"D · Включить","D · On"},
         {"D · Соло","D · Solo"},
         {"D · Полярность","D · Invert"},
         {"D · Начало зоны","D · Zone start"},
         {"D · Конец зоны","D · Zone end"},
         {"D · Вход","D · Fade in"},
         {"D · Выход","D · Fade out"}}
    };
    for(int i=0;i<4;++i){
        const auto* t=titles[i];
        auto& p=device.args;
        p.push_back({t[Level],-90,18,0,.1f,Unit::dB});
        p.push_back({t[Balance],-100,100,0,.1f,Unit::Percent});
        p.push_back({t[Width],0,200,100,.1f,Unit::Percent});
        p.push_back({t[Active],0,1,1,1});p.push_back({t[Solo],0,1,0,1});p.push_back({t[Flip],0,1,0,1});
        p.push_back({t[First],0,127,float(i==1?48:0),1});
        p.push_back({t[Last],0,127,float(i==0?79:127),1});
        p.push_back({t[FadeIn],0,127,float(i==1?31:0),1});
        p.push_back({t[FadeOut],0,127,float(i==0?31:0),1});
    }
    return device;
}
void zones(Slot& m,int count){
    count=clamp(count,2,4);
    int fade=32/count;
    for(int i=0;i<4;++i){
        auto* p=m.p.data()+part(i);
        p[First]=!i||i>=count?0.f:float(128*i/count-fade);
        p[Last]=i>=count-1?127.f:float(128*(i+1)/count+fade-1);
        p[FadeIn]=p[First]?float(2*fade-1):0;
        p[FadeOut]=p[Last]<127?float(2*fade-1):0;
    }
}
float weight(const float* p,float position){
    auto a=std::min(p[First],p[Last]),b=std::max(p[First],p[Last]);
    if(position<a||position>b)return 0;
    auto span=std::max(b-a,1.f);
    float up=p[FadeIn]>0?(position-a)/std::min(span,p[FadeIn]):1.f;
    float down=p[FadeOut]>0?(b-position)/std::min(span,p[FadeOut]):1.f;
    return std::min({1.f,up,down});
}
void order(Chain& chain){
    // Ownership is explicit. Moving or removing a rack cannot capture
    // unrelated devices. Orphaned effects are returned to the serial path.
    for(auto& slot:chain)if(slot.parent){
        auto* rack=findSlot(chain,slot.parent);
        if(!slot.branchable()||!rack||rack->type!=Fx::Parallel||!rack->split||
           slot.branch<0||slot.branch>=rack->split->size()){
            slot.parent=0;slot.branch=0;
        }
    }
    Chain result;result.reserve(chain.size());
    for(auto& slot:chain)if(!slot.parent){
        auto id=slot.id;bool root=slot.type==Fx::Parallel;
        result.push_back(std::move(slot));
        if(root)for(int lane=0;lane<4;++lane)for(auto& child:chain)
            if(child.parent&&child.parent==id&&child.branch==lane)result.push_back(std::move(child));
    }
    chain=std::move(result);
}
bool assign(Chain& chain,Id child,Id parent,int branch,bool before){
    auto* effect=findSlot(chain,child);auto* rack=findSlot(chain,parent);
    if(!effect||!effect->branchable()||!rack||rack->type!=Fx::Parallel||!rack->split||branch>=rack->split->size())return false;
    auto moving=std::move(*effect);chain.erase(chain.begin()+(effect-chain.data()));
    moving.parent=branch>=0?parent:0;moving.branch=std::max(0,branch);
    size_t i=size_t(findSlot(chain,parent)-chain.data());
    if(!before||branch>=0){
        ++i;while(i<chain.size()&&chain[i].parent==parent)++i;
    }
    chain.insert(chain.begin()+i,std::move(moving));
    order(chain);return true;
}
}
}

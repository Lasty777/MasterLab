#include "model.hpp"
#include "audio/instruments.hpp"
#include "audio/space.hpp"
#include "audio/spectral.hpp"
#include "audio/limiting.hpp"

namespace ml {
float Param::safe(float v)const{return std::isfinite(v)?clamp(v,min,max):initial;}
float Param::normalized(float x)const {
    if(!(max>min))return 0;
    x=safe(x);
    return log&&min>0?std::log(x/min)/std::log(max/min):(x-min)/(max-min);
}
float Param::actual(float x)const {
    x=clamp(x,0.f,1.f);
    float v=log&&min>0?min*std::pow(max/min,x):std::lerp(min,max,x);
    return safe(step>0.f?std::round(v/step)*step:v);
}
string Param::value(float v)const {
    switch(unit){
    case Unit::dB:return fmt("%+.1f dB",v);
    case Unit::Hz:return v<10?fmt("%.2f Hz",v):hz(v);
    case Unit::Ms:if(step<=.01f)return fmt("%.2f ms",v);
        return v>=1000?fmt("%.2f s",v*.001f):v<10?fmt("%.1f ms",v):fmt("%.0f ms",v);
    case Unit::Ratio:return fmt("%.1f:1",v);
    case Unit::Percent:return fmt("%.0f%%",v);
    case Unit::Q:return fmt("%.2f",v);
    case Unit::Division:return divisionName(int(v));
    case Unit::Times:return fmt("%.0f×",v);
    case Unit::DbOct:return fmt("%.0f dB/oct",v);
    case Unit::Semitone:return fmt("%+.1f st",v);
    case Unit::Second:return fmt("%.2f s",v);
    case Unit::LUFS:return fmt("%.1f LUFS",v);
    case Unit::TruePeak:return fmt("%.1f dBTP",v);
    case Unit::Plain:return fmt(step>=1||step<=0?"%.0f":step>=.1f?"%.1f":step>=.01f?"%.2f":step>=.001f?"%.3f":"%.4f",v);
    }
    return {};
}
const char* filterName(int k){
    static constexpr Text filters[]={{"Колокол","Bell"},{"Нижняя полка","Low shelf"},{"Верхняя полка","High shelf"},
        {"Срез НЧ","High-pass"},{"Срез ВЧ","Low-pass"},{"Режектор","Notch"},{"Полосовой","Band-pass"}};
    return filters[clamp(k,0,6)].get();
}
const char* channelName(int k) {
    constexpr const char* names[]={"Stereo","Mid","Side","Left","Right"};return names[clamp(k,0,4)];
}
namespace {
Param db(Text t,float x,float lo=-24,float hi=24){return {t,lo,hi,x,.1f,Unit::dB};}
Param pct(Text t,float x,float lo=0,float hi=100){return {t,lo,hi,x,1,Unit::Percent};}
Param freq(Text t,float x,float lo=20,float hi=20000){return {t,lo,hi,x,lo<1?.01f:1.f,Unit::Hz,true};}
Param ms(Text t,float x,float lo=.1f,float hi=1000){return {t,lo,hi,x,.1f,Unit::Ms,true};}
Param q(float x){return {{"Добротность","Q"},.1f,18,x,.01f,Unit::Q,true};}
Param ratio(float x){return {{"Степень","Ratio"},1,20,x,.1f,Unit::Ratio,true};}
Param threshold(float x){return db({"Порог","Threshold"},x,-72,0);}
Param atk(float x){return ms({"Атака","Attack"},x,.1f,250);}
Param rel(float x){return ms({"Возврат","Release"},x,5,3000);}
Param drive(float x){return db({"Драйв","Drive"},x,0,30);}
Param width(Text t={"Ширина","Width"}){return pct(t,100,0,200);}
Device equalizer(){
    Device d{{"Эквалайзер","Equalizer"},{"8 полос с выбором канала и формы фильтра","8 bands with independent filters and channels"}};
    constexpr float f[bands]{55,125,300,700,1600,3700,8200,15000};
    for(int i=0;i<bands;++i) {
        float kind=i==0?1:i==bands-1?2:0;
        d.args.insert(d.args.end(),{freq({"Частота","Frequency"},f[i]),db({"Усиление","Gain"},0,-18,18),q(i==0||i==bands-1?.707f:1),
            {{"Форма","Type"},0,6,kind,1},{{"Канал","Channel"},0,4,0,1},{{"Активна","Active"},0,1,1,1}});
    }
    return d;
}
Device graphic(){
    Device d{{"Графический EQ","Graphic EQ"},{"20 полос с фиксированными частотами","20 fixed frequency bands"}};
    for(int i=0;i<20;++i)d.args.push_back(db({"Усиление","Gain"},0,-12,12));
    return d;
}
}
static Device fourBand(){
    Device d{{"Динамика · 4 полосы","4-band dynamics"},
        {"Разделение LR4, сжатие, расширение и контроль разницы","LR4 splits, compression, expansion and delta monitor"}};
    d.args={freq({"Раздел 1","Split 1"},120,35,320),freq({"Раздел 2","Split 2"},900,350,2100),
        freq({"Раздел 3","Split 3"},5100,2150,16000),{{"Разница","Delta"},0,1,0,1}};
    for(int i=0;i<4;++i){
        auto a=atk(30.f/(1<<i)), r=rel(200.f-35.f*i);
        d.args.insert(d.args.end(),{
            threshold(-20.f-i*2),ratio(1.7f),a,r,db({"Колено","Knee"},5,0,18),
            db({"Усиление","Gain"},0,-18,18),width(),db({"Предел","Range"},9,0,36),
            {{"Режим","Mode"},0,3,0,1},{{"Состояние","State"},0,2,0,1},{{"Соло","Solo"},0,1,0,1}
        });
    }
    return d;
}
const Device& device(Fx type){
    static const std::array<Device,size_t(Fx::Count)> catalog={{
        equalizer(),graphic(),
        {{"Фильтры","Filters"},{"Убирают гул и избыточный верх","Remove rumble and tame the top end"},
         {freq({"Срез НЧ","Low cut"},26,10,3000),freq({"Срез ВЧ","High cut"},20000,200,22000),q(.707f),{{"Крутизна","Slope"},12,48,12,12,Unit::DbOct}}},
        {{"Наклон EQ","Tilt EQ"},{"Баланс низких и высоких частот","Balance bass and treble"},
         {db({"Наклон","Tilt"},0,-9,9),freq({"Центр","Pivot"},1000,80,6000)}},
        {{"Динамический EQ","Dynamic EQ"},{"Подавление резонанса выше порога","Attenuate resonances only above threshold"},
         {freq({"Частота","Frequency"},3100,50,18000),q(2),threshold(-24),db({"Диапазон","Range"},-4,-18,12),atk(6),rel(110)}},
        {{"Компрессор","Compressor"},{"Связанная стереокомпрессия с мягким коленом","Linked stereo compression with soft knee"},
         {threshold(-18),ratio(2),atk(24),rel(160),db({"Колено","Knee"},6,0,18),db({"Компенсация","Makeup"},0,-12,24)}},
        {{"Мультикомпрессор","Multiband"},{"Три диапазона с индивидуальными порогами","Three bands with independent thresholds"},
         {freq({"Низ","Low split"},160,35,800),freq({"Верх","High split"},2700,900,12000),threshold(-18),threshold(-18),threshold(-20),ratio(1.7f),atk(20),rel(175),
          db({"Низ","Low gain"},0,-12,12),db({"Середина","Mid gain"},0,-12,12),db({"Верх","High gain"},0,-12,12),{{"Соло полосы","Solo band"},0,3,0,1}}},
        {{"Шумовой гейт","Noise gate"},{"Ослабляет шум в паузах","Reduce noise between phrases"},
         {threshold(-48),db({"Ослабление","Range"},-45,-90,0),atk(2),ms({"Удержание","Hold"},60,1,500),rel(120)}},
        {{"Деэссер","De-esser"},{"Усмиряет свистящие и шипящие","Reduce harsh sibilants"},
         {freq({"Частота","Frequency"},6800,2500,14000),threshold(-27),db({"Глубина","Depth"},6,0,20),atk(1),rel(65)}},
        {{"Транзиенты","Transients"},{"Раздельное управление атакой и хвостом","Shape the attack and sustain of each hit"},
         {pct({"Атака","Attack"},15,-100,100),pct({"Тело","Sustain"},0,-100,100),ms({"Контур","Contour"},100,15,600)}},
        {{"Сатурация","Saturation"},{"Плавное насыщение и асимметрия","Soft saturation with adjustable asymmetry"},
         {drive(4),pct({"Асимметрия","Bias"},0,-100,100),db({"Выход","Output"},-2)},.35f},
        {{"Эксайтер","Exciter"},{"Добавляет гармоники выше частоты раздела","Add harmonics above the crossover"},
         {freq({"Частота","Cutoff"},3800,400,12000),drive(8),pct({"Количество","Amount"},20)}},
        {{"Стерео","Stereo"},{"Ширина и независимый уровень Mid и Side","Stereo width with separate Mid and Side levels"},
         {width(),db({"Центр","Mid"},0,-18,18),db({"Края","Side"},0,-18,18),pct({"Баланс","Balance"},0,-100,100)}},
        {{"Стерео по полосам","Stereo imager"},{"Разная ширина для низа, середины и верха","Independent low, mid and high width"},
         {freq({"Низ","Low split"},150,35,800),freq({"Верх","High split"},3000,900,12000),width({"Низ","Low"}),width({"Середина","Mid"}),width({"Верх","High"})}},
        {{"Моно-бас","Mono bass"},{"Собирает низкие частоты в центре","Center the low frequencies"},
         {freq({"Частота","Frequency"},110,30,450),pct({"Глубина","Amount"},100)}},
        {{"Клиппер","Clipper"},{"Мягкое или жёсткое ограничение пиков","Adjustable soft-to-hard clipping"},
         {drive(2),db({"Потолок","Ceiling"},-.5f,-12,0),pct({"Мягкость","Softness"},35)}},
        limiting::definition(),
        {{"Уровень и фаза","Utility"},{"Обрезка DC, полярность и обмен каналов","Remove DC, flip polarity or swap channels"},
         {db({"Уровень","Gain"},0,-60,24),{{"Инверсия L","Invert L"},0,1,0,1},{{"Инверсия R","Invert R"},0,1,0,1},{{"Обмен L/R","Swap L/R"},0,1,0,1},{{"Убрать DC","DC filter"},0,1,1,1}}},
        {{"Эхо","Delay"},{"Стереозадержка с фильтром и обратной связью","Stereo delay with feedback and filtering"},
         {ms({"Время","Time"},375,1,2000),pct({"Повтор","Feedback"},34,0,92),freq({"Фильтр","Damping"},6200,500,18000),pct({"Пинг-понг","Ping-pong"},70)},.25f},
        {{"Ревербератор","Reverb"},{"Пространство с регулируемым затуханием","Envelope and tone of the room reflections"},
         {pct({"Размер","Size"},48),pct({"Затухание","Decay"},55),pct({"Поглощение","Damping"},56),ms({"Предзадержка","Pre-delay"},14,1,180),width()},.22f},
        {{"Хорус","Chorus"},{"Модулированная задержка со сдвигом фазы","Modulated short stereo delay"},
         {freq({"Скорость","Rate"},.45f,.05f,12),ms({"Глубина","Depth"},5,.2f,14),ms({"Задержка","Delay"},14,8,35)},.3f},
        {{"Фейзер","Phaser"},{"Подвижные гребни и провалы спектра","Moving spectral notches"},
         {freq({"Скорость","Rate"},.35f,.04f,10),freq({"Частота","Center"},950,100,4800),pct({"Глубина","Depth"},60)},.5f},
        {{"Тремоло","Tremolo"},{"Ритмическая модуляция громкости и панорамы","Modulate gain and pan over time"},
         {freq({"Скорость","Rate"},4,.1f,18),pct({"Глубина","Depth"},45),pct({"Стерео","Stereo"},30)}},
        {{"Биткрашер","Bitcrusher"},{"Снижение частоты и разрядности","Reduce resolution and hold samples"},
         {{{"Бит","Bits"},2,16,10,1},{{"Прореживание","Downsample"},1,64,3,1,Unit::Times}}},
        fourBand(),
        {{"Вращение фазы","Phase rotation"},{"Всепропускающие фильтры для асимметричных сигналов","All-pass stages for asymmetric waveforms"},
         {freq({"Центр","Center"},140,30,12000),q(.707f),{{"Ступени","Stages"},1,8,2,1},{{"Канал","Channel"},0,4,0,1}}},
        polyDefinition(),arpDefinition(),
        {{"Свёртка IR","Convolution IR"},{"Реверберация по импульсу помещения или кабинета","Impulse responses for spaces and cabinets"},
         {ms({"Задержка","Pre-delay"},6,0,250),freq({"Срез НЧ","Low cut"},80,10,2500),freq({"Срез ВЧ","High cut"},12500,800,22000),
          width(),db({"Выход","Output"},0,-48,18),pct({"Приглушение","Ducking"},0),rel(320),pct({"Моно на входе","Input mono"},10)},.24f},
        {{"Стереоэхо","Stereo echo"},{"Независимые синхронные повторы, пинг-понг и модуляция","Dual tempo delays, ping-pong and modulation"},
         {{{"Доля L","Sync L"},0,divisionCount-1,11,1,Unit::Division},{{"Доля R","Sync R"},0,divisionCount-1,9,1,Unit::Division},
          ms({"Время L","Time L"},375,1,4000),ms({"Время R","Time R"},250,1,4000),pct({"Повтор","Feedback"},37,0,98),
          pct({"Пинг-понг","Ping-pong"},70),freq({"Срез НЧ","Low cut"},110,10,3000),freq({"Срез ВЧ","High cut"},6800,300,22000),
          drive(1),freq({"Скорость","Mod rate"},.5f,.05f,12),ms({"Глубина","Mod depth"},.3f,0,18),width(),
          pct({"Приглушение","Ducking"},0),rel(220),db({"Выход","Output"},0,-48,18),{{"Связать L/R","Link L/R"},0,1,0,1}},.25f},
        split::definition(),spectral::definition(),
        {{"Плагин","Plug-in"},{"Внешний VST2 или VST3","External VST2 or VST3"},{}}
    }};
    return catalog.at(size_t(type));
}
Slot::Slot(Fx t):type(t){if(type==Fx::Convolution)impulse=make_shared<Impulse>();reset();}
void Slot::reset() {
    if(type==Fx::Parallel&&!split)split=make_shared<Branches>();
    auto& d=device(type);mix=d.mix;p.fill(0);phase=0;oversampling=1;resolution=2048;
    for(size_t i=0;i<d.args.size();++i)p[i]=d.args[i].initial;
    if(type==Fx::Parallel&&split)ml::split::zones(*this,split->count);
}
Slot* findSlot(Chain& fx,Id id){for(auto& x:fx)if(x.id==id)return &x;return nullptr;}
const vector<Text>& presetNames(){
    static const vector<Text> titles={{"Чистый мастер","Clean master"},{"Мягкая плотность","Soft glue"},
        {"Воздушный вокал","Vocal clarity"},{"Тёплая лента","Warm tape"},{"Электроника","Electronic"},
        {"Речь и подкасты","Voice and podcast"},{"Прозрачный верх","Open highs"},{"Плотный бас","Solid lows"},
        {"Снять резкость","Tame harshness"},{"Расширить сцену","Wide stage"},{"Только защита","Peak protection"},
        {"Пустая цепь","Empty chain"}};
    return titles;
}
Chain masterPreset(int index) {
    Chain chain;
    auto add=[&](Fx fx,std::initializer_list<float> values={},bool on=true)->Slot&{
        auto& m=chain.emplace_back(fx);m.enabled=on;std::copy(values.begin(),values.end(),m.p.begin());return m;
    };
    if(index==11)return {};
    if(index==10)return {Fx::Limiter};
    auto& filter=add(Fx::Filter,{},index!=0);
    if(index==5)filter.p[0]=74;
    auto& eq=add(Fx::Eq);
    auto gain=[&](int i,float v){eq.p[i*eqStride+1]=v;};
    switch(index){
    case 0:add(Fx::Comp,{},false);add(Fx::Stereo);add(Fx::Saturate,{},false);break;
    case 1:gain(1,.6f);gain(3,-.4f);gain(6,.9f);add(Fx::Comp,{-17,1.55f,30,230,8,.7f});break;
    case 2:gain(2,-1.3f);gain(5,1.1f);gain(7,1.3f);add(Fx::DeEss);add(Fx::Comp,{-20,2.4f,14,140,6,2});break;
    case 3:gain(1,1);gain(7,-1);add(Fx::Saturate,{5,13,-2});add(Fx::Comp,{-16,1.45f,35,260});break;
    case 4:gain(0,1.2f);gain(2,-.8f);gain(6,.8f);add(Fx::Bass);add(Fx::Multiband);add(Fx::Imager,{130,3300,75,105,120});add(Fx::Clipper,{1,-.4f,15});break;
    case 5:gain(2,-1.5f);gain(5,1.1f);add(Fx::Gate);add(Fx::DeEss);add(Fx::Comp,{-24,3,8,150,8,3});add(Fx::Stereo,{0});break;
    case 6:gain(6,.7f);gain(7,1.6f);add(Fx::DeEss);add(Fx::Exciter,{6800,4,15});break;
    case 7:gain(0,.6f);gain(1,.9f);gain(2,-.7f);add(Fx::Bass);add(Fx::Comp,{-18,1.7f,30,180});break;
    case 8:gain(6,-.6f);add(Fx::Dynamic,{3600,1.4f,-28,-4});add(Fx::DeEss,{7400,-24,4});break;
    case 9:add(Fx::Imager,{135,4000,70,105,119});add(Fx::Bass);break;
    default:break;
    }
    add(Fx::Limiter);
    return chain;
}
}

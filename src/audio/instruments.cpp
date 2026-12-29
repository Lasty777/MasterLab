#include "instruments.hpp"

namespace ml {
namespace {
Param amount(Text title,float init,float lo=0,float hi=100){return {title,lo,hi,init,.1f,Unit::Percent};}
Param integer(Text title,int init,int lo,int hi){return {title,float(lo),float(hi),float(init),1};}
Param duration(Text title,float init){return {title,.1f,12000,init,.1f,Unit::Ms,true};}
Param pitch(Text title,float init=0){return {title,-36,36,init,1,Unit::Semitone};}
}
Device polyDefinition(){
    Device d{{"Синтезатор Poly","Poly synth"},{"Два генератора, унисон, фильтр и модуляция","Two oscillators, unison, filter and modulation"}};
    d.args={
        {{"Форма A","Wave A"},0,7,2,.01f},pitch({"Тон A","Pitch A"}),{{"Центы A","Fine A"},-100,100,0,.1f},amount({"Уровень A","Level A"},80),
        {{"Форма B","Wave B"},0,7,1,.01f},pitch({"Тон B","Pitch B"}),{{"Центы B","Fine B"},-100,100,6,.1f},amount({"Уровень B","Level B"},52),
        amount({"Саб","Sub"},10),amount({"Шум","Noise"},0),amount({"Фаза B → A","Phase B → A"},0),
        integer({"Унисон","Unison"},1,1,synth::maxUnison),{{"Расстройка","Detune"},0,75,12,.1f},amount({"Развод","Spread"},60),
        integer({"Голоса","Mode"},0,0,2),duration({"Глайд","Glide"},86),
        {{"Частота","Cutoff"},25,20000,3200,1,Unit::Hz,true},{{"Резонанс","Resonance"},.35f,12,.85f,.01f,Unit::Q,true},
        integer({"Фильтр","Filter"},0,0,4),{{"Огибающая","Envelope"},-72,72,16,.1f,Unit::Semitone},
        amount({"Клавиша","Key track"},30,-100,100),{{"Драйв","Drive"},0,24,0,.1f,Unit::dB},
        duration({"Атака","Attack"},6),duration({"Спад","Decay"},380),amount({"Удержание","Sustain"},62),duration({"Отпускание","Release"},470),
        duration({"Атака Ф","Filter A"},2),duration({"Спад Ф","Filter D"},840),amount({"Удержание Ф","Filter S"},15),duration({"Отпускание Ф","Filter R"},510),
        integer({"Волна LFO","LFO shape"},0,0,4),{{"Скорость","Rate"},.02f,40,4.7f,.01f,Unit::Hz,true},
        integer({"Синхронизация","Sync"},0,0,int(std::size(synth::beats))-1),
        {{"Вибрато","Vibrato"},0,12,0,.01f,Unit::Semitone},{{"Фильтр LFO","LFO to filter"},-60,60,0,.1f,Unit::Semitone},
        amount({"Тремоло","Tremolo"},0),integer({"Pitch bend","Pitch bend"},2,1,48),
        amount({"Велосити","Velocity"},74),{{"Выход","Output"},-48,6,-13,.1f,Unit::dB},integer({"Полифония","Polyphony"},16,1,synth::maxVoices),
        {{"Давление","Pressure"},-48,48,10,.1f,Unit::Semitone},{{"Колесо","Mod wheel"},0,12,.35f,.01f,Unit::Semitone},
        amount({"Движение A","Wave motion"},0,-100,100),amount({"Панорама","Pan"},0,-100,100)
    };
    return d;
}
Device arpDefinition(){
    Device d{{"Арпеджиатор","Arpeggiator"},{"Аккорды и ритмическая обработка MIDI в реальном времени","Live chord and rhythmic MIDI processing"}};
    d.args={integer({"Режим","Style"},0,0,8),integer({"Шаг","Rate"},11,3,13),amount({"Длина","Gate"},72,2,100),
        integer({"Октавы","Octaves"},1,1,4),amount({"Свинг","Swing"},0,0,80),pitch({"Перенос","Transpose"}),
        integer({"Аккорд","Chord"},0,0,11),amount({"Велосити","Velocity"},100,5,160),amount({"Акцент","Accent"},12,0,80),
        amount({"Вероятность","Probability"},100),integer({"Повторы","Repeats"},1,1,8),
        integer({"Удержание","Latch"},0,0,1),integer({"Перезапуск","Restart"},0,0,1),integer({"Сдвиг","Offset"},0,0,31)};
    return d;
}
namespace synth {
const char* waveform(int n){
    constexpr Text waves[]={{"Синус","Sine"},{"Треугольник","Triangle"},{"Пила","Saw"},{"Меандр","Square"},
                             {"Импульс","Pulse"},{"Орган","Organ"},{"Язычок","Reed"},{"Стекло","Glass"}};
    return waves[clamp(n,0,7)].get();
}
const vector<Text>& patches(){
    static const vector<Text> names={{"Исходный","Initial"},{"Саб-бас","Sub bass"},{"Плотный бас","Solid bass"},
        {"Бас с акцентом","Plucked bass"},{"Моно-лид","Mono lead"},{"Широкая пила","Wide saw"},{"Стеклянный лид","Glass lead"},
        {"Импульс","Pulse"},{"Мягкие клавиши","Soft keys"},{"Электропиано","Electric keys"},{"Глубокий орган","Deep organ"},
        {"Струны","Strings"},{"Длинный пэд","Slow pad"},{"Воздух","Air pad"},{"Пульсация","Pulses"},
        {"Колокол","Bell"},{"Щипок","Pluck"},{"Молоточки","Mallets"},{"Шум прибоя","Surf noise"},{"Чистый синус","Pure sine"}};
    return names;
}
void load(Slot& s,int index){
    if(s.type!=Fx::Poly)return;
    s.reset();
    auto& p=s.p;
    auto waves=[&](float a,float b,float balance,int pitch){p[ShapeA]=a;p[ShapeB]=b;p[LevelB]=balance;p[PitchB]=float(pitch);};
    auto env=[&](float a,float d,float level,float r){p[Attack]=a;p[Decay]=d;p[Sustain]=level;p[Release]=r;};
    auto filter=[&](float freq,float res,float depth,float decay){p[Cutoff]=freq;p[Resonance]=res;p[Depth]=depth;p[EnvDecay]=decay;};
    auto wide=[&](int voices,float amount){p[Unison]=float(voices);p[Detune]=amount;p[Spread]=88;p[Level]=-17;};
    switch(index){
    case 1:waves(0,1,22,12);p[Sub]=50;p[Mode]=2;p[Glide]=72;env(12,245,80,150);filter(180,.71,16,280);p[Drive]=3;break;
    case 2:waves(2,3,51,0);p[Sub]=70;p[Mode]=1;p[Drive]=7;env(2,330,68,125);filter(370,1.1,19,250);break;
    case 3:waves(3.35,2,24,12);p[Sub]=50;p[Mode]=2;p[Glide]=30;env(2,314,22,113);filter(120,1.4,48,170);break;
    case 4:waves(2,4,50,12);p[Mode]=2;p[Glide]=125;p[Drive]=3;env(4,412,62,185);filter(2830,1.3,17,500);p[Vibrato]=.06;break;
    case 5:waves(2,2,54,-12);wide(5,16);env(8,840,77,320);filter(4700,.8,18,400);p[Level]=-19;break;
    case 6:waves(7,0,28,12);p[PM]=11;env(12,850,41,990);filter(5200,1.1,12,800);wide(2,7);break;
    case 7:waves(4,1,31,0);p[Motion]=7;p[Sync]=6;env(3,270,24,220);filter(940,.86,23,390);break;
    case 8:waves(.75,5,35,0);env(11,1100,21,435);filter(1500,.71,25,640);wide(2,4);break;
    case 9:waves(.15,0,14,24);p[PM]=18;p[Sub]=0;env(3,1020,10,360);filter(1300,.9,28,360);break;
    case 10:waves(5,0,42,-12);p[Sub]=0;env(15,100,96,175);filter(5300,.72,0,650);p[Tremolo]=17;break;
    case 11:waves(1.95,6,26,12);p[Noise]=2;env(325,1100,80,1180);filter(1650,.76,9,800);wide(4,11);p[Vibrato]=.08;break;
    case 12:waves(1.25,2.7,44,0);env(1410,1500,70,2600);filter(920,.92,25,1800);p[EnvAttack]=1650;wide(4,13);p[Sweep]=8;p[Rate]=.19;break;
    case 13:waves(7,1,34,12);env(848,1500,60,2200);filter(2840,1.1,5,1500);p[Noise]=9;p[Rate]=.18;p[Motion]=-12;wide(3,9);break;
    case 14:waves(6,1,33,-12);env(28,1140,72,470);filter(710,1.45,14,530);wide(2,18);p[Lfo]=1;p[Sync]=9;p[Sweep]=15;p[Tremolo]=46;break;
    case 15:waves(7,0,21,19);env(2,2000,0,1500);filter(3900,.78,15,300);p[PM]=14;p[Sub]=0;break;
    case 16:waves(2,3,37,0);env(2,414,3,280);filter(360,1.3,45,165);wide(3,10);break;
    case 17:waves(1,0,25,12);env(1,318,0,140);filter(1900,.81,32,97);p[PM]=7;break;
    case 18:waves(0,0,0,0);p[LevelA]=p[Sub]=0;p[Noise]=87;p[Filter]=1;filter(1550,.8,0,560);env(845,1450,61,1700);p[Rate]=.185;p[Sweep]=13;p[Tremolo]=55;break;
    case 19:waves(0,0,0,0);p[Sub]=0;p[Filter]=4;env(6,220,100,44);break;
    default:break;
    }
}
}
}

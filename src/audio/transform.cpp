#include "transform.hpp"
#include <numeric>
namespace ml {
namespace {
struct Scale {Text name;const char* shortName;string_view notes;};
constexpr Scale scales[]={
    {{"Хроматика","Chromatic"},"12","0123456789ab"},
    {{"Мажор","Major"},"maj","024579b"},
    {{"Минор","Minor"},"min","023578a"},
    {{"Гармонический минор","Harmonic minor"},"har","023578b"},
    {{"Мелодический минор","Melodic minor"},"mel","023579b"},
    {{"Дорийский","Dorian"},"dor","023579a"},
    {{"Фригийский","Phrygian"},"phr","013578a"},
    {{"Лидийский","Lydian"},"lyd","024679b"},
    {{"Миксолидийский","Mixolydian"},"mix","024579a"},
    {{"Локрийский","Locrian"},"loc","013568a"},
    {{"Мажорная пентатоника","Major pentatonic"},"pM","02479"},
    {{"Минорная пентатоника","Minor pentatonic"},"pm","0357a"},
    {{"Блюзовый","Blues"},"blu","03567a"},
    {{"Целотонный","Whole-tone"},"wt","02468a"},
    {{"Уменьшённый","Diminished"},"dim","0235689b"},
    {{"Фригийский доминантовый","Phrygian dominant"},"phd","014578a"},
    {{"Хирадзёси","Hirajoshi"},"hir","02378"}
};
static_assert(std::size(scales)==scaleCount);
int pc(int key){return (key%12+12)%12;}
Param plain(Text t,float x,float lo,float hi,float step=1){return {t,lo,hi,x,step,Unit::Plain};}
Param pct(Text t,float x,float lo=0,float hi=100){return {t,lo,hi,x,1,Unit::Percent};}
Param gate(float amount=85){return pct({"Длина","Gate"},amount,3,200);}
Param accent(){return pct({"Акцент","Accent"},12,0,90);}
Param strength(){return pct({"Сила","Amount"},100);}
}
const char* pitchName(int k){
    const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    return names[pc(k)];
}
const char* scaleName(int s){return scales[clamp(s,0,scaleCount-1)].name.get();}
bool Tonality::contains(int key)const{
    return scales[clamp(scale,0,scaleCount-1)].notes.find("0123456789ab"[pc(key-root)])!=string_view::npos;
}
int Tonality::nearest(int key,int direction)const{
    key=clamp(key,0,127);
    for(int k=0;k<12;++k){
        if(direction>=0&&key+k<=127&&contains(key+k))return key+k;
        if(direction<=0&&key-k>=0&&contains(key-k))return key-k;
    }
    return nearest(key,0);
}
int Tonality::transpose(int key,int degrees)const{
    int note=nearest(key);
    int d=degrees>0?1:-1;
    for(int i=0;i<std::abs(degrees);++i){
        if(note+d<0||note+d>127)break;
        int next=nearest(note+d,d);
        if((next-note)*d<=0)break;
        note=next;
    }
    return note;
}
string Tonality::name(bool compact)const{
    if(!scale)return compact?"12":scaleName(0);
    return string(pitchName(root))+" "+(compact?scales[clamp(scale,0,scaleCount-1)].shortName:scaleName(scale));
}
const TransformSpec& transformSpec(Transform type){
    static const std::array<TransformSpec,size_t(Transform::Count)> specs={{
        {{"Лад и ступени","Scale and pitch"},{"Подгоните ноты к ладу и сдвиньте их по ступеням.","Fit pitches to the scale and transpose in scale degrees."},
            {{"К ближайшей","Nearest note"},{"Вверх","Round up"},{"Вниз","Round down"}},
            {plain({"Ступени","Degrees"},0,-24,24),plain({"Октавы","Octaves"},0,-5,5)}},
        {{"Аккорды","Chord stack"},{"Добавьте интервалы к каждой исходной ноте. Обращения перемещают отдельные голоса на октаву.","Add intervals above each input note. Inversions move individual voices by an octave."},
            {{"Трезвучие по ладу","Scale triad"},{"Септаккорд по ладу","Scale seventh"},{"Квинта","Fifth"},{"Мажор","Major"},{"Минор","Minor"},{"Суспендированный 2","Sus2"},{"Суспендированный 4","Sus4"},{"Доминантсептаккорд","Dominant 7"},{"Мажорный септаккорд","Major 7"},{"Минорный септаккорд","Minor 7"},{"Уменьшённый","Diminished"},{"Квартами","Fourths"},{"Октава","Octave"}},
            {plain({"Обращение","Inversion"},0,-3,3),plain({"Разброс, доли","Strum, beats"},0,-.45f,.45f,.005f),pct({"Затухание","Decay"},10,0,55)}},
        {{"Арпеджио","Arpeggio"},{"Разложите удерживаемые ноты на шаги. Для пустых интервалов сохраняются паузы.","Step through held notes while preserving rests."},
            {{"Вверх","Up"},{"Вниз","Down"},{"Вверх и вниз","Up and down"},{"Как сыграно","As played"},{"Случайно","Random"}},
            {plain({"Октавы","Octaves"},1,1,4),gate(),accent(),pct({"Свинг","Swing"},0,0,80)},true,true},
        {{"Перебор","Strum"},{"Разведите начала нот аккорда во времени и свяжите громкость с порядком голосов.","Spread chord onsets and adjust velocity across voices."},
            {{"Снизу вверх","Low to high"},{"Сверху вниз","High to low"},{"Чередовать","Alternate"}},
            {plain({"Шаг, доли","Step, beats"},.035f,0,.4f,.005f),plain({"Окно, доли","Window, beats"},.05f,0,.45f,.005f),pct({"Динамика","Velocity"},-12,-90,90)}},
        {{"Повторы","Ratchet"},{"Разбейте каждую ноту на повторы. Измените наклон, чтобы ускорить или замедлить их.","Divide notes into repeats. Change the curve to accelerate or slow down."},
            {},{plain({"Число","Repeats"},3,2,32),gate(80),pct({"Наклон","Curve"},0,-100,100),pct({"Затухание","Decay"},30,-50,95)}},
        {{"Ритм","Euclidean rhythm"},{"Равномерно распределите заданное число ударов в пределах исходных нот.","Distribute a number of pulses across the original notes."},
            {},{plain({"Шаги","Steps"},16,2,64),plain({"Удары","Hits"},5,1,64),plain({"Сдвиг","Rotate"},0,0,63),gate(60),accent()}},
        {{"Динамика","Velocity"},{"Нарисуйте изменение силы удара между первой и последней нотой.","Ramp velocities between the first and last onset."},
            {{"Прямая","Linear"},{"Плавно","Smooth"},{"Экспонента","Exponential"},{"Волна","Pulse"}},
            {plain({"Начало","Start"},65,1,127),plain({"Конец","End"},115,1,127),strength(),plain({"Разброс","Variation"},0,0,64)},false,true},
        {{"Вероятность","Probability"},{"Установите, как часто срабатывают ноты. Интенсивность задаёт смесь с исходными значениями.","Set how often the notes play. Amount blends the result with existing probabilities."},
            {{"Прямая","Linear"},{"Плавно","Smooth"},{"Экспонента","Exponential"},{"Волна","Pulse"}},
            {pct({"Начало","Start"},100),pct({"Конец","End"},55),strength()}},
        {{"Длина","Length"},{"Умножьте длительности или подгоните их к следующей группе нот.","Scale lengths or extend notes towards the next onset."},
            {{"От исходной","Relative"},{"До следующей","To next onset"},{"От сетки","Grid-based"}},
            {pct({"Длина","Length"},80,1,400),plain({"Мин., доли","Min, beats"},.025f,.005f,1,.005f)},true},
        {{"Грув","Groove"},{"Перенесите микросдвиги и акценты другого клипа. Сначала выберите образец с подходящим ритмом.","Transfer timing and velocity from a source clip with a related rhythm."},
            {},{plain({"Доли цикла","Loop beats"},4,1,32),pct({"Время","Timing"},85,0,150),pct({"Акценты","Velocity"},55),pct({"К сетке","Quantize"},100),pct({"Случайно","Random"},0,0,50)},true,true},
        {{"Изгиб времени","Time bend"},{"Растяните или сожмите весь фрагмент и измените его внутренний темп.","Stretch a phrase and bend its timing inside the new boundaries."},
            {},{pct({"Длина","Length"},100,12,400),pct({"Изгиб","Bend"},20,-100,100)}},
        {{"Вариации","Variation"},{"Добавьте воспроизводимые случайные отклонения. Смена зерна даёт другой вариант.","Add repeatable variation. Reroll the seed for a different version."},
            {},{plain({"Сдвиг, доли","Time, beats"},.024f,0,.35f,.001f),plain({"Динамика","Velocity"},8,0,80),pct({"Длина","Length"},5,0,80),plain({"Ступени","Degrees"},0,0,12),pct({"Вероятность","Chance"},0)},false,true}
    }};
    return specs.at(size_t(type));
}
void Recipe::select(Transform t){
    type=t;style=0;amount.fill(0);
    auto& spec=transformSpec(t);
    for(size_t i=0;i<spec.args.size();++i)amount[i]=spec.args[i].initial;
}
void Groove::extract(const vector<Note>& notes,double interval,int beats){
    step=clamp(interval,1./32.,1.);
    cells.assign(clamp(int(std::lround(beats/step)),1,1024),{});
    vector<double> weights(cells.size()),times(cells.size()),gains(cells.size());
    for(const auto& n:notes)if(!n.muted){
        auto tick=std::llround(n.beat/step);
        size_t i=size_t(std::max<int64_t>(0,tick))%cells.size();
        double gain=n.velocity/127.;
        weights[i]+=gain;
        times[i]+=(n.beat-tick*step)*gain;gains[i]+=n.velocity*gain;
    }
    for(size_t i=0;i<cells.size();++i)if(weights[i]>0)
        cells[i]={times[i]/weights[i],int(std::lround(gains[i]/weights[i]))};
}
int Groove::matched()const{
    return int(std::count_if(cells.begin(),cells.end(),[](auto& x){return x.velocity>0;}));
}
vector<Note> transformNotes(vector<Note> notes,const Recipe& recipe,const vector<Note>& source){
    if(notes.empty())return {};
    constexpr int maxNotes=100000;
    auto overflow=[](){throw Error(tr("Слишком много нот. Уменьшите выделение или число повторов.","Too many notes. Select a smaller range or reduce repeats."));};
    if(notes.size()>maxNotes)overflow();
    std::stable_sort(notes.begin(),notes.end(),[](auto& a,auto& b){return a.beat<b.beat;});
    Recipe r=recipe;
    const auto& spec=transformSpec(r.type);
    r.style=clamp(r.style,0,std::max(0,int(spec.styles.size())-1));
    for(size_t i=0;i<spec.args.size();++i)r.amount[i]=spec.args[i].safe(r.amount[i]);
    auto& p=r.amount;
    double step=1./clamp(r.division,1,32);
    double start=notes.front().beat,last=notes.back().beat,end=0;
    for(auto& n:notes)end=std::max(end,n.beat+n.length);
    vector<Note> result;result.reserve(notes.size());
    auto rand=[seed=r.seed](float radius)mutable{
        seed=1664525u*seed+1013904223u;
        return radius*(float(seed>>8)/8388608-1);
    };
    auto velocity=[](double x){return clamp(int(std::lround(x)),1,127);};
    auto add=[&](Note n,bool fresh=false){
        if(result.size()>=maxNotes)overflow();
        if(fresh)n.id=newId();
        n.beat=clamp(n.beat,0.,864000.);n.length=clamp(n.length,.001,864000.);
        n.velocity=clamp(n.velocity,1,127);n.chance=clamp(n.chance,0.f,1.f);n.key=clamp(n.key,0,127);
        result.push_back(n);
    };
    if(r.type==Transform::Arpeggio){
        if((end-start)/step>maxNotes)overflow();
        size_t cursor=0;
        std::array<int,128> active;active.fill(-1);
        std::array<int,128> keys{};
        int counter=0;
        for(int tick=0;start+tick*step<end-.00001;++tick){
            double t=start+tick*step;
            while(cursor<notes.size()&&notes[cursor].beat<=t+.000001){
                active[clamp(notes[cursor].key,0,127)]=int(cursor);++cursor;
            }
            int size=0;
            for(int idx:active)if(idx>=0&&notes[idx].beat+notes[idx].length>t+.000001)keys[size++]=idx;
            if(!size){counter=0;continue;}
            if(r.style==3)std::sort(keys.begin(),keys.begin()+size);
            int k=size*int(p[0]);
            int chosen=counter%k;
            if(r.style==1)chosen=k-1-chosen;
            if(r.style==2&&k>1)chosen=k-1-std::abs(counter%(2*k-2)-(k-1));
            if(r.style==4)chosen=clamp(int((rand(.5f)+.5f)*k),0,k-1);
            Note n=notes[keys[chosen%size]];
            n.key+=12*(chosen/size);
            while(n.key>127)n.key-=12;
            n.beat=t+(tick%2)*p[3]*.005*step;
            n.length=std::min(end-n.beat,step*p[1]*.01);
            if(n.length>0){
                n.velocity=velocity(n.velocity*(tick%clamp(r.division,1,32)?1.:1.+p[2]*.01));
                add(n,true);
            }
            ++counter;
        }
    }else if(r.type==Transform::Strum){
        int index=0;
        for(auto it=notes.begin();it!=notes.end();){
            auto tail=it+1;
            while(tail!=notes.end()&&tail->beat<=it->beat+p[1]+.000001)++tail;
            bool up=r.style==0||(r.style==2&&index%2==0);
            std::stable_sort(it,tail,[&](auto& a,auto& b){return up?a.key<b.key:a.key>b.key;});
            for(auto n=it;n!=tail;++n){
                auto v=*n;double offset=double(n-it)*p[0];
                v.beat+=offset;v.length=std::max(.01,v.length-offset);
                v.velocity=velocity(n->velocity*(1.+p[2]*.01*(n-it)/std::max<ptrdiff_t>(1,tail-it-1)));
                add(v);
            }
            ++index;it=tail;
        }
    }else{
        Groove groove;
        if(r.type==Transform::Groove){
            groove.extract(source,step,int(p[0]));
            if(!groove.matched())throw Error(tr("Выберите клип с нотами или атаками.","Choose a source clip with notes or transients."));
        }
        auto offset=[&](double v,double curve){
            return std::pow(clamp(v,0.,1.),std::exp2(-curve*.015));
        };
        auto nextOnset=notes.begin();
        for(auto& original:notes){
            Note n=original;
            auto factor=last>start?(n.beat-start)/(last-start):0.;
            switch(r.type){
            case Transform::Scale:{
                auto key=r.key.nearest(n.key,r.style==2?-1:r.style);
                n.key=r.key.nearest(r.key.transpose(key,int(p[0]))+int(p[1])*12);
                break;
            }
            case Transform::Chord:{
                // Diatonic stacks use every other degree from the fitted root.
                static const vector<vector<int>> voices={{0,2,4},{0,2,4,6},{0,7},{0,4,7},{0,3,7},{0,2,7},{0,5,7},
                    {0,4,7,10},{0,4,7,11},{0,3,7,10},{0,3,6},{0,5,10},{0,12}};
                auto keys=voices.at(size_t(r.style));
                for(int& k:keys)k=r.style<2?r.key.transpose(n.key,k):n.key+k;
                for(int i=0;i<int(std::abs(p[0]));++i){
                    if(p[0]>0){keys.front()+=12;std::sort(keys.begin(),keys.end());}
                    else {keys.back()-=12;std::sort(keys.begin(),keys.end());}
                }
                std::erase_if(keys,[](int key){return key<0||key>127;});
                keys.erase(std::unique(keys.begin(),keys.end()),keys.end());
                if(keys.empty())keys.push_back(n.key);
                if(p[1]<0)std::reverse(keys.begin(),keys.end());
                for(size_t j=0;j<keys.size();++j){
                    Note v=n;v.key=keys[j];double dt=j*std::abs(p[1]);v.beat+=dt;v.length=std::max(.01,n.length-dt);
                    v.velocity=velocity(n.velocity*std::pow(1-p[2]*.01,double(j)));
                    add(v,j!=0);
                }
                continue;
            }
            case Transform::Repeat:case Transform::Euclidean:{
                bool eu=r.type==Transform::Euclidean;
                int count=int(p[0]),hits=eu?std::min(count,int(p[1])):count;
                bool first=true;
                for(int i=0;i<count;++i){
                    if(eu&&((i+count-int(p[2])%count)*hits)%count>=hits)continue;
                    Note v=n;
                    auto scale=[&](int i){return offset(double(i)/count,eu?0:p[2])*n.length;};
                    auto dt=scale(i);
                    v.beat+=dt;
                    v.length=(scale(i+1)-dt)*(eu?p[3]:p[1])*.01;
                    v.velocity=velocity(n.velocity*(eu?((i%4)?1.:1.+p[4]*.01):1.-p[3]*.01*i/(count-1)));
                    add(v,!first);first=false;
                }
                continue;
            }
            case Transform::Velocity:case Transform::Chance:{
                if(r.style==1)factor=factor*factor*(3-2*factor);
                if(r.style==2)factor*=factor;
                if(r.style==3)factor=1-std::abs(2*factor-1);
                double v=std::lerp(double(p[0]),double(p[1]),factor);
                if(r.type==Transform::Velocity)n.velocity=velocity(std::lerp(double(n.velocity),v,p[2]*.01)+rand(p[3]));
                else n.chance=float(std::lerp(double(n.chance),v*.01,p[2]*.01));
                break;
            }
            case Transform::Length:{
                while(nextOnset!=notes.end()&&nextOnset->beat<=n.beat+.001)++nextOnset;
                double to=nextOnset==notes.end()?end:nextOnset->beat;
                auto length=r.style==2?step:r.style==1?to-n.beat:n.length;
                n.length=std::max(double(p[1]),length*p[0]*.01);
                break;
            }
            case Transform::Groove:{
                auto tick=std::llround(n.beat/step);
                auto cell=groove.cells[size_t(std::max<int64_t>(0,tick))%groove.cells.size()];
                n.beat=std::lerp(n.beat,tick*step,p[3]*.01)+cell.offset*p[1]*.01+rand(p[4])*.01*step;
                if(cell.velocity)n.velocity=velocity(std::lerp(double(n.velocity),double(cell.velocity),p[2]*.01));
                break;
            }
            case Transform::Time:{
                double len=std::max(.0001,end-start);
                auto pos=[&](double t){return start+len*p[0]*.01*offset((t-start)/len,p[1]);};
                n.beat=pos(original.beat);
                n.length=pos(original.beat+original.length)-n.beat;
                break;
            }
            case Transform::Human:{
                n.beat+=rand(p[0]);n.velocity=velocity(n.velocity+rand(p[1]));
                n.length*=1+rand(p[2])*.01;
                if(p[3]>0)n.key=r.key.transpose(n.key,int(std::round(rand(p[3]))));
                n.chance+=rand(p[4])*.01f;break;
            }
            default:break;
            }
            add(n);
        }
    }
    std::stable_sort(result.begin(),result.end(),[](auto& a,auto& b){return a.beat<b.beat;});
    return result;
}
}

#include "studio.hpp"
namespace ml::ui {
void Studio::generatorPanel(R r){
    const vector<string> names{tr("Синус","Sine"),tr("Белый шум","White noise"),tr("Розовый шум","Pink noise"),
        tr("Частотный свип","Frequency sweep"),tr("Импульсы","Impulse train"),tr("Проверка каналов L / R","L/R channel check")};
    R row=r.top(32);
    text(row.left(170),tr("Тип сигнала","Signal"),14,pal.text);
    R sel=row.end(282);
    if(select(sel,names[generatorMode]))options(sel,names,generatorMode,[this](int i){generatorMode=i;});
    auto prop=[&](int i,const Param& p,float& v){
        auto a=row.shift(0,i*43);
        text(a.left(148),p.title.get(),14,pal.text);
        fader(a.sub(153,0,a.w-293,32),v,p,pal.accent,false,false,false);
        field(a.end(116),v,p,false,{},pal.ink,false);
    };
    if(generatorMode==0||generatorMode==5)prop(1,valueParam(tr("Частота","Frequency"),20,20000,440,1,Unit::Hz,true),generatorHz);
    else text(row.shift(0,43),generatorMode==3?"20 Hz   →   20 kHz":generatorMode==4?fmt("%.1f BPM",doc.bpm):tr("Широкополосный шум","Broadband noise"),14,pal.muted);
    prop(2,valueParam(tr("Уровень","Level"),-72,-6,-18,.1f,Unit::dB),generatorDb);
    prop(3,valueParam(tr("Длина","Duration"),.1f,180,10,.1f,Unit::Second,true),generatorLength);
    auto footer=r.foot(37);
    text(footer.left(footer.w-196),tr("Снизьте громкость перед проверкой","Lower the volume before listening"),13,pal.gold);
    if(button(footer.end(179),ic::Plus,tr("Создать","Generate"),Primary))generate();
}
void Studio::generate(bool test){
    job(tr("Создаю сигнал","Generating signal"),[this](const Progress& cb){
        int sr=doc.rate,n=int(frames(generatorLength,sr));
        auto file=availableName(paths.data/"Generated","Signal",".wav");
        Writer out(file,{Format::Float32,sr,false},n);
        auto tone=clamp(generatorHz,20.f,sr*.45f);
        auto gain=toGain(generatorDb);
        double phase=0;
        uint32_t seed=uint32_t(newId());float a=0,b=0,c=0;
        std::array<Frame,4096> block;
        for(int i=0;i<n;i+=int(block.size())){
            auto count=std::min(int(block.size()),n-i);
            for(int j=0;j<count;++j){
                int pos=i+j;
                float age=float(pos)/sr;
                auto freq=generatorMode==3?20*std::pow(std::min(1000.f,sr*.0225f),float(pos)/n):tone;
                float x=float(std::sin(phase));phase+=2*pi*freq/sr;
                if(generatorMode==1||generatorMode==2){
                    seed=seed*1664525u+1013904223u;
                    x=float(seed>>8)/8388608-1;
                    if(generatorMode==2){
                        a=.99765f*a+x*.099046f;b=.963f*b+x*.296516f;c=.57f*c+x*1.052691f;
                        x=clamp((a+b+c+x*.1848f)*.146f,-1.f,1.f);
                    }
                }
                if(generatorMode==4)x=std::fmod(age,doc.beat())<=2./sr?1.f:0;
                else x*=clamp(std::min(pos,n-pos)/(.008f*sr),0.f,1.f);
                x*=gain;
                block[j]=generatorMode==5?(int(age)%2?Frame{0,x}:Frame{x,0}):Frame{x,x};
            }
            out.write({block.data(),size_t(count)});progress(cb,.7f*(i+count)/n);
        }
        out.finish();
        auto src=Source::read(file,paths.cache,[&](float v){progress(cb,.7f+.3f*v);});
        return [this,src]{
            rememberChange(tr("Тестовый сигнал","Test signal"));auto& t=doc.addTrack(utf8(src->file.stem()));
            auto c=Clip::audio(src,edit.cursor);c.scene=0;t.clips.push_back(c);selectClip(c.id);fit();
        };
    });
}
}

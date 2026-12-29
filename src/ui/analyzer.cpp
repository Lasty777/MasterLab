#include "studio.hpp"

namespace ml::ui {
namespace {
constexpr int floorValues[]={60,72,96,120,144};
constexpr const char* windows[]={"Hann","Blackman-Harris","Flat Top","Rectangular"};
}
void Studio::syncScope(){
    if(testing&&!testingInput)return;
    Id id=0,other=0;
    if(spectrumSource&&!doc.bus(spectrumSource))spectrumSource=0;
    if(spectrumOther&&!doc.bus(spectrumOther))spectrumOther=0;
    if(modal==Window::Imaging){
        if(imaging.source&&!doc.bus(imaging.source))imageRoute(0);
        id=imaging.source;
    }else if(tabId==Tab::Devices&&!cuePlay){
        auto* fx=effect();
        auto* track=doc.track(bus().id);
        bool frozen=track&&track->frozen;
        bool device=fx&&fx->type!=Fx::Arp&&fx->type!=Fx::Poly&&!frozen;
        id=device?fx->id:(isMaster()?0:bus().id);
        other=spectrumOther;
    }else if(!cuePlay&&(tabId==Tab::Spectrum||tabId==Tab::Spectrogram)){
        id=spectrumFollow?bus().id:spectrumSource;
        if(id==doc.master.id)id=0;
        if(tabId==Tab::Spectrum)other=spectrumOther;
    }
    if(id==other||(!id&&other==doc.master.id))other=0;
    int n=1024<<prefs.scopeSize;
    if(meters.traceId!=id||meters.otherId!=other||meters.analyzer.size()!=n){
        meters.traceId=id;meters.otherId=other;
        meters.clearTrace();
        meters.frozen=false;
    }
    if(modal==Window::Imaging)meters.frozen=imaging.hold;
    float start=tabId==Tab::Spectrum?spectrumFrom:0,end=tabId==Tab::Spectrum?spectrumTo:1;
    if(meters.viewStart!=start||meters.viewEnd!=end){
        meters.viewStart=start;meters.viewEnd=end;meters.clearTrace(false);
    }
    meters.speed=prefs.scopeSpeed;
    meters.analyzer.configure(doc.rate,n,prefs.scopeWindow);
    transport.inspect(id,other);
}
void Studio::sourcePicker(R r,bool second){
    Id id=second?spectrumOther:spectrumFollow?bus().id:spectrumSource;
    auto* b=doc.bus(id);
    string name=!b||(second&&!id)?tr("Сравнить","Compare"):b==&doc.master?tr("Мастер","Master"):b->name;
    if(!second&&spectrumFollow)name="• "+name;
    if(!select(r,name,second?tr("Наложить спектр другого канала","Overlay another channel"):
            tr("Источник спектра. Дорожки и группы измеряются до фейдера.","Spectrum source. Tracks and groups are pre-fader."),
            second?(id?pal.gold:pal.muted):pal.mint))return;
    Choices choices;
    if(second)choices.emplace_back(tr("Без сравнения","No comparison"),[this]{spectrumOther=0;},ic::X,"",!spectrumOther);
    else choices.emplace_back(tr("Следовать за цепочкой","Follow the rack"),[this]{spectrumFollow=true;},
                              ic::MousePointer2,"",spectrumFollow);
    auto item=[&](Bus& bus,const char* sym,C color){
        Id target=bus.id;
        choices.emplace_back(&bus==&doc.master?tr("Мастер","Master"):bus.name,[this,second,target]{
            if(second)spectrumOther=target;
            else{spectrumFollow=false;spectrumSource=target==doc.master.id?0:target;}
        },sym,"",b==&bus&&(second?bool(id):!spectrumFollow),false,color);
    };
    item(doc.master,ic::SlidersVertical,pal.mint);
    choices.emplace_back();
    for(auto& t:doc.tracks)item(t,ic::AudioLines,colors[t.color%8]);
    for(auto& g:doc.groups)item(g,ic::Folder,pal.gold);
    for(auto& ret:doc.returns)item(ret,ic::CornerDownLeft,pal.accent);
    pop(std::move(choices),r,222);
}
float Studio::spectrumFloor()const{return -float(floorValues[prefs.scopeRange]);}
void Studio::fftSettings(R r){
    Choices choices;
    auto nested=[&](Text title,const char* glyph,vector<string> names,int value,std::function<void(int)> callback){
        auto tag=names.at(value)+"   ›";
        choices.emplace_back(title.get(),[this,names=std::move(names),callback,value]{
            options({mouse.x,mouse.y,175,0},names,value,callback);
        },glyph,tag);
    };
    vector<string> sizes;
    for(int k=0;k<7;++k){auto n=1024<<k;sizes.push_back(fmt("%d   ·   %.2f Hz",n,float(doc.rate)/n));}
    nested({"Размер FFT","FFT size"},ic::ChartArea,std::move(sizes),prefs.scopeSize,[this](int i){prefs.scopeSize=i;});
    nested({"Окно","Window"},ic::ChartSpline,{std::begin(windows),std::end(windows)},prefs.scopeWindow,[this](int i){
        prefs.scopeWindow=i;meters.analyzer.configure(doc.rate,meters.analyzer.size(),i);meters.clearTrace(false);
    });
    nested({"Сглаживание","Averaging"},ic::Gauge,{tr("Мгновенно","Instant"),tr("Быстро","Fast"),tr("Средне","Medium"),tr("Медленно","Slow")},
           prefs.scopeSpeed,[this](int i){prefs.scopeSpeed=i;});
    nested({"Шкала","Range"},ic::Ruler,{"60 dB","72 dB","96 dB","120 dB","144 dB"},prefs.scopeRange,[this](int i){prefs.scopeRange=i;});
    nested({"Наклон","Tilt"},ic::TrendingUp,{"0 dB/oct","1.5 dB/oct","3 dB/oct","4.5 dB/oct","6 dB/oct"},prefs.scopeTilt,[this](int i){prefs.scopeTilt=i;});
    choices.emplace_back();
    choices.emplace_back(tr("До обработки","Pre"),[this]{meters.showPre=!meters.showPre;meters.changed=true;},ic::Circle,"",meters.showPre);
    choices.emplace_back(tr("После обработки","Post"),[this]{meters.showPost=!meters.showPost;},ic::Circle,"",meters.showPost);
    choices.emplace_back(tr("Удержание пиков","Peak hold"),[this]{meters.peakHold=!meters.peakHold;meters.peak.fill(-120);},ic::Activity,"",meters.peakHold);
    if(meters.hasReference)choices.emplace_back(tr("Референс","Reference"),[this]{meters.showRef=!meters.showRef;},ic::GitCompareArrows,"",meters.showRef);
    choices.emplace_back(tr("Корреляция по частотам","Correlation by frequency"),[this]{prefs.scopeStereo=!prefs.scopeStereo;},ic::AudioLines,"",prefs.scopeStereo);
    choices.emplace_back(tr("Совпадения частот","Frequency overlap"),[this]{prefs.scopeOverlap=!prefs.scopeOverlap;},ic::Blend,"",prefs.scopeOverlap);
    choices.emplace_back(tr("Сброс анализа спектра","Reset analyzer"),[this]{
        prefs.scopeSize=2;prefs.scopeWindow=0;prefs.scopeSpeed=1;prefs.scopeRange=2;prefs.scopeTilt=0;
        prefs.scopeStereo=prefs.scopeOverlap=true;
        meters.fftMode=0;meters.showPre=meters.showPost=meters.showRef=true;meters.frozen=meters.peakHold=false;
        spectrumFrom=0;spectrumTo=1;spectrumOther=spectrumSource=0;spectrumFollow=false;meters.clearTrace();
    },ic::RotateCcw);
    pop(std::move(choices),r,320);
}
void Studio::spectrumBar(R top){
    float x=top.x;
    auto take=[&](float w){R r{x,top.y,w,top.h};x+=w+5;return r;};
    bool plot=tabId==Tab::Spectrum;
    float w=clamp(top.w*.191f,88.f,180.f);
    sourcePicker(take(w),false);
    if(plot)sourcePicker(take(w),true);
    const vector<string> names{"Stereo","Mid","Side",tr("Левый","Left"),tr("Правый","Right")};
    R mode=take(top.w<600?76:94);
    if(select(mode,names[meters.fftMode]))options(mode,names,meters.fftMode,[this](int i){
        meters.fftMode=i;meters.clearTrace(false);
        meters.resetImage();
    });
    auto fft=take(top.w<610?35:top.w<740?91:123);
    if(button(fft,ic::Settings2,fft.w<90?"":fft.w<95?fmt("%d",meters.analyzer.size()):fmt("FFT %d",meters.analyzer.size()),
              Fill,tr("Разрешение, сглаживание, шкала и каналы","Resolution, averaging, scale and channels"),12.6f))
        fftSettings(fft);
    auto hold=top.end(31),clear=hold.shift(-35);
    if(plot){
        auto flag=[&](const char* title,bool& on,C c,float w){
            if(x+w>clear.x-6)return;
            R b=take(w);
            if(button(b,nullptr,title,on?Active:Fill,{},12.5f,on?c:pal.faint)){
                on=!on;meters.changed=true;
                if(&on==&meters.peakHold)meters.peak.fill(-120);
            }
        };
        flag(tr("До","Pre"),meters.showPre,pal.accent,50);
        flag(tr("После","Post"),meters.showPost,pal.mint,64);
        flag(tr("Пики","Peaks"),meters.peakHold,pal.blue,62);
        if(meters.hasReference)flag("REF",meters.showRef,pal.gold,47);
    }else timeControls(take(clear.x-x-8));
    if(icon(hold,meters.frozen?ic::Play:ic::Pause,meters.frozen?tr("Запустить","Resume"):tr("Приостановить спектр","Freeze spectrum"),meters.frozen))
        meters.frozen=!meters.frozen;
    if(icon(clear,ic::RotateCcw,tr("Сбросить спектр и масштаб","Reset spectrum and zoom"))){
        spectrumFrom=0;spectrumTo=1;heat.first=0;heat.last=1;heat.pin=-1;meters.clearTrace();
    }
}
void Studio::correlationPlot(R r){
    box(r,pal.graph,4);
    R g{r.x+39,r.y+4,r.w-66,r.h-8};
    for(float f:{50,100,200,500,1000,2000,5000,10000}){
        float x=g.x+spectrumCoord(HistoryMeter::x(f))*g.w;
        if(x<g.x||x>g.right())continue;
        line(x,g.y,x,g.bottom(),pal.line);
    }
    line(g.x,g.cy(),g.right(),g.cy(),pal.border);
    text(r.left(31).top(r.h*.5f),"+1",10.8f,pal.mint,Mono,Right);
    text(r.left(31).foot(r.h*.5f),"−1",10.8f,pal.red,Mono,Right);
    glyph(r.end(24),ic::AudioLines,pal.muted,13);
    int count=clamp(int(g.w/5),48,270);
    float step=g.w/count;
    for(int i=0;i<count&&meters.traceData;++i){
        float v=spectrumPosition(float(i)/count);
        float half=std::max(.5f/count,.006f);
        auto band=meters.analyzer.stereo(HistoryMeter::freq(v-half),HistoryMeter::freq(v+half));
        if(band.level<-96)continue;
        float h=band.correlation*g.h*.5f;
        C c=band.correlation<-.1f?pal.red:band.correlation<.35f?pal.gold:pal.mint;
        int opacity=clamp(int((band.level+96)*3.2f)+45,54,232);
        box({g.x+i*step,g.cy()-std::max(0.f,h),std::max(1.f,step-1),std::max(1.f,std::abs(h))},alpha(c,opacity),.8f);
    }
    if(hot(g)){
        auto v=spectrumPosition(g.nx(mouse.x));float f=HistoryMeter::freq(v);
        auto band=meters.analyzer.stereo(f*.944f,f*1.059f);
        line(mouse.x,g.y,mouse.x,g.bottom(),pal.ink);
        hint(g,fmt(tr("%.0f Гц   ·   Корреляция %+.2f   ·   Энергия Side %.0f%%","%.0f Hz   ·   Correlation %+.2f   ·   Side energy %.0f%%"),
                    f,band.correlation,100*band.sideShare));
    }
}
float Studio::spectrumPosition(float local)const{
    return std::lerp(meters.viewStart,meters.viewEnd,local);
}
float Studio::spectrumCoord(float global)const{
    return (global-meters.viewStart)/(meters.viewEnd-meters.viewStart);
}
void Studio::auditionBand(R g,float x,bool zoom){
    const Id listen=83211,pan=83212;
    if(hot(g)){
        status=zoom?tr("Колесо — масштаб   ·   Перетащите для сдвига   ·   Alt + удержание — слушать полосу на мастере",
                       "Scroll to zoom   ·   Drag to pan   ·   Hold Alt and click to audition a band on the monitor"):
                    tr("Alt + удержание — слушать полосу на мастере   ·   Колесо — ширина",
                       "Hold Alt and click to audition a monitor band   ·   Scroll for bandwidth");
        if(alt&&hit(g)&&!drag.key)startDrag(listen,0);
        if(zoom&&!alt&&!drag.key){
            float span=spectrumTo-spectrumFrom;
            if(wheel){
                float next=clamp(span*std::exp(-.235f*wheel),.04f,1.f);
                spectrumFrom=clamp(spectrumFrom+x*(span-next),0.f,1.f-next);
                spectrumTo=spectrumFrom+next;
                wheel=0;
            }
            if(dbl){spectrumFrom=0;spectrumTo=1;}
            else if(span<1&&hit(g))startDrag(pan,spectrumFrom);
            if(span<1)pointer(ImGuiMouseCursor_ResizeEW);
        }
    }
    if(active(pan)&&down){
        float span=spectrumTo-spectrumFrom;
        spectrumFrom=clamp(drag.value-(mouse.x-drag.from.x)*span/g.w,0.f,1.f-span);
        spectrumTo=spectrumFrom+span;
        pointer(ImGuiMouseCursor_ResizeEW);
    }
    if(!active(listen)||!live||!down||!alt)return;
    if(wheel){auditionQ=clamp(auditionQ*std::exp(.15f*wheel),.4f,14.f);wheel=0;}
    auditionHz=clamp(HistoryMeter::freq(spectrumPosition(x)),20.f,std::min(20000.f,doc.rate*.465f));
    float half=std::asinh(.5f/auditionQ)/std::log(1000.f)/(meters.viewEnd-meters.viewStart);
    float mid=g.x+g.w*x,w=g.w*half;
    horizontal({mid-w,g.y,w,g.h},alpha(pal.gold,0),alpha(pal.gold,72));
    horizontal({mid,g.y,w,g.h},alpha(pal.gold,72),alpha(pal.gold,0));
    line(mid,g.y,mid,g.bottom(),pal.gold,1.8f);
    status=fmt(tr("Прослушивание мастера   ·   %.1f Гц   ·   Q %.2f   ·   Колесо меняет ширину",
                  "Monitor band   ·   %.1f Hz   ·   Q %.2f   ·   Scroll to change bandwidth"),auditionHz,auditionQ);
}
void Studio::spectrumFooter(R r){
    auto peak=meters.analyzer.peak(Analyzer::Post,HistoryMeter::freq(spectrumPosition(0)),HistoryMeter::freq(spectrumPosition(1)));
    auto left=r.left(std::min(385.f,r.w*.51f));
    auto label=tr("Пик","Peak");
    if(meters.traceData&&peak.hz>0){
        int key=int(std::round(peak.midi()));
        auto readout=fmt("%s   %.1f Hz   %.1f dB",label,peak.hz,peak.level);
        if(left.w>290&&key>=0&&key<=127)readout+=fmt("    %s %+.0f ct",noteName(key).c_str(),(peak.midi()-key)*100);
        text(left,readout,12.3f,pal.mint,Mono);
        hint(left,tr("Максимум спектра и ближайшая нота. Это не тональность трека.","Strongest spectral peak and nearest note, independent of track key."));
    }else text(left,tr("Для измерения запустите звук","Play audio to measure"),12.3f,pal.muted);
    auto right=r.end(r.w-left.w-5);
    bool overlap=meters.otherId&&prefs.scopeOverlap;
    if(!meters.analyzer.aligned())text(right,tr("Задержка более 4 с · без выравнивания","Latency over 4 s · unaligned"),12,pal.gold,Strong,Right);
    else if(overlap){
        text(right,tr("Оранжевый · совпадение частот","Orange · frequency overlap"),12.4f,pal.gold,Strong,Right);
        hint(right,tr("Оба сигнала выше −66 дБ, разница до 6 дБ. Это подсказка для сравнения на слух.","Both above −66 dB, difference up to 6 dB. Listen to decide whether there is masking."));
    }else{
        auto& m=meters;
        text(right,fmt("%s     %.2f Hz     %.1f dB/oct",windows[prefs.scopeWindow],float(doc.rate)/m.analyzer.size(),prefs.scopeTilt*1.5f),12,pal.muted,Mono,Right);
    }
}
}

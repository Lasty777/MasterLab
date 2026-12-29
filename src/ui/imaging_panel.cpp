#include "studio.hpp"
namespace ml::ui {
namespace {
constexpr int windows[]={80,200,400,800,1600,3200};
constexpr float rangeHz[]={20,60,120,240,480,950,1900,3800,7600,20000};
}
void Studio::imageRoute(Id source){
    auto& d=imaging;
    d.source=source;
    d.trace={};d.peaks={};d.bands={};d.peak=.001f;d.hold=false;d.offset=-1;d.serial=d.painted=0;
    d.analysis.reset(doc.rate);
}
void Studio::openImaging(){
    imaging.previousFreeze=meters.frozen;
    imageRoute(0);
    if(meters.hasData){
        int n=Spectrum::size-meters.cursor;
        imaging.analysis.push({meters.right.data()+meters.cursor,size_t(n)});
        imaging.analysis.push({meters.right.data(),size_t(meters.cursor)});
        imaging.serial=Spectrum::size;
    }
    show(Window::Imaging);
}
void Studio::imageResult(){
    auto& d=imaging;
    auto& s=d.analysis;
    const auto level=[](float v){return fmt("%.4f",toDb(v));};
    string csv="seconds_from_end,left_rms_dbfs,right_rms_dbfs,left_peak_dbfs,right_peak_dbfs,mid_rms_dbfs,side_rms_dbfs,side_percent,balance,correlation\r\n";
    for(int i=s.saved()-1;i>=0;--i){
        auto& p=s.history(i);
        csv+=fmt("%.3f,",-(i+.5)*.02)+level(p.rmsL())+","+level(p.rmsR())+","+level(p.peakL)+","+level(p.peakR)+","+
            level(p.mid())+","+level(p.side())+","+fmt("%.4f,%.6f,",p.sidePercent(),p.balance())+
            (p.validPair()?fmt("%.6f",p.correlation()):string{})+"\r\n";
    }
    auto folder=document.empty()?prefs.renderPath:document.parent_path();
    choose(Pick::Save,"CSV","csv",folder/path(safeName(doc.title)+" - Stereo.csv"),false,[this,csv=std::move(csv)](Files files){
        saveText(files.front(),csv);
        message(tr("История стерео сохранена","Stereo history saved"));
    });
}
void Studio::imagingPanel(R area){
    auto& d=imaging;
    auto top=area.top(34);
    auto src=top.left(clamp(top.w*.175f,165.f,207.f));
    auto* b=doc.bus(d.source);
    if(select(src,b?b->name:tr("Мастер","Master"),tr("Для дорожек и групп используется сигнал перед фейдером","Tracks and groups are measured pre-fader"),pal.mint)){
        Choices rows;
        rows.emplace_back(tr("Мастер","Master"),[this]{imageRoute(0);},ic::SlidersVertical,"",!b);
        auto bus=[&](auto& b,const char* icon,C color){
            rows.emplace_back(b.name,[this,id=b.id]{imageRoute(id);},icon,"",d.source==b.id,false,color);
        };
        for(auto& t:doc.tracks)bus(t,ic::AudioLines,colors[t.color%8]);
        for(auto& g:doc.groups)bus(g,ic::Folder,pal.gold);
        for(auto& r:doc.returns)bus(r,ic::CornerDownLeft,pal.accent);
        pop(std::move(rows),src,223);
    }
    float x=src.right()+15;
    auto mode=[&](int i,const char* sym,const char* label,float w){
        if(button({x,top.y,w,top.h},sym,label,d.mode==i?Active:Fill))d.mode=i;
        x+=w+5;
    };
    mode(0,ic::Radar,tr("Поле","Field"),91);
    mode(1,ic::ChartScatter,tr("Точки","Dots"),86);
    mode(2,ic::Activity,"X / Y",79);
    auto avg=top.end(330).left(104);
    auto name=[&](int ms){return fmt(tr("%d мс","%d ms"),ms);};
    if(avg.x-x>98)text({x,top.y,avg.x-x-12,top.h},tr("Усреднение","Average"),12.6f,pal.muted,Regular,Right);
    if(select(avg,name(windows[d.averaging]),tr("Время усреднения для поля и показаний внизу","Averaging time for field and meter readings"))){
        vector<string> values;
        for(int ms:windows)values.push_back(name(ms));
        options(avg,values,d.averaging,[this](int v){imaging.averaging=v;imaging.painted=-1;});
    }
    auto freeze=top.end(215).left(122);
    bool focus=live&&!nextFocus&&!menuOpen()&&!ImGui::GetIO().WantTextInput;
    if(button(freeze,d.hold?ic::Play:ic::Pause,d.hold?tr("Обновлять","Resume"):tr("Стоп-кадр","Freeze"),
              d.hold?Active:Fill,tr("Пауза только для приборов · H","Freeze the display only · H"))||
              (focus&&ImGui::IsKeyPressed(ImGuiKey_H,false)))d.hold=!d.hold;
    if(button(top.end(83).left(38),ic::RotateCcw,{},Fill,tr("Очистить историю","Clear history")))imageRoute(d.source);
    if(button(top.end(38),ic::FileSpreadsheet,{},d.analysis.saved()?Fill:Disabled,tr("Сохранить историю в CSV","Export history to CSV")))imageResult();
    const auto stats=d.analysis.window(windows[d.averaging]);
    if(d.serial!=d.painted){
        auto energy=d.analysis.polar(windows[d.averaging]);
        float largest=std::max(1.e-9f,*std::max_element(energy.begin(),energy.end()));
        double elapsed=std::max(0.,double(d.serial-d.painted)/doc.rate);
        float attack=d.painted>0?float(1-std::exp(-elapsed*29)):1.f;
        float fall=float(std::exp(-elapsed*4.4)),drop=float(std::exp(-elapsed*.63));
        for(size_t i=0;i<energy.size();++i){
            float v=std::pow(energy[i]/largest,.33f);
            d.trace[i]=v>d.trace[i]?std::lerp(d.trace[i],v,attack):std::max(v,d.trace[i]*fall);
            d.peaks[i]=std::max(d.trace[i],d.peaks[i]*drop);
        }
        d.peak=std::max({.001f,stats.peakL,stats.peakR,d.peak*float(std::exp(-elapsed*1.6f))});
        float step=float(doc.rate)/meters.analyzer.size();
        for(int i=0;i<int(d.bands.size());++i){
            float lo=std::ceil(rangeHz[i]/step)*step,hi=(std::ceil(rangeHz[i+1]/step)-1)*step;
            auto next=lo<=hi&&meters.traceId==d.source?meters.analyzer.stereo(lo,hi):StereoBand{};
            auto& prev=d.bands[i];
            if(next.level>-110&&prev.level>-110){
                next.correlation=std::lerp(prev.correlation,next.correlation,attack*.47f);
                next.sideShare=std::lerp(prev.sideShare,next.sideShare,attack*.47f);
            }
            prev=next;
        }
        d.painted=d.serial;
    }
    auto main=area.sub(0,47,area.w,area.h-96);
    float width=clamp(main.w*.363f,334.f,433.f);
    auto pane=main.left(width),detail=main.end(main.w-width-13);
    auto values=pane.foot(clamp(pane.h*.24f,112.f,141.f));
    imageField(pane.top(pane.h-values.h-11),stats);
    imageStats(values,stats);
    auto wave=detail.top(std::round(detail.h*.418f));
    auto bands=detail.foot(std::round(detail.h*.279f));
    imageWave(wave);
    imageBands(bands);
    imageHistory({detail.x,wave.bottom()+11,detail.w,bands.y-wave.bottom()-22});
    auto foot=area.foot(34);
    bool running=transport.playing()&&!monitor.audition;
    if(!recording()&&(button(foot.left(125),running?ic::Pause:ic::Play,running?tr("Пауза","Pause"):tr("Слушать","Play"),
        running?Active:Primary,"Space")||(focus&&ImGui::IsKeyPressed(ImGuiKey_Space,false)))){
        if(running)pause();else play();
    }
    if(recording())text(foot.left(124),tr("Идёт запись","Recording"),14,pal.red,Strong);
    text(foot.sub(139,0,123,34),timecode(cursor),15,pal.text,Mono);
    auto hintText=d.hold?tr("Графики зафиксированы. Звук остаётся активным","Graphs frozen. Transport remains independent"):
                  !d.analysis.available()?tr("Включите воспроизведение для измерения","Start playback to measure"):
                  d.source?tr("Сигнал канала до фейдера. Слышен весь микс","Pre-fader meter. Playback follows the mix"):
                  tr("Мастер после эффектов, до регулятора монитора","Master after effects, before monitor gain");
    text(foot.sub(270,0,foot.w-490,34),hintText,12.7f,d.hold?pal.gold:pal.muted);
    if(button(foot.end(206).left(97),ic::Focus,"Auto",d.autoGain?Active:Fill,tr("Подбирать масштаб графиков по пикам","Fit graphs to recent peaks")))
        d.autoGain=!d.autoGain;
    auto fieldGain=foot.end(100);
    if(field(fieldGain,d.gain,valueParam(tr("Масштаб","Scale"),-18,42,0,.5f,Unit::dB),false,{},pal.mint,false))d.autoGain=false;
}
}

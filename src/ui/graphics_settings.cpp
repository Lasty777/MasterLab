#include "studio.hpp"
namespace ml::ui {
void Studio::graphicsSettings(R pane){
    auto info=cadence.latest();
    auto title=pane.top(30);
    text(title,tr("Отрисовка интерфейса","Interface rendering"),15,pal.ink,Strong);
    string name=SDL_GetRendererName(renderer);
    text(title.end(210),name,13.4f,backend.software?pal.gold:pal.mint,Mono,Right);
    auto panel=pane.sub(0,39,pane.w,164);
    box(panel,pal.graph,6);
    auto head=panel.pad(14,8).top(49);
    auto value=[&](int i,const char* label,float v,string unit,C color){
        auto r=head.sub(head.w*i/3,0,head.w/3-6,head.h);
        text(r.top(18),label,12.1f,pal.muted,Strong);
        text(r.foot(29),cadence.count>2?fmt("%.1f ",v)+unit:"—",18,color,Mono);
    };
    float budget=1000.f/std::max(1,cadence.cap);
    value(0,tr("Частота кадров","Refresh rate"),info.fps,"FPS",pal.mint);
    value(1,tr("Медиана","Median"),info.median,"ms",pal.accent);
    value(2,tr("Долгие кадры · 95%","95th percentile"),info.p95,"ms",info.p95>budget?pal.gold:pal.text);
    auto plot=panel.sub(14,69,panel.w-28,panel.h-99);
    float top=std::max({6.f,1.3f*budget,info.p95*1.25f});
    auto y=[&](float v){return plot.bottom()-clamp(v/top,0.f,1.f)*plot.h;};
    auto dx=plot.w/Cadence::history;
    for(int i=1;i<=3;++i)line(plot.x,plot.y+plot.h*i/3,plot.right(),plot.y+plot.h*i/3,pal.line);
    auto threshold=y(budget);
    for(float x=plot.x;x<plot.right()-5;x+=9)line(x,threshold,x+5,threshold,alpha(pal.gold,150));
    for(int i=1;i<=cadence.count;++i){
        auto& current=cadence.values[(cadence.position-i+Cadence::history)%Cadence::history];
        auto tint=current.ms>budget?pal.gold:pal.accent;
        auto at=y(current.ms);
        auto x=plot.right()-i*dx;
        gradient({x,at,dx+.5f,plot.bottom()-at},alpha(tint,146),alpha(tint,18));
        if(i>1){
            auto& prev=cadence.values[(cadence.position-i+1+Cadence::history)%Cadence::history];
            line(x,at,x+dx,y(prev.ms),tint,1.3f);
        }
    }
    auto note=panel.foot(27).pad(14,0);
    text(note.left(note.w-145),cadence.protectedAudio?tr("Снижена нагрузка в пользу звука","Protecting the audio thread"):
        cadence.limited?tr("Частота адаптирована к нагрузке","Frame cap matched to load"):
        tr("Время кадра без ожидания","Frame time excluding idle wait"),12.1f,pal.muted);
    text(note.end(145),fmt(tr("Лимит %d FPS","Cap %d FPS"),cadence.cap),12.3f,pal.gold,Mono,Right);
    hint(panel,tr("Счётчик FPS включает ожидание. Медиана и 95-й процентиль показывают время построения и вывода кадра.",
                  "FPS includes pacing waits. Median and 95th percentile include drawing and presentation time."));
    auto row=pane.sub(0,217,pane.w,32);
    text(row,tr("Движок после перезапуска","Renderer after restart"),13.8f,pal.text);
    if(button(row.end(281).left(126),ic::Monitor,tr("Авто","Auto"),!prefs.software?Active:Fill,
        tr("Сначала использовать доступный графический драйвер","Prefer an available graphics driver")))prefs.software=false;
    if(button(row.end(149),ic::Cpu,tr("Программный","Software"),prefs.software?Active:Fill,
        tr("Рисовать кадры на процессоре","Rasterize frames on the CPU")))prefs.software=true;
    row=row.shift(0,42);
    text(row,tr("Максимум кадров в секунду","Maximum frames per second"),13.8f,pal.text);
    auto limit=row.end(173);
    if(select(limit,fmt("%d FPS",prefs.fps))){
        Choices rows;
        for(int n:{20,24,30,45,50,60,75,90,120,144,165,180,240})
            rows.emplace_back(fmt("%d FPS",n),[this,n]{prefs.fps=n;cadence.graphicsLimit=240;cadence.adjustAt=now()+.5;},nullptr,"",n==prefs.fps);
        pop(std::move(rows),limit);
    }
    row=row.shift(0,42);
    toggle(row,tr("Снижать частоту кадров при перегрузке","Adapt frame rate under load"),prefs.adaptive,
        tr("При нехватке времени кадра или пропусках аудио временно уменьшает FPS",
           "Reduce refresh rate temporarily if rendering is slow or audio buffers underrun"));
    row=row.shift(0,39);
    toggle(row,tr("Экономичный режим до 30 FPS","Low power mode up to 30 FPS"),prefs.eco);
    row=row.shift(0,41);
    text(row,tr("Окно при запуске","Startup window"),13.8f,pal.text);
    const char* names[]={tr("Полный экран","Full screen"),tr("Развернуть","Maximized"),tr("В окне","Windowed")};
    const char* symbols[]={ic::Maximize,ic::Square,ic::Copy};
    for(int i=0;i<3;++i){
        auto b=row.end(394).sub(i==0?0:i==1?150:287,0,i==0?144:i==1?131:107,32);
        if(button(b,symbols[i],names[i],prefs.startupView==i?Active:Fill,
            tr("F11 меняет режим текущего окна","F11 toggles the current window"),12.6f))prefs.startupView=i;
    }
}
}

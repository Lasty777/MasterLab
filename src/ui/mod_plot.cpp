#include "studio.hpp"

namespace ml::ui {
namespace {
constexpr int motionDrag=71011,bendDrag=71012,phaseDrag=71013;
constexpr std::array<float,23> periods{1.f/16,1.f/12,1.f/8,1.f/6,.25f,1.f/3,.375f,.5f,2.f/3,.75f,1,4.f/3,1.5f,2,3,4,6,8,12,16,24,32,64};
constexpr const char* divisions[]={"1/64","1/32 T","1/32","1/16 T","1/16","1/8 T","1/16 ·","1/8","1/4 T","1/8 ·","1/4","1/2 T","1/4 ·","1/2","1/2 ·","1/1","1/1 ·","2/1","3/1","4/1","6/1","8/1","16/1"};
}
void Studio::motionSettings(R r,Modulator& d,C tint){
    box(r,pal.head,7);
    auto inner=r.pad(12,10);
    auto header=inner.top(29);
    auto entryField=[&](int row,int column,float& v,const Param& p){
        auto cell=inner.sub(118*column,38+row*51,109,48);
        text(cell.top(17),p.title.get(),12,pal.muted,Strong);
        return field(cell.foot(27),v,p,true,{},pal.ink);
    };
    if(d.wave==ModWave::Follower){
        vector<string> names={tr("Пики · стерео","Stereo peaks"),tr("Мощность · RMS","Stereo RMS"),"Mid","Side",tr("Левый","Left"),tr("Правый","Right")};
        auto list=header.left(136);
        if(select(list,names[d.detector],tr("Тип детектора","Detector mode"),tint))
            options(list,names,d.detector,[this](int i){
                if(auto* d=motionSource()){rememberChange(tr("Детектор","Detector"));d->detector=i;}
            },165);
        field(header.end(83),d.gain,valueParam(tr("Усиление входа","Input gain"),-36,48,0,.1f,Unit::dB),true,tr("Усиление детектора","Detector gain"),tint);
        entryField(0,0,d.attack,valueParam(tr("Атака","Attack"),0,2000,8,.1f,Unit::Ms));
        entryField(0,1,d.release,valueParam(tr("Спад","Release"),0,5000,190,.1f,Unit::Ms));
        entryField(1,0,d.floor,valueParam(tr("Порог","Floor"),-96,d.ceiling-1,-42,.1f,Unit::dB));
        entryField(1,1,d.ceiling,valueParam(tr("Верх","Ceiling"),d.floor+1,12,-6,.1f,Unit::dB));
        entryField(2,0,d.highpass,valueParam(tr("Срез низа","Low cut"),0,std::min(18000.f,d.lowpass-1),0,1,Unit::Hz));
        entryField(2,1,d.lowpass,valueParam(tr("Срез верха","High cut"),std::max(20.f,d.highpass+1),20000,20000,1,Unit::Hz,true));
        return;
    }
    for(int k=0;k<2;++k)if(button(header.sub(57*k,0,53,29),nullptr,k?"Hz":"Sync",d.sync==(k==0)?Active:Fill)){
        if(d.sync!=(k==0)){rememberChange(tr("Режим частоты","Rate mode"));d.sync=k==0;}
    }
    auto rate=header.end(104);
    if(d.sync){
        int pos=-1;
        vector<string> labels;
        for(int i=0;i<int(periods.size());++i){
            labels.emplace_back(divisions[i]);if(std::abs(periods[i]-d.beats)<.00001f)pos=i;
        }
        auto display=pos<0?fmt("%.3g q",d.beats):labels[pos];
        if(select(rate,display,tr("Период. T — триоль, точка — удлинение в полтора раза","Period. T is a triplet, the dot indicates dotted time"),tint))
            options(rate,labels,pos,[this](int i){if(auto* d=motionSource()){
                rememberChange(tr("Период","Period"));d->beats=periods[i];
            }},146);
    }else field(rate,d.frequency,valueParam(tr("Частота","Rate"),.01f,40,1,.01f,Unit::Hz,true),true,{},tint);
    auto knobArea=inner.sub(0,37,inner.w,91);
    knob(knobArea.left(74),d.phase,valueParam(tr("Фаза","Phase"),0,360,0,1),tint,true,fmt("%.0f°",d.phase));
    knob(knobArea.sub(76,0,75,91),d.skew,valueParam(tr("Скос","Skew"),-98,98,0,1,Unit::Percent),tint);
    knob(knobArea.end(74),d.smooth,valueParam(tr("Плавность","Smooth"),0,2000,4,.1f,Unit::Ms),tint);
    auto row=inner.foot(48);
    auto first=row.left(109),second=row.end(109);
    text(first.top(17),tr("Перезапуск","Retrigger"),12,pal.muted,Strong);
    text(second.top(17),tr("Ступени","Steps"),12,pal.muted,Strong);
    auto cycle=first.foot(27);
    if(select(cycle,d.restart>0?fmt(tr("%.3g четв.","%.3g beats"),d.restart):tr("Выкл","Off"),
              tr("Вернуться к начальной фазе через заданное число четвертей","Return to the starting phase after a number of quarters"))){
        static constexpr float choices[]={0,.25f,.5f,1,2,3,4,6,8,12,16,24,32,64,128,256};
        vector<string> list;int pos=-1;
        for(float c:choices){
            if(d.restart==c)pos=int(list.size());
            list.push_back(c?fmt(tr("%.3g четв.","%.3g beats"),c):string(tr("Выкл","Off")));
        }
        options(cycle,list,pos,[this](int i){if(auto* d=motionSource()){
            rememberChange(tr("Перезапуск","Retrigger"));d->restart=choices[i];
        }},147);
    }
    field(second.foot(27),d.steps,valueParam(tr("Ступени","Steps"),0,64,0,1),true,
        tr("Число уровней сигнала. 0 и 1 — без округления.","Number of signal levels. 0 and 1 disable stepping."));
}
void Studio::motionGraph(R r,Modulator& d,C tint){
    bool follower=d.wave==ModWave::Follower,custom=d.wave==ModWave::Shape;
    auto header=r.pad(10,8).top(27);
    box(r,pal.graph,7);outline(r,pal.line,7);
    if(follower){
        auto* trk=d.source?doc.track(d.source):nullptr;
        auto name=!d.source?tr("Вход канала","Channel input"):trk?trk->name:tr("Нет дорожки","Missing track");
        auto chooser=header.left(217);
        if(select(chooser,name,tr("Вход до эффектов. Отключённые дорожки также могут управлять модуляцией.",
                                  "Pre-rack input. A muted track can still drive the envelope."),d.source&&!trk?pal.red:tint)){
            Choices rows;
            auto add=[&](Id source,string title){
                rows.emplace_back(title,[this,source]{if(auto* d=motionSource()){
                    rememberChange(tr("Управляющий вход","Detector input"));d->source=source;meters.motion.erase(d->id);
                }},ic::AudioLines,"",source==d.source);
            };
            add(0,tr("Вход канала","Channel input"));
            for(auto& t:doc.tracks)if(t.id!=bus().id)add(t.id,t.name);
            pop(std::move(rows),chooser);
        }
        text(header.sub(227,0,78,27),tr("Плавность","Smooth"),12,pal.muted,Strong,Right);
        field(header.sub(313,0,79,27),d.smooth,valueParam(tr("Плавность","Smooth"),0,2000,4,.1f,Unit::Ms),true,{},pal.text);
    }else if(custom){
        if(button(header.left(86),ic::Magnet,tr("Сетка","Snap"),modEdit.snap?Active:Fill,{},12))modEdit.snap=!modEdit.snap;
        auto grid=header.sub(92,0,77,27);
        if(select(grid,fmt("1/%d",modEdit.divisions))){
            vector<string> names;int i=-1;
            static constexpr int gridSteps[]={4,6,8,12,16,24,32,48,64};
            for(auto n:gridSteps){if(n==modEdit.divisions)i=int(names.size());names.push_back("1/"+std::to_string(n));}
            options(grid,names,i,[this](int i){modEdit.divisions=gridSteps[i];});
        }
        auto shapes=header.sub(177,0,112,27);
        if(button(shapes,ic::ChartSpline,tr("Контур","Shape"),Fill,{},12)){
            Choices list;
            for(int i=0;i<7;++i)list.emplace_back(modName(ModWave(i)),[this,i]{
                auto* d=motionSource();if(!d)return;
                rememberChange(tr("Контур","Shape"));
                Modulator pattern;pattern.wave=ModWave(i);pattern.seed=d->seed;
                int n=i==0?32:i==5||i==6?16:2;
                d->curve.points.clear();
                for(int j=0;j<=n;++j){
                    double x=double(j)/n;
                    double pos=i==5||i==6?x*8:std::min(.999999,x);
                    d->curve.points.push_back({x,pattern.sample(pos),0.f,i==2||i==5});
                }
            },ic::Waves);
            pop(std::move(list),shapes,208);
        }
        if(icon(header.sub(296,0,30,27),ic::FlipHorizontal,tr("Обратить по времени","Reverse in time"),false,pal.muted,15)){
            rememberChange(tr("Обратить кривую","Reverse curve"));
            auto src=d.curve.points;
            auto& out=d.curve.points.edit();
            for(size_t i=0;i<src.size();++i){
                auto j=src.size()-1-i;
                out[i]={1.-src[j].t,src[j].value,j?-src[j-1].bend:0.f,j&&src[j-1].hold};
            }
        }
        if(icon(header.sub(332,0,30,27),ic::FlipVertical,tr("Развернуть уровни","Invert levels"),false,pal.muted,15)){
            rememberChange(tr("Развернуть уровни","Invert levels"));for(auto& pt:d.curve.points.edit())pt.value=1.f-pt.value;
        }
    }else{
        if(button(header.left(165),ic::Pencil,tr("В свою кривую","Edit as shaper"),Fill,{},12)){
            rememberChange(tr("Преобразование в кривую","Convert to shaper"));
            bool random=d.wave==ModWave::Hold||d.wave==ModWave::Drift;
            auto source=d;source.skew=0;
            d.curve.points.clear();
            int n=random?32:d.wave==ModWave::Pulse||d.wave==ModWave::Triangle?2:48;
            for(int i=0;i<=n;++i){
                double x=double(i)/n;
                d.curve.points.push_back({x,source.sample(random?x*8:std::min(.999999,x)),0.f,
                    source.wave==ModWave::Hold||source.wave==ModWave::Pulse});
            }
            if(random){d.beats=std::min(d.beats*8,128.f);d.frequency=std::max(.01f,d.frequency/8);d.phase/=8;}
            d.wave=ModWave::Shape;return;
        }
        if((d.wave==ModWave::Hold||d.wave==ModWave::Drift)&&icon(header.sub(170,0,32,27),ic::Dices,tr("Новый случайный рисунок","New random pattern"))){
            rememberChange(tr("Случайный рисунок","Random seed"));d.seed=uint32_t(newId());
        }
        text(header.sub(205,0,177,27),fmt("%.3g Hz   ·   %.3g s",d.speed(doc.tempoAt(transport.playing()?transport.position():edit.cursor)),1./d.speed(doc.tempoAt(transport.playing()?transport.position():edit.cursor))),12,pal.muted,Mono,Center);
    }
    auto iter=meters.motion.find(d.id);
    bool metered=iter!=meters.motion.end()&&d.enabled;
    double current=transport.playing()?transport.position():edit.cursor;
    double cycle=d.clock(current,doc);
    float val=metered?iter->second.value:follower?0:d.sample(cycle);
    text(header.end(69),fmt("%.1f%%",val*100),13,d.enabled?tint:pal.faint,Mono,Right);
    R plot=r.sub(43,50,r.w-61,r.h-76);
    auto x=[&](double v){return plot.x+plot.w*float(v);};
    auto y=[&](float v){return plot.bottom()-v*plot.h;};
    int steps=custom?modEdit.divisions:16;
    for(int i=0;i<=steps;++i)line(x(double(i)/steps),plot.y,x(double(i)/steps),plot.bottom(),i%(std::max(1,steps/4))?alpha(pal.line,123):pal.border);
    for(int i=0;i<=4;++i){
        float v=i*.25f;
        line(plot.x,y(v),plot.right(),y(v),i%2?pal.line:pal.border);
        if(i%2==0)text({r.x+1,y(v)-9,34,18},fmt("%d",25*i),11,pal.muted,Mono,Right);
    }
    const int cycles=d.wave==ModWave::Hold||d.wave==ModWave::Drift?8:custom?1:2;
    double origin=custom||follower?0:std::floor(cycle/cycles)*cycles;
    if(!custom&&!follower)origin=std::floor((cycle-d.phase/360.)/cycles)*cycles+d.phase/360.;
    float head=custom?float(cycle-std::floor(cycle)):float((cycle-origin)/cycles);
    if(head<0)head+=1;
    if(custom&&d.skew!=0){
        float pivot=.5f+.005f*d.skew;
        head=head<pivot?.5f*head/pivot:1.f-.5f*(1.f-head)/(1.f-pivot);
    }
    for(int i=0;i<5;++i){
        float v=.25f*i;
        string s=follower?(i==4?tr("сейчас","now"):fmt("−%.1f s",3.2f*(1-v))):
            custom?fmt("%.0f%%",v*100):d.sync?fmt("%.3g q",v*cycles*d.beats):fmt("%.3g s",v*cycles/d.frequency);
        text({x(v)-(i==0?0:i==4?76:38),plot.bottom()+5,76,15},s,11,pal.muted,Mono,i==0?Left:i==4?Right:Center);
    }
    auto amplitude=[&](float pct){
        if(custom)return d.curve.rawAt(pct);
        if(!follower)return d.sample(origin+cycles*pct);
        if(!metered)return 0.f;
        auto& m=iter->second;
        float t=pct*255;int i=int(t);
        return std::lerp(m.trace[(m.next+i)%256],m.trace[(m.next+std::min(i+1,255))%256],t-i);
    };
    auto drawColor=d.enabled?tint:pal.faint;
    int resolution=std::max(2,int(plot.w));
    float prev=y(amplitude(0));
    for(int j=1;j<=resolution;++j){
        float fy=y(amplitude(float(j)/resolution)),px=x(double(j)/resolution);
        line(px,fy,px,plot.bottom(),alpha(drawColor,33));
        line(x(double(j-1)/resolution),prev,px,fy,drawColor,1.8f);prev=fy;
    }
    if(follower&&metered)head=1;
    if(!follower||metered){
        float px=x(head),py=y(amplitude(head));
        line(px,plot.y-3,px,plot.bottom()+2,alpha(pal.ink,141),1.2f);
        circ(px,py,8,alpha(drawColor,54));circ(px,py,4.2f,pal.ink);
    }
    if(follower&&!metered){
        auto label=R{plot.cx()-178,plot.cy()-16,356,32};
        box(label,alpha(pal.head,245),6);
        text(label,tr("Нажмите пробел, чтобы увидеть огибающую","Press Space to see the envelope"),13,pal.text,Strong,Center);
    }
    if(follower)return;
    auto area=plot.inset(-6);
    if(!custom){
        if(hot(area)){pointer(ImGuiMouseCursor_ResizeEW);if(pressed)startDrag(phaseDrag,d.phase,"Phase");}
        if(active(phaseDrag)&&down){
            float next=std::fmod(drag.value-(mouse.x-drag.from.x)*cycles*360/plot.w,360.f);
            if(next<0)next+=360;
            if(std::abs(next-d.phase)>.001f){
                if(drag.pending)rememberChange(tr("Сдвиг фазы","Shift phase"));
                drag.pending=false;d.phase=next;updateProject();
            }
        }
        return;
    }
    auto& points=d.curve.points;
    int count=int(points.size()),near=-1,segment=-1;
    auto xpos=[&]{
        double t=plot.nx(mouse.x);
        return modEdit.snap&&!shift?std::round(t*steps)/steps:t;
    };
    float nearest=9*9;
    for(int i=0;i<count;++i){
        auto& q=points[i];float px=x(q.t),py=y(q.value);
        if(hot(area)){
            float dist=(px-mouse.x)*(px-mouse.x)+(py-mouse.y)*(py-mouse.y);
            if(dist<nearest){near=i;nearest=dist;}
            if(i+1<count&&mouse.x>=px)segment=i;
        }
    }
    if(!count)return;
    for(int i=0;i<count;++i){
        auto& q=points[i];float px=x(q.t),py=y(q.value);
        float radius=near==i||((active(motionDrag)||active(bendDrag))&&modEdit.point==i)?5.6f:4.2f;
        circ(px,py,radius+1.6f,pal.graph);circ(px,py,radius,i==near?pal.ink:drawColor);
        if(q.hold)box({px-1.6f,py-1.6f,3.2f,3.2f},pal.graph);
    }
    if(hot(area)){
        pointer(near>=0?ImGuiMouseCursor_ResizeAll:alt?ImGuiMouseCursor_ResizeNS:ImGuiMouseCursor_Hand);
        auto position=xpos();float v=1-plot.ny(mouse.y);
        if(near<0&&!down&&!alt){
            line(x(position),plot.y,x(position),plot.bottom(),alpha(pal.ink,124));
            circ(x(position),y(v),3.7f,pal.ink,1.3f);
        }
        if(context(area)){
            int idx=near>=0?near:segment;
            if(idx<0)return;
            Choices list;
            if(idx<count-1){
                bool hold=points[idx].hold;
                list.emplace_back(tr("Удерживать до следующей точки","Hold until next point"),[this,idx,hold]{
                    auto* d=motionSource();if(!d||int(d->curve.points.size())<=idx)return;
                    rememberChange(tr("Удержание","Hold segment"));d->curve.points.edit()[idx].hold=!hold;
                },ic::StepForward,"",hold);
                list.emplace_back(tr("Прямая линия","Straight segment"),[this,idx]{
                    auto* d=motionSource();if(!d||int(d->curve.points.size())<=idx)return;
                    rememberChange(tr("Линейный сегмент","Linear segment"));
                    auto& q=d->curve.points.edit()[idx];q.hold=false;q.bend=0;
                },ic::Minus);
            }
            if(near>0&&near<count-1)list.emplace_back(tr("Удалить точку","Remove point"),[this,near]{
                auto* d=motionSource();if(!d||int(d->curve.points.size())<=near+1)return;
                rememberChange(tr("Удалить точку","Remove point"));
                auto& pts=d->curve.points;pts.erase(pts.begin()+near);
            },ic::Trash2);
            if(!list.empty())popup(std::move(list),mouse,222);
            return;
        }
        if(pressed){
            if(alt&&segment>=0){
                modEdit.point=segment;startDrag(bendDrag,points[segment].bend,"Bend");
            }else{
                int idx=near;
                if(idx<0)for(int i=0;i<count;++i)if(std::abs(position-points[i].t)<.00001){idx=i;break;}
                if(idx<0&&count<256){
                    rememberChange(tr("Точка кривой","Shaper point"));
                    d.curve.set(position,v,.000001);
                    idx=int(std::lower_bound(points.begin(),points.end(),position,[](auto& q,double pos){return q.t<pos;})-points.begin());
                    startDrag(motionDrag,0);
                }else if(idx>=0)startDrag(motionDrag,0,"Node");
                modEdit.point=idx;
            }
        }
    }
    count=int(points.size());
    if((active(motionDrag)||active(bendDrag))&&down&&modEdit.point>=0&&modEdit.point<count){
        int i=modEdit.point;auto next=points[i];
        if(active(bendDrag)){
            if(i+1>=count)return;
            next.bend=clamp(drag.value+(mouse.y-drag.from.y)*(next.value<points[i+1].value?.009f:-.009f),-.985f,.985f);
            next.hold=false;
        }else{
            if(i>0&&i<count-1&&points[i+1].t-points[i-1].t>.00002)
                next.t=clamp(xpos(),points[i-1].t+.00001,points[i+1].t-.00001);
            next.value=1-plot.ny(mouse.y);
        }
        auto& old=points[i];
        if(next.value!=old.value||next.t!=old.t||next.bend!=old.bend||next.hold!=old.hold){
            if(drag.pending)rememberChange(tr("Правка контура","Edit shaper"));
            drag.pending=false;points.edit()[i]=next;updateProject();
        }
    }
}
}

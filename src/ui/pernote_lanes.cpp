#include "studio.hpp"
namespace ml::ui {
void Studio::expressionLane(R r,int axis){
    auto& d=fingersEdit;
    auto& motion=d.item.motion;auto& points=motion.lines[axis];
    const bool pitch=axis==mpe::Pitch;
    const auto tint=pitch?pal.accent:axis==mpe::Slide?pal.mint:pal.gold;
    const auto id=Id(48600+axis);
    constexpr int extent[]={1,2,6,12,24,48};
    float hi=pitch?float(extent[d.zoom]):127.f,lo=pitch?-hi:0;
    bool focused=d.axis==axis;
    auto side=r.left(120).pad(11,7);
    box(r,pal.graph,7);box(r.left(120),blend(pal.head,tint,focused?.095f:.023f),7);
    outline(r,focused?alpha(tint,145):pal.line,7);
    text(side.top(22),mpe::title(axis),14,tint,Strong);
    text(side.sub(0,22,side.w,19),pitch?"Pitch bend":axis==mpe::Slide?"CC 74":"Pressure",11.4f,pal.muted,Mono);
    if(pitch){
        auto steps=side.sub(0,44,side.w,25);
        if(select(steps,fmt("± %d st",extent[d.zoom]),tr("Масштаб высоты на графике","Pitch display range"),tint)){
            vector<string> names;
            for(int n:extent)names.push_back(fmt("± %d st",n));
            options(steps,names,d.zoom,[this](int n){fingersEdit.zoom=n;});
        }
    }else{
        auto count=side.sub(0,44,side.w,25);
        text(count,fmt(tr("%d точ.","%d points"),int(points.size())),12,pal.muted,Mono);
    }
    auto tools=side.foot(28);
    if(button(tools.left(65),nullptr,tr("Форма","Shape"),Subtle,tr("Выбрать форму кривой","Choose a curve shape"),12,tint)){
        expressionPoint(axis,0);
        const vector<string> names{tr("Ровно","Flat"),tr("Подъём","Rise"),tr("Спуск","Fall"),
            tr("Волна","Swell"),tr("В конце","Late bend"),tr("Вибрато","Vibrato"),tr("Атака","Attack")};
        options(tools,names,-1,[this](int i){expressionShape(i);},154);
    }
    if(icon(tools.end(28),ic::Eraser,tr("Очистить кривую","Clear curve"),false,points.empty()?pal.faint:pal.muted,14)&&!points.empty()){
        expressionTouch();points.clear();expressionPoint(axis,-1);
    }
    if(hit(side.top(42)))expressionPoint(axis,0);
    R chart=r.sub(160,11,r.w-179,r.h-23);
    auto x=[&](double time){return chart.x+chart.w*float(time);};
    auto y=[&](float v){return chart.bottom()-chart.h*clamp((v-lo)/(hi-lo),0.f,1.f);};
    auto axisLabel=[&](float v,int label){
        text({chart.x-37,y(v)-9,29,18},pitch&&label>0?fmt("+%d",label):std::to_string(label),10.9f,pal.muted,Mono,Right);
    };
    axisLabel(hi,int(hi));axisLabel(lo,int(lo));axisLabel(pitch?0.f:64.f,pitch?0:64);
    bool hover=hot(chart.inset(-6));int target=-1;float radius=9.5f;
    if(hover){
        for(int j=0;j<int(points.size());++j){
            float dx=x(points[j].phase)-mouse.x,dy=y(points[j].value)-mouse.y;
            float distance=std::sqrt(dx*dx+dy*dy);
            if(distance<radius){target=j;radius=distance;}
        }
        pointer(shift?ImGuiMouseCursor_ResizeNS:target>=0?ImGuiMouseCursor_ResizeAll:ImGuiMouseCursor_Hand);
    }
    int grid=d.grid?d.grid:16;
    for(int k=0;k<=grid;++k){
        float xx=x(double(k)/grid);
        line(xx,chart.y,xx,chart.bottom(),alpha(pal.border,(4*k)%grid==0?167:64));
    }
    for(int k=0;k<=4;++k){
        float yy=y(std::lerp(lo,hi,k*.25f));
        line(chart.x,yy,chart.right(),yy,alpha(pal.border,k==2?188:78));
    }
    if(hover&&rightClick){
        if(target>=0){
            expressionTouch();points.erase(points.begin()+target);
            expressionPoint(axis,std::min(target,int(points.size())-1));target=-1;
        }else expressionPoint(axis,-1);
    }
    auto desired=[&]{
        double phase=chart.nx(mouse.x);
        if(!alt&&d.grid)phase=std::round(phase*d.grid)/d.grid;
        float value=std::lerp(hi,lo,chart.ny(mouse.y));
        if(pitch&&!alt&&ctrl)value=std::round(value);
        else if(pitch&&!alt&&std::abs(mouse.y-y(0))<3)value=0;
        else if(!pitch)value=std::round(value);
        return mpe::Point{phase,value,0};
    };
    if(hover&&pressed){
        auto pos=desired();
        bool bend=shift&&target>=0;
        expressionTouch();
        d.painting=d.pencil&&!bend;
        d.bending=bend;
        int idx=target;
        if(idx<0||d.painting)idx=motion.set(axis,pos,1./chart.w);
        if(idx>=0){
            d.last=points[idx].phase;
            expressionPoint(axis,idx);
            startDrag(id,points[idx].bend);
        }else d.comment=tr("Достигнут предел точек","Point limit reached");
    }
    if(live&&active(id)&&d.axis==axis&&d.point>=0&&d.point<int(points.size())){
        if(down&&!pressed){
            auto pos=desired();
            auto& point=points[d.point];
            if(d.painting){
                auto a=std::min(pos.phase,d.last),b=std::max(pos.phase,d.last);
                std::erase_if(points,[&](auto& p){return p.phase>a&&p.phase<b;});
                int idx=motion.set(axis,pos,1./chart.w);
                d.last=pos.phase;expressionPoint(axis,idx);
            }else if(d.bending){
                point.bend=clamp(drag.value+(drag.from.y-mouse.y)*.012f,-.98f,.98f);
                expressionPoint(axis,d.point);
            }else{
                double a=d.point?points[d.point-1].phase+1.e-8:0.;
                double b=d.point+1<int(points.size())?points[d.point+1].phase-1.e-8:1.;
                if(a<=b)point.phase=clamp(pos.phase,a,b);
                point.value=pos.value;
                expressionPoint(axis,d.point);
            }
        }
        if(released&&d.painting){
            mpe::simplify(points,pitch?.006f:.45f);expressionPoint(axis,points.empty()?-1:0);
            d.painting=false;
        }
    }
    const auto& original=current()->notes[d.focus].gesture;
    auto base=y(mpe::centre(axis));
    clip(chart.inset(-6));
    if(original&&original->lines[axis]!=points){
        float old=y(original->at(axis,0));
        for(int i=1;i<=116;++i){
            auto next=y(original->at(axis,i/116.));
            if(i%2)line(x((i-1)/116.),old,x(i/116.),next,alpha(pal.text,80),1.25f);
            old=next;
        }
    }
    if(!points.empty()){
        std::array<V,1025> path{};
        int count=clamp(int(std::round(chart.w)),2,1024);
        for(int i=0;i<=count;++i){
            auto u=double(i)/count;
            auto& p=path[i];p={x(u),y(motion.at(axis,u))};
            if(i==0)continue;
            auto low=alpha(tint,10),high=alpha(tint,54);
            float yy=(path[i-1].y+p.y)*.5f;
            gradient({path[i-1].x,std::min(yy,base),p.x-path[i-1].x,std::abs(yy-base)},
                     yy<base?high:low,yy<base?low:high);
        }
        if(!prefs.eco)dl->AddPolyline(path.data(),count+1,alpha(tint,52),0,5.f);
        dl->AddPolyline(path.data(),count+1,tint,0,2.1f);
    }else{
        line(chart.x,base,chart.right(),base,alpha(tint,143),1.6f);
        text(chart,tr("Щёлкните, чтобы добавить точку","Click to add a point"),12,pal.muted,Regular,Center);
    }
    int stride=1+int(points.size())/150;
    for(int j=0;j<int(points.size());++j){
        auto& p=points[j];float xx=x(p.phase),yy=y(p.value);
        bool activePoint=(j==d.point&&d.axis==axis)||target==j;
        if(activePoint||j%stride==0){
            float rad=activePoint?5.f:points.size()<25?3.9f:2.4f;
            circ(xx,yy,rad+1.6f,pal.graph);circ(xx,yy,rad,activePoint?pal.ink:tint);
            if(activePoint)circ(xx,yy,2.4f,tint);
        }
    }
    if(cuePlay&&d.tail>d.head){
        double at=transport.position();
        if(at>=d.head&&at<=d.tail){
            auto q=(at-d.head)/(d.tail-d.head);
            line(x(q),chart.y-6,x(q),chart.bottom()+6,pal.ink,1.3f);
            circ(x(q),y(motion.at(axis,q)),4.8f,pal.ink);
        }
    }
    if((hover||active(id))&&live){
        auto pos=desired();
        if(active(id)&&d.point>=0&&d.point<int(points.size())&&d.axis==axis)pos=points[d.point];
        else if(target>=0&&target<int(points.size()))pos=points[target];
        float px=x(pos.phase),py=y(pos.value);
        line(px,chart.y,px,chart.bottom(),alpha(tint,100));
        line(chart.x,py,chart.right(),py,alpha(tint,80));
        R badge{clamp(px+10,chart.x,chart.right()-121),py>chart.cy()?py-30:py+6,121,22};
        box(badge,pal.control,4);
        text(badge,pitch?fmt("%4.1f%%  %+.2f st",pos.phase*100,pos.value):fmt("%4.1f%%   %.0f",pos.phase*100,pos.value),11.4f,pal.ink,Mono,Center);
    }
    unclip();
}
}

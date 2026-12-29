#include "model.hpp"

namespace ml {
namespace {
constexpr double edge=1.e-6, rounding=1.e-9;
auto lower(vector<Point>& pts,double time){
    return std::lower_bound(pts.begin(),pts.end(),time,[](const Point& p,double t){return p.t<t;});
}
}
float Lane::rawAt(double time,float fallback)const{
    if(points.empty())return fallback;
    if(time<points.front().t)return points.front().value;
    if(time>=points.back().t)return points.back().value;
    auto b=std::upper_bound(points.begin(),points.end(),time,[](double t,const Point& p){return t<p.t;});
    return (b-1)->to(*b,time);
}
void Lane::set(double time,float value,double tolerance){
    auto& pts=points.edit();
    time=clamp(time,0.,86400.);
    auto it=lower(pts,time);
    if(it!=pts.begin()&&(it==pts.end()||time-it[-1].t<it->t-time)&&time-it[-1].t<=tolerance)--it;
    if(it!=pts.end()&&std::abs(it->t-time)<=tolerance){
        it->t=time;it->value=value;return;
    }
    pts.insert(it,Point{time,value});
}
// Subdivide a rational segment without changing its shape on either side.
size_t Lane::split(double time){
    auto& pts=points.edit();
    auto it=lower(pts,time);
    size_t i=it-pts.begin();
    if(it!=pts.end()&&it->t-time<=rounding)return i;
    if(i&&time-it[-1].t<=rounding)return i-1;
    Point p{time,0};
    if(it!=pts.end()&&i){
        auto& a=it[-1];
        p.value=a.to(*it,time);p.hold=a.hold;
        double u=(time-a.t)/(it->t-a.t),b=a.bend;
        p.bend=float(b*(1-u)/(1-b*u));
        a.bend=float(b*u/(1+b*(1-u)));
    }else if(!pts.empty())p.value=i?pts.back().value:pts.front().value;
    pts.insert(it,p);
    return i;
}
void Lane::keep(double from,double to){
    auto& pts=points.edit();
    if(pts.empty())return;
    if(to<=from){pts.clear();return;}
    size_t a=split(from),b=split(to);
    pts.resize(b+1);pts.erase(pts.begin(),pts.begin()+a);
    for(auto& p:pts)p.t-=from;
    pts.front().t=0;pts.back().t=to-from;
    pts.back().bend=0;pts.back().hold=false;
}
void Lane::trim(double from,double to,bool closeGap){
    auto& pts=points.edit();
    if(pts.empty()||to<=from)return;
    if(!closeGap){
        size_t a=split(from),b=split(to);
        if(b>a){pts.erase(pts.begin()+a+1,pts.begin()+b);pts[a].bend=0;pts[a].hold=false;}
        return;
    }
    size_t first=0;
    if(from>edge){
        size_t left=split(from-edge);
        pts[left].bend=0;pts[left].hold=true;
        first=left+1;
    }
    size_t last=split(to);
    pts.erase(pts.begin()+first,pts.begin()+last);
    for(size_t i=first;i<pts.size();++i)pts[i].t-=to-from;
    pts[first].t=from;
}
void Lane::insert(double where,double length){
    auto& pts=points.edit();
    if(length<=0||pts.empty())return;
    size_t start=split(where);
    float held=pts[start].value;
    for(size_t i=start;i<pts.size();++i)pts[i].t+=length;
    pts.insert(pts.begin()+start,Point{where,held});
}
void Lane::paste(double at,double length,std::span<const Point> data){
    auto& pts=points.edit();
    if(data.empty()||length<0)return;
    vector<Point> body(data.begin(),data.end());
    for(auto& p:body)p.t=at+clamp(p.t,0.,length);
    if(pts.empty()){pts=std::move(body);return;}
    size_t first=0;
    if(at>edge){
        size_t left=split(at-edge);
        pts[left].hold=true;pts[left].bend=0;
        first=left+1;
    }
    size_t last=split(at+length+edge);
    pts.erase(pts.begin()+first,pts.begin()+last);
    body.back().bend=0;body.back().hold=true;
    pts.insert(pts.begin()+first,body.begin(),body.end());
}
void Lane::paint(double start,float a,double end,float b,double step,bool hold){
    auto& pts=points.edit();
    if(end<start){std::swap(start,end);std::swap(a,b);}
    start=clamp(start,0.,86400.);end=clamp(end,start,86400.);
    step=std::max(step,.001);
    int n=int(clamp(std::round((end-start)/step),0.,4096.));
    if(end-start>edge)n=std::max(1,n);
    auto first=lower(pts,start-rounding),last=lower(pts,end+rounding);
    auto where=pts.erase(first,last);
    auto out=pts.insert(where,n+1,Point{});
    for(int i=0;i<=n;++i){
        double u=n?double(i)/n:1.;
        out[i]={std::lerp(start,end,u),std::lerp(a,b,float(u)),0,hold};
    }
}
}

namespace ml {
void Lane::fill(double start,double end,float low,float high,LaneShape shape,int repetitions,uint32_t seed){
    if(end-start<.001)return;
    const int n=clamp(repetitions,1,128);
    const double cycle=(end-start)/n;
    vector<Point> nodes;
    auto write=[&](double t,float amount,bool hold=false){
        auto v=std::lerp(low,high,amount);
        nodes.push_back({t,v,0,hold});
    };
    for(int i=0;i<n;++i){
        double t=i*cycle;
        switch(shape){
            case LaneShape::Rise:case LaneShape::Fall:case LaneShape::Saw:{
                bool up=shape!=LaneShape::Fall;
                write(t,up?0:1);
                if(i+1<n||shape==LaneShape::Saw)write(t+cycle-std::min(cycle*.02,edge),up?1:0,true);
                break;
            }
            case LaneShape::Triangle:write(t,0);write(t+.5*cycle,1);break;
            case LaneShape::Sine:
                for(int j=0;j<32;++j){
                    auto f=[](double u){return (.5-.5*std::cos(u*2*pi));};
                    double x=double(j)/32,a=f(x),b=f(x+1./32),m=f(x+1./64);
                    write(t+cycle*x,float(a));
                    nodes.back().bend=float(1-2*(m-a)/(b-a));
                }
                break;
            case LaneShape::Square:write(t,1,true);write(t+.5*cycle,0,true);break;
            case LaneShape::Steps:case LaneShape::Random:
                for(int j=0;j<8;++j){
                    seed=1664525u*seed+1013904223u;
                    float value=shape==LaneShape::Steps?j/7.f:(seed>>8)/16777215.f;
                    write(t+cycle*j/8.,value,true);
                }
                break;
        }
    }
    write(end-start,shape==LaneShape::Rise||shape==LaneShape::Steps||shape==LaneShape::Square?1.f:0.f);
    if(shape==LaneShape::Random)nodes.back().value=nodes[nodes.size()-2].value;
    paste(start,end-start,nodes);
}
size_t Lane::simplify(float tolerance,double start,double end){
    auto& pts=points.edit();
    if(pts.size()<3||end<=start||tolerance<0)return 0;
    // Keep discontinuities and curved spans intact. Bound worst-case work
    // on very long MIDI controller recordings by splitting deep branches.
    size_t i=lower(pts,start)-pts.begin(),stop=lower(pts,end+rounding)-pts.begin();
    if(stop<i+3)return 0;
    struct Span {size_t a,b;int depth;};
    vector<Span> stack;
    vector<uint8_t> remove(stop-i,0);
    for(size_t a=i;a+1<stop;){
        size_t b=a;
        while(b+1<stop&&!pts[b].hold&&pts[b].bend==0)++b;
        if(b>a+1)stack.push_back({a,b,0});
        a=b+1;
    }
    while(!stack.empty()){
        auto [a,b,depth]=stack.back();stack.pop_back();
        size_t splitAt=a;
        float maxError=tolerance;
        for(size_t j=a+1;j<b;++j){
            float d=std::abs(pts[j].value-pts[a].to(pts[b],pts[j].t));
            if(d>maxError){maxError=d;splitAt=j;}
        }
        if(a==splitAt){
            std::fill(remove.begin()+a+1-i,remove.begin()+b-i,uint8_t(1));
            continue;
        }
        if(depth>=24)splitAt=a+(b-a)/2;
        if(splitAt>a+1)stack.push_back({a,splitAt,depth+1});
        if(b>splitAt+1)stack.push_back({splitAt,b,depth+1});
    }
    size_t n=i;
    for(size_t j=i;j<stop;++j)if(!remove[j-i])pts[n++]=pts[j];
    pts.erase(pts.begin()+n,pts.begin()+stop);
    return stop-n;
}
}

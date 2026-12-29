// MasterLab's vector mark. Rebuild with cmake --build build --target icons.
#include <SDL3/SDL.h>
#include <array>
#include <algorithm>
#include <fstream>
#include <vector>
#include <cmath>
#include <string>
#include <stdexcept>
#include <filesystem>
namespace fs=std::filesystem;
using Bytes=std::vector<unsigned char>;
double clamp(double x){return std::clamp(x,0.,1.);}
double rounded(double x,double y,double w,double h,double r){
    double dx=std::abs(x)-w+r,dy=std::abs(y)-h+r;
    return std::hypot(std::max(dx,0.),std::max(dy,0.))+std::min(std::max(dx,dy),0.)-r;
}
struct Color {
    double r,g,b,a=1;
    Color mix(Color o,double t)const{
        t=clamp(t);
        return {r+(o.r-r)*t,g+(o.g-g)*t,b+(o.b-b)*t,a+(o.a-a)*t};
    }
};
Color shade(double x,double y,double pixel,bool mac){
    const double inset=mac?.82:.972;
    x/=inset;y/=inset;pixel/=inset;
    double d=rounded(x,y,.5,.5,.218);
    if(d>0){
        if(!mac)return {0,0,0,0};
        double ds=std::max(0.,rounded(x,y-.025,.5,.5,.218));
        return {0,0,0,.26*std::exp(-ds*ds/.0026)};
    }
    Color base=Color{37,42,58}.mix({12,15,23},.5+.36*x+.9*y);
    double glow=std::exp(-6*(x*x+y*y));
    base=base.mix({45,80,91},glow*.21);
    base=base.mix({151,164,203},clamp(1+d*168)*(.44-y*.33));
    const double heights[]={.188,.38,.65,.45,.248,.42,.158};
    const Color colors[]={{92,236,195},{99,233,208},{110,229,224},{135,208,239},{158,186,255},{177,155,255},{196,154,255}};
    int i=std::clamp(int(std::round(x/.113))+3,0,6);
    double u=x-(i-3)*.113,v=y+(i==3?.017:0),w=.038+pixel*.035;
    double b=rounded(u,v,w,.5*heights[i],std::min(.032,w));
    if(b>0)return base.mix(colors[i],.105*std::exp(-b*35));
    return colors[i].mix({255,255,255},.075-.32*y+.18*clamp(1.+b*120));
}
Bytes png(int side,bool mac){
    auto* surface=SDL_CreateSurface(side,side,SDL_PIXELFORMAT_RGBA32);
    if(!surface)throw std::runtime_error(SDL_GetError());
    int n=std::clamp(2048/side,3,14);
    for(int y=0;y<side;y++)for(int x=0;x<side;x++){
        Color sum{0,0,0,0};
        for(int j=0;j<n;j++)for(int i=0;i<n;i++){
            auto c=shade((x+(i+.5)/n)/side-.5,(y+(j+.5)/n)/side-.5,1./side,mac);
            sum.r+=c.r*c.a;sum.g+=c.g*c.a;sum.b+=c.b*c.a;sum.a+=c.a;
        }
        auto* p=(unsigned char*)surface->pixels+y*surface->pitch+4*x;
        if(sum.a>0){
            p[0]=std::lround(sum.r/sum.a);p[1]=std::lround(sum.g/sum.a);p[2]=std::lround(sum.b/sum.a);
        }
        p[3]=std::lround(255*sum.a/(n*n));
    }
    auto* io=SDL_IOFromDynamicMem();
    if(!io||!SDL_SavePNG_IO(surface,io,false))throw std::runtime_error(SDL_GetError());
    Bytes bytes(SDL_GetIOSize(io));
    SDL_SeekIO(io,0,SDL_IO_SEEK_SET);
    if(SDL_ReadIO(io,bytes.data(),bytes.size())!=bytes.size())throw std::runtime_error(SDL_GetError());
    SDL_CloseIO(io);SDL_DestroySurface(surface);
    return bytes;
}
void le(Bytes& buf,int value,int n=4){for(int j=0;j<n;++j)buf.push_back((value>>(j*8))&255);}
void be(Bytes& buf,int value){for(int j=3;j>=0;--j)buf.push_back((value>>(j*8))&255);}
void save(const char* file,const Bytes& data){
    std::ofstream out(file,std::ios::binary);
    out.write((const char*)data.data(),data.size());
    if(!out)throw std::runtime_error(file);
}
void append(Bytes& to,const Bytes& buf){to.insert(to.end(),buf.begin(),buf.end());}
int main(){
    const int sizes[]={16,20,24,32,40,48,64,96,128,256};
    Bytes header{0,0,1,0},data;
    le(header,std::size(sizes),2);
    for(int size:sizes){
        auto image=png(size,false);
        if(size==256)save("assets/masterlab.png",image);
        le(header,size==256?0:(257*size),2);le(header,0,2);le(header,1,2);le(header,32,2);
        le(header,int(image.size()));le(header,int(6+std::size(sizes)*16+data.size()));
        append(data,image);
    }
    append(header,data);save("installer/MasterLab.ico",header);
    data.clear();header={'i','c','n','s'};
    const char* codes[]={"icp4","icp5","icp6","ic07","ic08","ic09","ic10"};
    for(int i=0;i<7;i++){
        auto image=png(16<<i,true);
        data.insert(data.end(),codes[i],codes[i]+4);
        be(data,int(image.size()+8));append(data,image);
    }
    be(header,int(data.size()+8));append(header,data);save("installer/MasterLab.icns",header);
}

#include "native_draw.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <condition_variable>
#include <thread>
#include <system_error>
#include <mutex>
#include <functional>
#include <imgui_impl_sdlrenderer3.h>

namespace ml::ui {
namespace {
using Pixel=ImU32;
constexpr Pixel rb=0x00ff00ffu;
static_assert(IM_COL32_A_SHIFT==24);

inline Pixel lerp8(Pixel a,Pixel b,unsigned f){
    Pixel x=((a&rb)*(256-f)+(b&rb)*f)>>8;
    Pixel y=(((a>>8)&rb)*(256-f)+((b>>8)&rb)*f);
    return (x&rb)|(y&~rb);
}
inline void put(Pixel& dst,Pixel p,unsigned a){
    if(a>=255)dst=p|0xff000000u;
    else if(a)dst=lerp8(dst,p,(a+(a>>7)))|0xff000000u;
}
inline void span(Pixel* a,Pixel* b,Pixel col){
    if(col>>24==255)std::fill(a,b,col);
    else if(col>>24)for(;a!=b;++a)put(*a,col,col>>24);
}
struct Image {
    const Pixel* data{};
    int w{},h{};
    bool colored{};
    inline unsigned coverage(int x,int y)const{
        int u=std::clamp(x>>8,0,w-1),v=std::clamp(y>>8,0,h-1);
        int right=u+1<w,bottom=v+1<h?w:0;
        auto* p=data+u+v*w;
        unsigned a=x&255,b=y&255;
        unsigned c=(p[0]>>24)*(256-a)+(p[right]>>24)*a;
        unsigned d=(p[bottom]>>24)*(256-a)+(p[bottom+right]>>24)*a;
        return (c*(256-b)+d*b+32768)>>16;
    }
    inline Pixel sample(int x,int y)const{
        int u=std::clamp(x>>8,0,w-1),v=std::clamp(y>>8,0,h-1);
        int right=u+1<w,bottom=v+1<h?w:0;
        auto* p=data+u+v*w;
        return lerp8(lerp8(p[0],p[right],x&255),lerp8(p[bottom],p[bottom+right],x&255),y&255);
    }
};
struct Color {
    float r,g,b,a;
    inline static Color unpack(Pixel c){return {float(c&255),float(c>>8&255),float(c>>16&255),float(c>>24)};}
    inline Color operator+(Color o)const{return {r+o.r,g+o.g,b+o.b,a+o.a};}
    inline Color operator-(Color o)const{return {r-o.r,g-o.g,b-o.b,a-o.a};}
    inline Color operator*(float f)const{return {r*f,g*f,b*f,a*f};}
    inline void paint(Pixel& to)const{
        auto byte=[](float v){return unsigned(std::clamp(v+.5f,0.f,255.f));};
        put(to,byte(r)|(byte(g)<<8)|(byte(b)<<16),byte(a));
    }
};
inline int first(float x){return int(std::ceil(x-.5f));}
struct Raster {
    Pixel* target;
    int pitch;
    float zoom;
    int x0,y0,x1,y1;
    Image map;
    using P=ImDrawVert;
    bool quad(const P& a,const P& b,const P& c,const P& d){
        if(a.pos.y!=b.pos.y||b.pos.x!=c.pos.x||c.pos.y!=d.pos.y||d.pos.x!=a.pos.x||
           a.pos.x>=c.pos.x||a.pos.y>=c.pos.y||a.col!=b.col||c.col!=d.col)return false;
        float l=a.pos.x*zoom,t=a.pos.y*zoom,r=c.pos.x*zoom,end=c.pos.y*zoom;
        int left=std::max(x0,first(l)),right=std::min(x1,first(r));
        int top=std::max(y0,first(t)),bottom=std::min(y1,first(end));
        if(right<=left||bottom<=top)return true;
        if(!map.data||(a.uv.x==c.uv.x&&a.uv.y==c.uv.y)){
            if(a.col==c.col){
                for(int y=top;y<bottom;++y)span(target+y*pitch+left,target+y*pitch+right,a.col);
            }else{
                float step=256.f/(end-t);
                for(int y=top;y<bottom;++y){
                    auto col=lerp8(a.col,c.col,unsigned(std::clamp((y+.5f-t)*step,0.f,256.f)));
                    span(target+y*pitch+left,target+y*pitch+right,col);
                }
            }
            return true;
        }
        // Texture coordinates refer to texel edges. Work in fixed point in the inner loop.
        float du=(c.uv.x-a.uv.x)*map.w/(r-l),dv=(c.uv.y-a.uv.y)*map.h/(end-t);
        int u0=int(std::round((a.uv.x*map.w+(left+.5f-l)*du-.5f)*65536.f));
        int du16=int(std::round(du*65536.f));
        // At native scale the font atlas is often aligned exactly to pixels.
        int v0=int(std::round((a.uv.y*map.h+(top+.5f-t)*dv-.5f)*65536.f));
        if(!map.colored&&du16==65536&&std::abs(dv-1)<.00001f&&(u0&65535)==0&&(v0&65535)==0&&
           u0>=0&&v0>=0&&(u0>>16)+right-left<=map.w&&(v0>>16)+bottom-top<=map.h){
            unsigned alpha=a.col>>24;
            for(int y=top;y<bottom;++y){
                const auto* src=map.data+(v0/65536+y-top)*map.w+u0/65536;
                auto* out=target+y*pitch+left;
                for(int x=0;x<right-left;++x){
                    auto opacity=src[x]>>24;
                    if(opacity)put(out[x],a.col,(opacity*alpha+127)/255);
                }
            }
            return true;
        }
        for(int y=top;y<bottom;++y){
            auto* p=target+y*pitch;
            int v=int(std::round((a.uv.y*map.h+(y+.5f-t)*dv-.5f)*256.f));
            int u=u0;
            if(map.colored){
                for(int x=left;x<right;++x,u+=du16)p[x]=map.sample(u>>8,v);
            }else{
                unsigned alpha=a.col>>24;
                for(int x=left;x<right;++x,u+=du16){
                    auto opacity=map.coverage(u>>8,v);
                    if(opacity)put(p[x],a.col,(opacity*alpha+127)/255);
                }
            }
        }
        return true;
    }
    void triangle(const P& a,const P& b,const P& c){
        const P* t=&a,*m=&b,*e=&c;
        if(t->pos.y>m->pos.y)std::swap(t,m);
        if(m->pos.y>e->pos.y)std::swap(m,e);
        if(t->pos.y>m->pos.y)std::swap(t,m);
        float ty=t->pos.y*zoom,my=m->pos.y*zoom,ey=e->pos.y*zoom;
        int top=std::max(y0,first(ty)),bot=std::min(y1,first(ey));
        if(top>=bot||ey-ty<.00001f)return;
        float tx=t->pos.x*zoom,mx=m->pos.x*zoom,ex=e->pos.x*zoom;
        float slope=(ex-tx)/(ey-ty);
        float width=mx-(tx+slope*(my-ty));
        if(std::abs(width)<.00001f)return;
        bool flat=a.col==b.col&&b.col==c.col;
        const bool alphaOnly=(((a.col^b.col)|(a.col^c.col))&0xffffff)==0;
        Color col=Color::unpack(t->col),dy{},dx{};
        if(!flat){
            dy=(Color::unpack(e->col)-col)*(1.f/(ey-ty));
            dx=(Color::unpack(m->col)-col-dy*(my-ty))*(1.f/width);
        }
        auto half=[&](int from,int to,float x,float y,float end,float last){
            if(to<=from||y>=last)return;
            float edge=(end-x)/(last-y);
            for(int i=from;i<to;++i){
                float sy=i+.5f;
                float base=tx+(sy-ty)*slope;
                float other=x+(sy-y)*edge;
                int left=std::max(x0,first(std::min(base,other)));
                int right=std::min(x1,first(std::max(base,other)));
                if(right<=left)continue;
                Pixel* p=target+i*pitch;
                if(flat)span(p+left,p+right,a.col);
                else{
                    Color v=col+dy*(sy-ty)+dx*(left+.5f-base);
                    if(alphaOnly){
                        for(int j=left;j<right;++j){put(p[j],a.col,unsigned(std::clamp(v.a+.5f,0.f,255.f)));v.a+=dx.a;}
                    }else for(int j=left;j<right;++j){v.paint(p[j]);v=v+dx;}
                }
            }
        };
        int mid=std::clamp(first(my),top,bot);
        half(top,mid,tx,ty,mx,my);
        half(mid,bot,mx,my,ex,ey);
    }
    // The spectra and EQ use pairs of narrow triangles with a shared
    // horizontal baseline. Fill their gradient column-wise in fixed point.
    bool shade(const P& a,const P& b,const P& c,const P& d){
        if(a.pos.x!=c.pos.x||b.pos.x!=d.pos.x||c.pos.y!=d.pos.y||a.pos.x>=b.pos.x||
           a.col!=b.col||c.col!=d.col||(a.col&0xffffff)!=(c.col&0xffffff)||
           a.uv.x!=c.uv.x||a.uv.y!=c.uv.y)return false;
        const float ax=a.pos.x*zoom,bx=b.pos.x*zoom,base=c.pos.y*zoom;
        int left=std::max(x0,first(ax)),right=std::min(x1,first(bx));
        int origin=first(base);
        auto top=a.pos.y*zoom;
        float slope=(b.pos.y-a.pos.y)*zoom/(bx-ax);
        const int hi=int(a.col>>24),lo=int(c.col>>24);
        for(int x=left;x<right;++x){
            float edge=top+slope*(x+.5f-ax);
            int i=first(edge);
            int begin=std::max(y0,std::min(i,origin)),end=std::min(y1,std::max(i,origin));
            if(begin>=end||std::abs(base-edge)<.00001f)continue;
            double m=double(lo-hi)/(base-edge);
            auto* p=target+begin*pitch+x;
            int opacity=int((hi+(.5+begin-edge)*m)*65536+.5);
            int step=end-begin>1?int(m*65536):0;
            for(int y=begin;y<end;++y){
                put(*p,a.col,unsigned(std::clamp((opacity+32768)>>16,0,255)));
                opacity+=step;
                if(y+1<end)p+=pitch;
            }
        }
        return true;
    }
    void paint(const P* v,const ImDrawIdx* index,unsigned n){
        while(n>=3){
            const auto& a=v[index[0]];const auto& b=v[index[1]];const auto& c=v[index[2]];
            if(n>=6&&index[3]==index[0]&&index[4]==index[2]&&quad(a,b,c,v[index[5]])){
                index+=6;n-=6;
            }else if(n>=6&&index[3]==index[1]&&index[5]==index[2]&&shade(a,b,c,v[index[4]])){
                index+=6;n-=6;
            }else{triangle(a,b,c);index+=3;n-=3;}
        }
    }
};
}
// The audio thread has priority. On a CPU-only display with at least four
// hardware threads, a persistent helper paints the lower half. All SDL calls
// stay on the main thread. Each row has exactly one writer.
struct NativeDraw::Helper {
    std::mutex guard;
    std::condition_variable signal;
    bool stop{},scheduled{};
    std::function<void()> task;
    std::thread thread;
    Helper():thread([this]{
        std::unique_lock lock(guard);
        for(;;){
            signal.wait(lock,[&]{return stop||scheduled;});
            if(stop)return;
            lock.unlock();task();lock.lock();
            scheduled=false;signal.notify_one();
        }
    }){}
    ~Helper(){
        {std::lock_guard lock(guard);stop=true;}
        signal.notify_all();thread.join();
    }
    void start(std::function<void()> fn){
        {std::lock_guard lock(guard);task=std::move(fn);scheduled=true;}
        signal.notify_one();
    }
    void finish(){
        std::unique_lock lock(guard);
        signal.wait(lock,[&]{return !scheduled;});task={};
    }
};
NativeDraw::NativeDraw(SDL_Renderer* r):renderer(r){
    software=std::strcmp(SDL_GetRendererName(r),"software")==0;
#if SDL_VERSION_ATLEAST(3,4,0)
    // All UI images, atlas glyphs and spectrum slices stay in [0,1].
    // AUTO inspects every UV in the parent mesh again for each clip.
    if(!software)SDL_SetRenderTextureAddressMode(r,SDL_TEXTURE_ADDRESS_CLAMP,SDL_TEXTURE_ADDRESS_CLAMP);
#endif
    if(software&&std::thread::hardware_concurrency()>=4){
        try{worker=std::make_unique<Helper>();}catch(const std::system_error&){}
    }
}
NativeDraw::~NativeDraw(){if(pixels)SDL_DestroyTexture(pixels);if(preview)SDL_DestroyTexture(preview);}
void NativeDraw::setPicture(int w,int h,std::vector<ImU32> rgba){
    if(w<1||h<1||size_t(w)*h!=rgba.size())return;
    if(preview&&(preview->w!=w||preview->h!=h)){
        SDL_DestroyTexture(preview);preview=nullptr;
    }
    if(!preview)preview=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STATIC,w,h);
    if(!preview)return;
    SDL_SetTextureScaleMode(preview,SDL_SCALEMODE_LINEAR);
    SDL_UpdateTexture(preview,nullptr,rgba.data(),w*sizeof(ImU32));
    picture=std::move(rgba);
}
void NativeDraw::render(ImDrawData* data,int w,int h,float zoom,SDL_Texture* spectrum){
    if(data->Textures)for(auto* texture:*data->Textures)
        if(texture->Status!=ImTextureStatus_OK)ImGui_ImplSDLRenderer3_UpdateTexture(texture);
    if(software&&cpu(data,w,h,zoom,spectrum))return;
    gpu(data,w,h,zoom);
}
bool NativeDraw::cpu(ImDrawData* data,int w,int h,float zoom,SDL_Texture* spectrum){
    if(!pixels||pixels->w!=w||pixels->h!=h){
        if(pixels)SDL_DestroyTexture(pixels);
        pixels=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,w,h);
        if(!pixels)return false;
        SDL_SetTextureBlendMode(pixels,SDL_BLENDMODE_NONE);
    }
    int pitch=0;void* target=nullptr;
    if(!SDL_LockTexture(pixels,nullptr,&target,&pitch))return false;
    auto paint=[&](int from,int to){
    Raster raster{static_cast<Pixel*>(target),pitch/4,zoom,0,from,w,to,{}};
    for(auto* list:data->CmdLists){
        for(auto& cmd:list->CmdBuffer){
            if(cmd.UserCallback||!cmd.ElemCount)continue;
            raster.x0=std::max(0,int(cmd.ClipRect.x*zoom));
            raster.y0=std::max(from,int(cmd.ClipRect.y*zoom));
            raster.x1=std::min(w,int(cmd.ClipRect.z*zoom+.5f));
            raster.y1=std::min(to,int(cmd.ClipRect.w*zoom+.5f));
            if(raster.x1<=raster.x0||raster.y1<=raster.y0)continue;
            if(auto* tex=cmd.TexRef._TexData)
                raster.map={reinterpret_cast<const Pixel*>(tex->Pixels),tex->Width,tex->Height,false};
            else if(spectrum&&cmd.GetTexID()==ImTextureID(intptr_t(spectrum)))
                raster.map={waterfall.data(),spectrum->w,spectrum->h,true};
            else if(preview&&cmd.GetTexID()==ImTextureID(intptr_t(preview)))
                raster.map={picture.data(),preview->w,preview->h,true};
            else raster.map={};
            raster.paint(list->VtxBuffer.Data+cmd.VtxOffset,list->IdxBuffer.Data+cmd.IdxOffset,cmd.ElemCount);
        }
    }
    };
    if(worker&&w*h>=680000){
        int middle=h/2;
        worker->start([&]{paint(middle,h);});
        paint(0,middle);
        worker->finish();
    }else paint(0,h);
    SDL_UnlockTexture(pixels);
    SDL_SetRenderScale(renderer,1,1);
    SDL_SetRenderClipRect(renderer,nullptr);
    return SDL_RenderTexture(renderer,pixels,nullptr,nullptr);
}
void NativeDraw::gpu(ImDrawData* data,int w,int h,float zoom){
    // SDL expects floating-point colors. Convert exactly once per list, independent
    // of the number of clip rectangles and texture switches in the timeline.
    SDL_SetRenderScale(renderer,zoom,zoom);
    for(auto* list:data->CmdLists){
        int count=list->VtxBuffer.Size;
        const auto* vertices=list->VtxBuffer.Data;
        colors.resize(count);
        for(int i=0;i<count;++i){
            auto c=vertices[i].col;
            colors[i]={float(c&255)/255,float((c>>8)&255)/255,float((c>>16)&255)/255,float(c>>24)/255};
        }
        for(auto& cmd:list->CmdBuffer){
            if(cmd.UserCallback||!cmd.ElemCount)continue;
            int x=std::max(0,int(cmd.ClipRect.x)),y=std::max(0,int(cmd.ClipRect.y));
            int right=std::min(int(w/zoom+.5f),int(cmd.ClipRect.z+.5f)),bottom=std::min(int(h/zoom+.5f),int(cmd.ClipRect.w+.5f));
            if(x>=right||y>=bottom)continue;
            SDL_Rect clip{x,y,right-x,bottom-y};
            SDL_SetRenderClipRect(renderer,&clip);
            const auto* vert=vertices+cmd.VtxOffset;
            SDL_RenderGeometryRaw(renderer,reinterpret_cast<SDL_Texture*>(intptr_t(cmd.GetTexID())),
                &vert->pos.x,sizeof(ImDrawVert),colors.data()+cmd.VtxOffset,sizeof(SDL_FColor),
                &vert->uv.x,sizeof(ImDrawVert),count-int(cmd.VtxOffset),list->IdxBuffer.Data+cmd.IdxOffset,
                int(cmd.ElemCount),sizeof(ImDrawIdx));
        }
    }
    SDL_SetRenderClipRect(renderer,nullptr);
}
}

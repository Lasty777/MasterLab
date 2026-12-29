#pragma once
#include "model.hpp"
#include "icons.hpp"
#include <imgui.h>
#include <unordered_map>

namespace ml::ui {
using V=ImVec2;
using C=ImU32;
using Action=std::function<void()>;
constexpr C rgb(unsigned hex,unsigned a=255){return IM_COL32(hex>>16&255,hex>>8&255,hex&255,a);}
constexpr C alpha(C c,int a){return (c&0xffffffu)|(unsigned(clamp(a,0,255))<<24);}
inline C blend(C x,C y,float t){
    auto b=[=](int n){return int(std::lerp(float((x>>n)&255),float((y>>n)&255),t));};
    return IM_COL32(b(0),b(8),b(16),b(24));
}
struct Palette {
    C base=rgb(0x0d0f14),panel=rgb(0x181b22),head=rgb(0x1e222b),control=rgb(0x272c37),
      graph=rgb(0x11151c),line=rgb(0x2d323d),hot=rgb(0x333a48),border=rgb(0x3c4352),
      ink=rgb(0xf1f3f9),text=rgb(0xc0c7d6),muted=rgb(0x919cae),faint=rgb(0x68748a),
      accent=rgb(0xb69aff),mint=rgb(0x61e3c2),gold=rgb(0xffbe71),red=rgb(0xff738a),
      blue=rgb(0x7ab5ff),shadow=rgb(0x030507);
    void theme(int id);
};
inline constexpr C colors[]={rgb(0x62dfc9),rgb(0xb39aff),rgb(0x78b5ff),rgb(0xffac72),rgb(0xf480ac),rgb(0x9bd992),rgb(0xf8d173),rgb(0x8ad8f6)};
inline constexpr C dots[]={rgb(0xff8178),rgb(0xffb35d),rgb(0xe4db77),rgb(0x88e19b),rgb(0x54dbc9),rgb(0x70b6ff),rgb(0xb294ff),rgb(0xf196d1)};
struct R {
    float x{},y{},w{},h{};
    R()=default;
    template<class X,class Y,class W,class H>
    constexpr R(X x,Y y,W w,H h):x(float(x)),y(float(y)),w(float(w)),h(float(h)){}
    float right() const{return x+w;}
    float bottom()const{return y+h;}
    float cx()const{return x+w*.5f;}
    float cy()const{return y+h*.5f;}
    V a()const{return {x,y};}
    V b()const{return {right(),bottom()};}
    V mid()const{return {cx(),cy()};}
    R inset(float d)const{return {x+d,y+d,w-d*2,h-d*2};}
    R pad(float xpad,float ypad)const{return {x+xpad,y+ypad,w-2*xpad,h-2*ypad};}
    R left(float d)const{return {x,y,d,h};}
    R end(float d)const{return {right()-d,y,d,h};}
    R top(float d)const{return {x,y,w,d};}
    R foot(float d)const{return {x,bottom()-d,w,d};}
    R sub(float a,float b,float w,float h)const{return {x+a,y+b,w,h};}
    R shift(float dx,float dy=0)const{return {x+dx,y+dy,w,h};}
    bool has(V pt)const{return pt.x>=x&&pt.x<right()&&pt.y>=y&&pt.y<bottom();}
    float nx(float px)const{return clamp((px-x)/std::max(1.f,w),0.f,1.f);}
    float ny(float py)const{return clamp((py-y)/std::max(1.f,h),0.f,1.f);}
};
struct Choice {
    string title,key;
    const char* alternative{};
    Action trigger;
    const char* symbol{};
    bool on{},disabled{};
    C color{};
    Choice()=default;
    Choice(Text name,Action fn,const char* symbol=nullptr,string key={},bool on=false,bool disabled=false,C color=0)
        :Choice(string(name.get()),std::move(fn),symbol,std::move(key),on,disabled,color){
        alternative=tr(name.en,name.ru);
    }
    Choice(string name,Action fn,const char* symbol=nullptr,string key={},bool on=false,bool disabled=false,C color=0)
        :title(std::move(name)),key(std::move(key)),trigger(std::move(fn)),symbol(symbol),on(on),disabled(disabled),color(color){}
};
using Choices=vector<Choice>;
enum Face { Regular,Strong,Bold,Mono,Icon };
enum Align {Left,Center,Right};
enum Style {Plain,Fill,Active,Primary,Bright,Subtle,Danger,Disabled};
struct Drag {
    Id key{};
    float value{},current{};
    V from{};
    bool pending{};
};
class Canvas {
    ImFont* fonts[5]{};
    Choices menu;
    V menuPos;
    int menuFrame{},menuScroll{},menuCursor{-1};
    float menuWidth{};
    Id lastHover{};
    double hoverAt{};
    string helpful;
    bool seen{};
    Id wheelId{};
    double wheelAt{};
    void showHints();
protected:
    ImDrawList* dl{};
    Palette pal;
    // Filled from the visible project before each frame, never written
    // back to the base parameters as a result of playback.
    struct LiveValue {float reading{},base{};};
    std::unordered_map<const float*,LiveValue> liveValues;
    float reading(const float& value)const{
        auto it=liveValues.find(&value);
        return it!=liveValues.end()&&it->second.base==value?it->second.reading:value;
    }
    V mouse;
    float W{},H{},dt{},wheel{};
    double clock{};
    bool live{},down{},pressed{},rightClick{},dbl{},released{},shift{},alt{},ctrl{},hints{true};
    Drag drag;
    bool numericPending{};
    std::function<void(string)> touch;
    std::function<void(string,float,std::function<void(float)>)> exact;
    std::function<void()> changed;
    static Id controlId(R r,Id extra=0);
    void beginCanvas(float w,float h,int theme);
    void endCanvas();
    void box(R r,C color,float radius=0.f);
    void gradient(R r,C top,C bottom);
    void horizontal(R r,C left,C right);
    void outline(R r,C color,float radius=0.f,float thickness=1.f);
    void panel(R r,float radius=7);
    void lift(R r,float radius=9);
    void line(float x,float y,float x2,float y2,C color,float thickness=1);
    void circ(float x,float y,float radius,C color,float stroke=0.f);
    void glyph(R r,const char* icon,C color,float size=16);
    void text(R r,string_view s,float size,C col,Face face=Regular,Align align=Left,bool shorten=true);
    float width(string_view s,float size=14,Face face=Regular)const;
    string shorten(string_view s,float space,float size,Face face)const;
    float paragraph(R r,string_view s,float size,C col,Face face=Regular);
    void clip(R r);
    void unclip();
    bool over(R r)const;
    bool hot(R r)const{return live&&over(r);}
    bool hit(R r)const{return hot(r)&&pressed;}
    bool context(R r)const{return hot(r)&&rightClick;}
    void hint(R r,string_view s);
    void pointer(ImGuiMouseCursor cursor=ImGuiMouseCursor_Hand);
    bool button(R r,const char* icon,string_view label={},Style style=Plain,string_view tip={},float size=13,C tint=0);
    bool icon(R r,const char* symbol,string_view tip={},bool on=false,C tint=0,float size=16);
    bool tab(R r,const char* symbol,string_view title,bool selected,string_view tip={});
    bool toggle(R r,string_view title,bool& state,string_view tip={});
    bool codeBox(R r,const char* id,char* buf,size_t cap,bool readonly=false);
    bool entry(R r,const char* id,char* buf,size_t cap,string_view placeholder={},bool focus=false);
    bool select(R r,string_view title,string_view tip={},C color=0);
    void popup(Choices items,V pos,float minWidth=190);
    void pop(Choices items,R r,float minWidth=0){popup(std::move(items),{r.x,r.bottom()+4},std::max(r.w,minWidth));}
    bool menuOpen()const{return !menu.empty();}
    void hideMenu(){menu.clear();}
    void options(R r,const vector<string>& names,int index,std::function<void(int)> set,float minWidth=0);
    void drawMenu();
    bool startDrag(Id id,float original,string_view name={});
    bool active(Id id)const{return drag.key&&drag.key==id;}
    bool modify(R r,float& value,const Param&,bool save=true,Id id=0,bool precise=true);
    bool field(R r,float& v,const Param&,bool save=true,string_view tip={},C tint=0,bool precise=true);
    bool knob(R r,float& value,const Param&,C tint,bool save=true,string_view custom={},bool precise=true);
    bool fader(R r,float& value,const Param&,C tint,bool vertical,bool save=true,bool precise=true);
    bool scroll(R r,int& offset,int total,int visible,int speed=1);
    void scrollbar(R r,int& offset,int total,int visible,bool horizontal=false);
public:
    void loadFonts(const Path& folder);
};
inline Param valueParam(const char* label,float a,float b,float def=0,float step=.1f,Unit unit=Unit::Plain,bool log=false){
    return {{label,label},a,b,def,step,unit,log};
}
inline Param volumeParam(){return valueParam(tr("Уровень","Volume"),-72,12,0,.1f,Unit::dB);}
inline string level(float db,int digits=1){return db<=-99?"–":fmt("%.*f",digits,db);}
inline string dbText(float db){return db<=-99?"–":fmt("%+.1f dB",db);}
inline string percent(float x){return fmt("%.0f%%",x*100);}
inline double step125(double x){
    double p=std::pow(10.,std::floor(std::log10(std::max(x,1e-8))));
    return (x/p<1.01?1:x/p<2.01?2:x/p<5.01?5:10)*p;
}
}

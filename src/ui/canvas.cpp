#include "canvas.hpp"
#include <SDL3/SDL_stdinc.h>

namespace ml::ui {
void Palette::theme(int id) {
    *this={};
    if(id==1){
        base=rgb(0x040505);panel=rgb(0x111314);head=rgb(0x1b1d1e);control=rgb(0x2a2c2d);
        graph=rgb(0x090b0c);line=rgb(0x303334);hot=rgb(0x343838);border=rgb(0x494c4d);
        accent=rgb(0xffbb75);mint=rgb(0xbadf82);text=rgb(0xe4e5e6);muted=rgb(0xb4b8ba);faint=rgb(0x7d8388);
    }else if(id==2){
        base=rgb(0x09131f);panel=rgb(0x132232);head=rgb(0x182b3e);control=rgb(0x223952);
        graph=rgb(0x0d1a2a);line=rgb(0x293f57);hot=rgb(0x2e4a68);border=rgb(0x486684);
        accent=rgb(0x79cbff);mint=rgb(0x60efcf);muted=rgb(0x98b1c8);faint=rgb(0x7796b5);
    }else if(id==3){
        base=rgb(0x030405);panel=rgb(0x121418);head=rgb(0x202327);control=rgb(0x343840);
        graph=rgb(0x08090c);line=rgb(0x484e57);hot=rgb(0x454954);border=rgb(0x69717d);
        accent=rgb(0xffda73);mint=rgb(0x7cead9);muted=rgb(0xc0c6d1);text=rgb(0xeeeff5);faint=rgb(0x98a0ac);
    }
}
void Canvas::loadFonts(const Path& folder){
    auto& io=ImGui::GetIO();
    io.IniFilename=io.LogFilename=nullptr;
    io.ConfigInputTrickleEventQueue=true;
    const char* names[]={"Inter-Medium.ttf","Inter-SemiBold.ttf","Inter-Bold.ttf","JetBrainsMono-Medium.ttf","lucide.ttf"};
    for(int i=0;i<5;++i){
        auto file=readText(folder/names[i],4*1024*1024);
        void* data=ImGui::MemAlloc(file.size());std::memcpy(data,file.data(),file.size());
        ImFontConfig cfg;cfg.OversampleH=2;cfg.OversampleV=2;cfg.PixelSnapH=i==Icon;
        cfg.SizePixels=15;
        std::snprintf(cfg.Name,sizeof(cfg.Name),"%s",names[i]);
        fonts[i]=io.Fonts->AddFontFromMemoryTTF(data,int(file.size()),15.f,&cfg);
        if(!fonts[i])throw Error(tr("Не удалось загрузить шрифт","Font unavailable"));
    }
    io.FontDefault=fonts[0];
    auto& st=ImGui::GetStyle();
    st.WindowPadding=V(0,0);st.WindowBorderSize=0;st.FramePadding=V(8,6);st.FrameRounding=5;
    st.AntiAliasedFill=st.AntiAliasedLines=true;
    st.Colors[ImGuiCol_TextSelectedBg]={.50f,.37f,.8f,.6f};
}
void Canvas::beginCanvas(float w,float h,int theme){
    W=w;H=h;clock=now();pal.theme(theme);
    ImGui::SetNextWindowPos({0,0});
    ImGui::SetNextWindowSize({W,H});
    ImGui::Begin("##studio",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoScrollWithMouse|
        ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoBackground|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoBringToFrontOnFocus);
    dl=ImGui::GetWindowDrawList();
    const auto& io=ImGui::GetIO();
    dt=clamp(io.DeltaTime,.001f,.25f);
    mouse=io.MousePos;wheel=io.MouseWheel;
    down=ImGui::IsMouseDown(0);pressed=ImGui::IsMouseClicked(0);rightClick=ImGui::IsMouseClicked(1);
    released=ImGui::IsMouseReleased(0);dbl=ImGui::IsMouseDoubleClicked(0);
    shift=io.KeyShift;alt=io.KeyAlt;
#ifdef __APPLE__
    ctrl=io.KeySuper||io.KeyCtrl;
#else
    ctrl=io.KeyCtrl;
#endif
    live=!menuOpen();helpful.clear();seen=false;
    if(!down&&!released)drag={};
    box({0,0,W,H},pal.base);
}
void Canvas::endCanvas(){
    if(!menuOpen()&&hints)showHints();
    if(!down)drag={};
    ImGui::End();
}
void Canvas::box(R r,C color,float radius){
    if(r.w>0&&r.h>0)dl->AddRectFilled(r.a(),r.b(),color,radius);
}
void Canvas::gradient(R r,C top,C bottom){
    if(r.w>0&&r.h>0)dl->AddRectFilledMultiColor(r.a(),r.b(),top,top,bottom,bottom);
}
void Canvas::horizontal(R r,C left,C right){
    if(r.w>0&&r.h>0)dl->AddRectFilledMultiColor(r.a(),r.b(),left,right,right,left);
}
void Canvas::outline(R r,C color,float radius,float thickness){
    if(r.w>0&&r.h>0)dl->AddRect(r.a(),r.b(),color,radius,0,thickness);
}
void Canvas::panel(R r,float radius){box(r,pal.panel,radius);outline(r,alpha(pal.line,164),radius);}
void Canvas::lift(R r,float radius){
    for(int i=20;i>=2;i-=2)box(r.shift(0,i*.32f).inset(-i*.62f),alpha(pal.shadow,12+int(35*(1-i*.05f))),radius+i*.62f);
    box(r,pal.head,radius);outline(r,pal.border,radius);
}
void Canvas::line(float x,float y,float x2,float y2,C color,float thickness){
    dl->AddLine({x,y},{x2,y2},color,thickness);
}
void Canvas::circ(float x,float y,float radius,C color,float stroke){
    if(stroke>0)dl->AddCircle({x,y},radius,color,0,stroke);else dl->AddCircleFilled({x,y},radius,color);
}
void Canvas::glyph(R r,const char* s,C color,float size){
    if(!s||!*s)return;
    text(r,s,size,color,Icon,Center,false);
}
static float realSize(float size,Face f){return f==Mono?size*1.135f:f==Icon?size:size*1.0625f;}
float Canvas::width(string_view s,float size,Face face)const{
    size=realSize(size,face);
    return s.empty()?0.f:fonts[face]->CalcTextSizeA(size,1e6f,0,s.data(),s.data()+s.size()).x;
}
string Canvas::shorten(string_view s,float space,float size,Face face)const{
    if(width(s,size,face)<=space)return string(s);
    if(space<width("…",size,face))return {};
    const char* end=s.data()+s.size();
    fonts[face]->CalcTextSizeA(realSize(size,face),std::max(0.f,space-width("…",size,face)),0,s.data(),end,&end);
    return string(s.data(),end)+"…";
}
namespace {
// Publishing a guide must not leak the builder's profile or local paths.
// Enabled only in the documentation renderer. Test this before truncating.
void checkIllustration(string_view s){
    static const bool check=SDL_getenv("MASTERLAB_CHECK_GUIDE")!=nullptr;
    if(!check)return;
    for(auto marker:{"/Users/","\\Users\\","/home/","AppData/","AppData\\","/var/folders/","/mnt/c/"})
        if(s.find(marker)!=string_view::npos)throw Error("Local path in a guide illustration");
    static const auto home=[]()->string{
        if(auto* v=SDL_getenv("USERPROFILE"))return v;
        if(auto* v=SDL_getenv("HOME"))return v;
        return {};
    }();
    if(home.size()>2&&s.find(home)!=string_view::npos)throw Error("Home directory in a guide illustration");
}
}
void Canvas::text(R r,string_view s,float size,C col,Face face,Align align,bool trim){
    checkIllustration(s);
    if(s.empty()||r.w<=0||r.h<=0)return;
    string cut;
    if(trim&&width(s,size,face)>r.w){cut=shorten(s,r.w,size,face);s=cut;}
    if(s.empty())return;
    float x=r.x;
    if(align!=Left)x+=(r.w-width(s,size,face))*(align==Right?1:.5f);
    size=realSize(size,face);
    dl->AddText(fonts[face],size,{std::round(x),std::round(r.cy()-size*.5f)},col,s.data(),s.data()+s.size());
}
float Canvas::paragraph(R r,string_view s,float size,C col,Face face){
    checkIllustration(s);
    if(s.empty())return 0;
    dl->AddText(fonts[face],size,r.a(),col,s.data(),s.data()+s.size(),r.w);
    return fonts[face]->CalcTextSizeA(size,1e6f,r.w,s.data(),s.data()+s.size()).y;
}
void Canvas::clip(R r){dl->PushClipRect(r.a(),r.b(),true);}
void Canvas::unclip(){dl->PopClipRect();}
bool Canvas::over(R r)const{
    if(!r.has(mouse))return false;
    auto a=dl->GetClipRectMin(),b=dl->GetClipRectMax();
    return mouse.x>=a.x&&mouse.y>=a.y&&mouse.x<b.x&&mouse.y<b.y;
}
Id Canvas::controlId(R r,Id extra){
    return (uint64_t(int(r.x*2)+20000)<<32^uint32_t(int(r.y*2)+20000)^extra)|1ull<<63;
}
void Canvas::pointer(ImGuiMouseCursor cursor){ImGui::SetMouseCursor(cursor);}
void Canvas::hint(R r,string_view s){
    if(!hints||s.empty()||!hot(r)||down||menuOpen())return;
    auto key=controlId(r);
    if(lastHover!=key){lastHover=key;hoverAt=clock;}
    seen=true;
    if(clock-hoverAt>.52)helpful=s;
}
void Canvas::showHints(){
    if(!seen)lastHover=0;
    if(helpful.empty()||down)return;
    auto s=fonts[Regular]->CalcTextSizeA(13,1e6f,360,helpful.data(),helpful.data()+helpful.size());
    R r{clamp(mouse.x-10,6.f,W-s.x-30),mouse.y+26,s.x+22,s.y+16};
    if(r.bottom()>H-6)r.y=mouse.y-r.h-14;
    lift(r,6);
    paragraph(r.pad(10,8),helpful,13,pal.ink);
}
bool Canvas::button(R r,const char* symbol,string_view label,Style style,string_view tip,float size,C tint){
    bool allow=style!=Disabled;
    bool hover=allow&&hot(r);
    if(hover){pointer();hint(r,tip);}
    C bg=0,fg=tint?tint:pal.text;
    switch(style){
    case Primary:bg=pal.accent;fg=pal.base;break;
    case Bright:bg=pal.mint;fg=pal.base;break;
    case Active:fg=tint?tint:pal.accent;bg=blend(pal.panel,fg,.16f);break;
    case Fill:bg=pal.control;break;
    case Subtle:bg=pal.graph;break;
    case Danger:fg=pal.red;bg=blend(pal.panel,pal.red,.14f);break;
    case Disabled:fg=alpha(pal.muted,102);break;
    default:break;
    }
    if(hover){bg=bg?blend(bg,pal.ink,down?.18f:.09f):pal.hot;if(style==Plain&&!tint)fg=pal.ink;}
    if(bg)box(r,bg,std::min(5.5f,r.h*.22f));
    if(label.empty())glyph(r,symbol,fg,size);
    else{
        float g=symbol?std::min(18.f,size+3):0;
        float offset=symbol?g+7:0;
        float w=std::min(width(label,size,Strong),std::max(0.f,r.w-offset-10));
        float x=r.cx()-(w+offset)*.5f;
        if(symbol)glyph({x,r.y,g,r.h},symbol,fg,g);
        text({x+offset,r.y,w+1,r.h},label,size,fg,Strong);
    }
    return hover&&pressed;
}
bool Canvas::icon(R r,const char* symbol,string_view tip,bool on,C tint,float size){
    return button(r,symbol,{},on?Active:Plain,tip,size,tint);
}
bool Canvas::tab(R r,const char* symbol,string_view title,bool selected,string_view tip){
    if(hot(r)){box(r.pad(1,4),pal.control,5);pointer();hint(r,tip);}
    C col=selected?pal.accent:hot(r)?pal.ink:pal.muted;
    float off=symbol?22.f:0.f;
    float w=std::min(width(title,13.5f,Strong),r.w-off-6),x=r.cx()-(w+off)*.5f;
    if(symbol)glyph({x,r.y,16,r.h},symbol,col,15);
    text({x+off,r.y,w+1,r.h},title,13.5f,col,Strong);
    if(selected)box(r.foot(2).pad(8,0),pal.accent,1);
    return hit(r);
}
bool Canvas::toggle(R r,string_view title,bool& state,string_view tip){
    if(hot(r)){pointer();hint(r,tip);}
    const bool action=hit(r);
    if(action)state=!state;
    text(r.left(r.w-45),title,14,hot(r)?pal.ink:pal.text);
    R b{r.right()-34,r.cy()-9,34,18};
    box(b,state?pal.accent:hot(r)?pal.faint:pal.border,9);
    circ(state?b.right()-9:b.x+9,b.cy(),6,state?pal.graph:pal.text);
    return action;
}
bool Canvas::codeBox(R r,const char* id,char* buf,size_t cap,bool readonly){
    if(!live){
        box(r,pal.graph,5);
        auto bounds=r.pad(12,10);
        clip(bounds);
        string_view lines(buf);
        for(float y=0;y<bounds.h&&!lines.empty();y+=16){
            auto next=lines.find('\n');
            text(bounds.sub(0,y,bounds.w,16),lines.substr(0,next),14,pal.text,Mono);
            if(next==string_view::npos)break;
            lines.remove_prefix(next+1);
        }
        unclip();return false;
    }
    ImGui::PushFont(fonts[Mono],14);
    ImGui::PushStyleColor(ImGuiCol_FrameBg,pal.graph);
    ImGui::PushStyleColor(ImGuiCol_Text,pal.ink);
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg,alpha(pal.accent,70));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg,pal.graph);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab,pal.border);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{12,11});
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize,10.f);
    ImGui::SetCursorScreenPos(r.a());
    bool changed=ImGui::InputTextMultiline(id,buf,cap,{r.w,r.h},readonly?ImGuiInputTextFlags_ReadOnly:0);
    bool active=ImGui::IsItemActive();
    ImGui::PopStyleVar(2);ImGui::PopStyleColor(5);ImGui::PopFont();
    outline(r,active?pal.accent:pal.border,5);
    return changed;
}
bool Canvas::entry(R r,const char* id,char* buf,size_t cap,string_view placeholder,bool focus){
    if(!live){
        box(r,pal.graph,5);text(r.pad(8,0),*buf?string_view(buf):placeholder,14,*buf?pal.ink:pal.muted);return false;
    }
    ImGui::PushFont(fonts[Regular],15);
    ImGui::PushStyleColor(ImGuiCol_FrameBg,pal.graph);
    ImGui::PushStyleColor(ImGuiCol_Text,pal.ink);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled,pal.muted);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{10,(r.h-15)*.5f});
    ImGui::SetCursorScreenPos(r.a());ImGui::SetNextItemWidth(r.w);
    if(focus)ImGui::SetKeyboardFocusHere();
    bool enter=ImGui::InputTextWithHint(id,string(placeholder).c_str(),buf,cap,ImGuiInputTextFlags_EnterReturnsTrue|ImGuiInputTextFlags_AutoSelectAll);
    bool active=ImGui::IsItemActive();
    ImGui::PopStyleVar();ImGui::PopStyleColor(3);ImGui::PopFont();
    outline(r,active?pal.accent:pal.border,5);
    return enter;
}
bool Canvas::select(R r,string_view title,string_view tip,C color){
    bool hover=hot(r);
    box(r,hover?pal.hot:pal.control,5);
    if(hover){pointer();hint(r,tip);}
    text(r.sub(10,0,r.w-34,r.h),title,13,color?color:pal.ink,Strong);
    glyph(r.end(26),ic::ChevronDown,pal.muted,14);
    return hit(r);
}
void Canvas::popup(Choices v,V pos,float minWidth){
    if(v.empty())return;
    menu=std::move(v);menuPos=pos;menuFrame=ImGui::GetFrameCount();menuScroll=0;menuCursor=-1;menuWidth=minWidth;
    for(const auto& item:menu)menuWidth=std::max(menuWidth,std::min(480.f,68+width(item.title,14)+width(item.key,12,Mono)));
    menuWidth=std::min(menuWidth,W-16);
    live=false;
}
void Canvas::options(R r,const vector<string>& names,int index,std::function<void(int)> set,float minWidth){
    Choices v;int i=0;
    for(auto& n:names){v.emplace_back(n,[=]{set(i);},nullptr,"",index==i);++i;}
    pop(std::move(v),r,minWidth);
}
void Canvas::drawMenu(){
    if(!menuOpen())return;
    const bool accept=menuFrame!=ImGui::GetFrameCount();
    live=accept;
    const int count=int(menu.size()),visible=std::min(count,std::max(1,int((H-32)/31)));
    auto step=[&](int direction){
        if(menuCursor<0)menuCursor=direction<0?0:count-1;
        for(int i=0;i<count;++i){
            menuCursor=(menuCursor+count+direction)%count;
            if(!menu[menuCursor].disabled&&!menu[menuCursor].title.empty())return;
        }
        menuCursor=-1;
    };
    if(accept&&ImGui::IsKeyPressed(ImGuiKey_DownArrow))step(1);
    if(accept&&ImGui::IsKeyPressed(ImGuiKey_UpArrow))step(-1);
    if(menuCursor>=0)menuScroll=clamp(menuScroll,menuCursor-visible+1,menuCursor);
    menuScroll=clamp(menuScroll,0,count-visible);
    auto bounds=[&]{
        float w=std::min(menuWidth,W-14);
        R b{clamp(menuPos.x,7.f,W-w-7),menuPos.y,w,12};
        for(int i=menuScroll;i<menuScroll+visible;++i)b.h+=menu[i].title.empty()?9:31;
        if(b.bottom()>H-7)b.y=std::max(7.f,std::min(H-b.h-7,menuPos.y-b.h-9));
        return b;
    };
    R b=bounds();
    if(accept&&(((pressed||rightClick)&&!b.has(mouse))||ImGui::IsKeyPressed(ImGuiKey_Escape))){hideMenu();return;}
    if(hot(b)&&wheel!=0){menuCursor=-1;menuScroll=clamp(menuScroll-int(wheel*3),0,count-visible);b=bounds();}
    lift(b);float y=b.y+6;
    for(int i=menuScroll;i<menuScroll+visible;++i){
        auto& m=menu[i];
        if(m.title.empty()){box(b.sub(10,y-b.y+4,b.w-20,1),pal.border);y+=9;continue;}
        R r{b.x+5,y,b.w-10,31};y+=31;
        bool hover=hot(r);
        if(hover&&(ImGui::GetIO().MouseDelta.x||ImGui::GetIO().MouseDelta.y))menuCursor=-1;
        if(!m.disabled&&(hover||menuCursor==i))box(r,pal.hot,4);
        C tint=m.disabled?pal.faint:m.color?m.color:m.on?pal.accent:pal.ink;
        glyph(r.left(30),m.on?ic::Check:m.symbol,tint,16);
        float k=m.key.empty()?0:width(m.key,12,Mono)+14;
        text(r.sub(32,0,r.w-44-k,r.h),m.title,14,tint);
        if(k>0)text(r.end(k+10).left(k),m.key,12,pal.muted,Mono,Right);
        if(m.disabled)continue;
        if(hover)pointer();
        if(hit(r)||(menuCursor==i&&accept&&ImGui::IsKeyPressed(ImGuiKey_Enter))){
            auto fn=std::move(m.trigger);hideMenu();if(fn)fn();return;
        }
    }
    if(visible<count)box({b.right()-5,b.y+6+(b.h-12)*menuScroll/count,3,(b.h-12)*visible/count},pal.faint,2);
}
}

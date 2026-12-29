#include "studio.hpp"
namespace ml::ui {
void Studio::effectsPanel(R b){
    R nav=b.top(35);
    if(button(nav.left(169),ic::Blocks,tr("Встроенные","Built-in"),effectsPage==0?Active:Fill)){
        effectsPage=0;effectCategory=0;fxScroll=0;
    }
    if(button(nav.sub(176,0,158,35),ic::Plug,"VST2  /  VST3",effectsPage==1?Active:Fill)){
        effectsPage=1;effectCategory=0;fxScroll=0;
    }
    bool enter=entry(nav.end(337),"##filter",search,sizeof search,tr("Поиск по названию…","Find a device…"),nextFocus);
    R categories=b.sub(0,51,b.w,27);
    vector<string> names{tr("Все","All")};
    if(effectsPage==0){
        names.insert(names.end(),{tr("Эквалайзеры","Equalizers"),tr("Динамика","Dynamics"),tr("Окраска","Color"),tr("Стерео","Stereo"),tr("Пространство","Space"),tr("Инструменты","Instruments")});
    }else names.insert(names.end(),{tr("Эффекты","Effects"),tr("Инструменты","Instruments"),"VST2","VST3",tr("Избранное","Favorites")});
    float x=categories.x;
    for(int i=0;i<int(names.size());++i){
        auto w=width(names[i],13,Strong)+31;
        if(button({x,categories.y,w,27},nullptr,names[i],effectCategory==i?Active:Plain)){
            effectCategory=i;fxScroll=0;
        }
        x+=w+4;
    }
    vector<int> items;
    if(effectsPage==0){
        constexpr int groups[]={1,1,1,1,1,2,2,2,2,2,3,3,4,4,4,2,2,4,5,5,5,5,5,3,2,4,6,6,5,5,4,2};
        static_assert(std::size(groups)==int(Fx::Plugin));
        for(int i=0;i<int(Fx::Plugin);++i){
            const auto& d=device(Fx(i));
            if(effectCategory&&effectCategory!=groups[i])continue;
            if(*search&&!SDL_strcasestr(d.name.en,search)&&!SDL_strcasestr(d.name.ru,search)&&!SDL_strcasestr(d.summary.get(),search))continue;
            items.push_back(i);
        }
    }else{
        for(int i=0;i<int(prefs.plugins.size());++i){
            auto& p=prefs.plugins[i];
            if(effectCategory==1&&p.instrument)continue;
            if(effectCategory==2&&!p.instrument)continue;
            if(effectCategory==3&&p.kind!=plug::Kind::Vst2)continue;
            if(effectCategory==4&&p.kind!=plug::Kind::Vst3)continue;
            if(effectCategory==5&&!prefs.pluginCache.favorite(p))continue;
            if(*search&&!SDL_strcasestr(p.name.c_str(),search)&&!SDL_strcasestr(p.vendor.c_str(),search))continue;
            items.push_back(i);
        }
    }
    R grid=b.sub(0,93,b.w,b.h-139);
    if(items.empty()){
        glyph({grid.cx()-30,grid.cy()-71,60,55},effectsPage?ic::Plug:ic::Search,pal.muted,32);
        text({grid.x,grid.cy()-5,grid.w,25},effectsPage&&prefs.plugins.empty()?tr("Плагины ещё не добавлены","No plug-ins yet"):tr("Ничего не найдено","No matches"),16,pal.ink,Strong,Center);
        if(effectsPage&&button({grid.cx()-116,grid.cy()+35,232,34},ic::Settings2,tr("Настроить VST","Set up plug-ins"),Active)){
            settingsPage=2;show(Window::Settings);
        }
    }
    int rows=std::max(1,int(grid.h/56));
    float h=grid.h/rows,w=(grid.w-18)*.5f;
    scroll(grid,fxScroll,int(items.size()+1)/2,rows);
    for(int i=fxScroll*2;i<std::min(int(items.size()),(fxScroll+rows)*2);++i){
        auto index=items[i];
        R row=grid.sub((i%2)*(w+8),(i/2-fxScroll)*h,w,h-6);
        box(row,hot(row)?pal.hot:pal.head,5);
        if(hot(row))pointer();
        string title,hintText;C c=pal.accent;
        auto sym=ic::AudioLines;
        if(!effectsPage){
            auto& d=device(Fx(index));title=d.name.get();hintText=d.summary.get();
            sym=index<5?ic::ChartSpline:index<10?ic::Activity:index<12?ic::Flame:index<18?ic::AudioLines:ic::Waves;
            c=colors[(index/5)%8];
            if(Fx(index)==Fx::Parallel){sym=ic::GitFork;c=pal.accent;}
            if(Fx(index)==Fx::Poly||Fx(index)==Fx::Arp){sym=ic::Piano;c=pal.mint;}
        }else{
            auto& p=prefs.plugins[index];title=p.name;hintText=p.vendor+"  ·  "+p.label()+fmt("  ·  %d-bit",p.bits);
            sym=p.instrument?ic::Piano:ic::Plug;c=p.instrument?pal.mint:pal.accent;
            auto star=row.end(39).pad(3,6);
            bool on=prefs.pluginCache.favorite(p);
            if(icon(star,ic::Star,tr("В избранное","Toggle favorite"),false,on?pal.gold:pal.faint,16)){starPlugin(p);return;}
            if(context(row)){pluginMenu(p,row);return;}
            if(!hot(star))hint(row,utf8(p.file)+tr(" · ПКМ для меню"," · Right-click for options"));
        }
        glyph(row.left(46),sym,c,19);
        text(row.sub(47,4,row.w-(effectsPage?94:71),row.h*.45f),title,14,pal.ink,Strong);
        text(row.sub(47,row.h*.5f,row.w-(effectsPage?94:61),row.h*.42f),hintText,12.3f,pal.muted);
        if(hit(row)||(enter&&i==fxScroll*2)){
            close();
            if(effectsPage)addPlugin(prefs.plugins[index]);
            else if((Fx(index)==Fx::Poly||Fx(index)==Fx::Arp)&&!doc.track(bus().id))openInstrument(Fx(index));
            else insertFx(Slot(Fx(index)));
            return;
        }
    }
    scrollbar(grid.end(5),fxScroll,int(items.size()+1)/2,rows);
    auto foot=b.foot(32);
    text(foot.left(foot.w-230),bus().name+fmt(tr("    ·    Найдено %d","    ·    %d devices"),int(items.size())),14,pal.muted,Strong);
    if(button(foot.end(217),ic::Settings2,tr("Папки и поиск VST","Manage plug-ins"),Fill)){settingsPage=2;show(Window::Settings);}
}
}

#include "studio.hpp"
#include "time_grid.hpp"
namespace ml::ui {
void Studio::fit(){
    viewStart=0;span=doc.duration()>0?std::max(.04,doc.duration()*1.04):32;autoFit=true;follow=prefs.follow;
}
void Studio::zoom(double factor,float pivot){
    navigator.history.save(currentView(),clock);
    double t=viewStart+pivot*span;
    span=clamp(span*factor,.005,std::max({128.,doc.duration()*4,edit.cursor+1}));
    viewStart=std::max(0.,t-span*pivot);autoFit=false;follow=false;
}
double Studio::snap(double time,bool force)const{
    if((prefs.snap&&!alt)||force)time=doc.snapTime(time,grid/4.);
    return std::max(0.,time);
}
Track* Studio::underTrack(float y){
    int i=laneScroll+int(std::floor((y-laneArea.y)/laneH));
    return i>=0&&i<int(doc.tracks.size())?&doc.tracks[i]:nullptr;
}
void Studio::arrange(R r){
    panel(r);
    float h=compact?37:41;
    arrangeBar(r.top(h).pad(8,0));
    box({r.x+1,r.y+h,r.w-2,1},pal.line);
    auto body=r.inset(1).foot(r.h-h-3);
    if(session)sceneView(body);
    else if(doc.tracks.empty()){laneArea={};empty(body);}
    else timeline(body);
}
void Studio::arrangeBar(R r){
    float x=r.x;
    bool shortBar=r.w<900,mini=r.w<770;
    auto take=[&](float w,float gap=2.f){R b{x,r.cy()-13.5f,w,27};x+=w+gap;return b;};
    auto sep=[&]{x+=5;box({x,r.cy()-8,1,16},pal.border);x+=8;};
    if(icon(take(28),ic::PanelLeft,tr("Библиотека · B","Browser · B"),browser)){toggleBrowser();}
    sep();
    if(button(take(shortBar?32:142),ic::Rows3,shortBar?"":tr("Аранжировка","Arrangement"),!session?Active:Plain,tr("Аранжировка · Tab","Arrangement · Tab"),shortBar?16:13))session=false;
    if(button(take(shortBar?32:97),ic::LayoutGrid,shortBar?"":tr("Сцены","Session"),session?Active:Plain,tr("Запуск клипов в сценах · Tab","Session view · Tab"),shortBar?16:13))session=true;
    sep();
    if(session){
        text(take(72),tr("Запуск","Launch"),13,pal.muted);
        R b=take(100);
        auto gridName=[](int grid)->string{
            if(!grid)return tr("Сразу","Now");
            if(grid<4)return "1/"+std::to_string(4/grid);
            return std::to_string(grid/4)+tr(" такт."," bar");
        };
        if(select(b,gridName(prefs.launchGrid))){
            Choices list;
            for(int i:{0,1,2,4,8,16})list.emplace_back(gridName(i),[this,i]{prefs.launchGrid=i;},nullptr,"",i==prefs.launchGrid);
            pop(std::move(list),b,112);
        }
        sep();
        if(button(take(shortBar?36:139),ic::ListRestart,shortBar?"":tr("К таймлайну","Back to tracks"),monitor.session.empty()?Plain:Active,tr("Вернуть воспроизведение аранжировки","Resume arrangement playback"),shortBar?17:13))arrangementReturn();
        if(icon(take(30),ic::Square,tr("Остановить все клипы","Stop all clips")))launch(0,0,true);
    }else{
        auto pick=[&](Tool t,const char* sym,const char* hint){
            if(icon(take(29),sym,hint,tool==t&&!automation)){tool=t;automation=false;}
        };
        pick(Tool::Select,ic::MousePointer2,tr("Выбор и перемещение · 1","Select and move · 1"));
        pick(Tool::Range,ic::ScanLine,tr("Выделить диапазон · 2","Time selection · 2"));
        pick(Tool::Split,ic::Scissors,tr("Разрезать · 3","Razor · 3"));
        if(!mini)pick(Tool::Draw,ic::PencilLine,tr("Нарисовать MIDI-клип · 4","Draw MIDI clip · 4"));
        auto autoButton=take(30);
        if(icon(autoButton,ic::Spline,tr("Автоматизация · A   /   ПКМ — запись","Automation · A   /   Right click to record"),automation,
            writer.settings.mode==WriteMode::Read?0:pal.red))automation=!automation;
        if(context(autoButton))openWriter();
        sep();
        if(icon(take(29),ic::Magnet,tr("Привязка к сетке · G   /   Alt — временно отключить","Snap · G   /   Alt to temporarily disable"),prefs.snap))prefs.snap=!prefs.snap;
        R q=take(70);
        if(select(q,"1/"+std::to_string(grid),tr("Шаг сетки","Grid resolution"))){
            Choices opts;
            for(int i:{1,2,3,4,6,8,12,16,24,32})opts.emplace_back("1/"+std::to_string(i),[this,i]{grid=i;},nullptr,"",grid==i);
            pop(std::move(opts),q,100);
        }
        if(!mini&&icon(take(29),ic::Flag,tr("Добавить маркер · M","Add marker · M")))addMarker(cursor);
        if(!mini&&icon(take(29),ic::ArrowRightToLine,tr("Следовать за курсором","Follow playhead"),prefs.follow&&follow)){
            follow=prefs.follow=!(prefs.follow&&follow);
        }
    }
    float right=r.right();
    auto end=[&](float w){right-=w+2;return R{right,r.cy()-13.5f,w,27};};
    R add=end(shortBar?33:111);
    if(button(add,ic::Plus,shortBar?"":tr("Дорожка","Add track"),Fill,tr("Добавить дорожку","Add track"),shortBar?17:13))pop(menuTrack(),add);
    if(!session){
        right-=8;
        if(icon(end(28),ic::Maximize2,tr("Весь проект · F","Fit project · F"))){navigator.history.save(currentView());fit();}
        if(icon(end(28),ic::ZoomIn,tr("Приблизить · +","Zoom in · +")))zoom(.67f,laneArea.nx(xAt(cursor)));
        if(icon(end(28),ic::ZoomOut,tr("Отдалить · −","Zoom out · −")))zoom(1.5,laneArea.nx(xAt(cursor)));
        if(right-x>106){
            writerBadge(take(98));
        }else if(right-x>36&&writer.settings.mode!=WriteMode::Read)writerBadge(take(33));
        if(right-x>73){
            right-=8;R t=end(62);
            if(button(t,nullptr,prefs.showSeconds?tr("Сек.","Time"):tr("Такты","Bars"),Plain,tr("Единицы линейки","Ruler units"),12,pal.muted))prefs.showSeconds=!prefs.showSeconds;
        }
    }
}
void Studio::empty(R r){
    auto b=r.pad(12,10);
    box(b,pal.graph,7);outline(b,pal.line,7);
    clip(b);
    const bool small=r.h<217;
    const float x=b.cx(),y=b.cy()+(small?-24:1);
    const float waveWidth=std::min(b.w*.31f,320.f);
    if(!small){
        for(int i=-47;i<=47;++i){
            float a=i/47.f,t=1-std::abs(a);
            float h=(.12f+.55f*std::pow(std::cos(i*.31f),2.f)+.32f*std::pow(std::sin(i*.18f),4.f))*t*37;
            C c=blend(pal.mint,pal.accent,(a+1)*.5);
            box({x+a*waveWidth,y-56-h,2,h*2+1},alpha(c,int(35+173*t)),1);
        }
        box({x-25,y-80,52,49},pal.head,12);outline({x-25,y-80,52,49},pal.border,12);
        glyph({x-25,y-80,52,49},ic::FileAudio2,pal.mint,25);
    }
    text({b.x,y-18,b.w,24},tr("Перетащите звук, видео или MIDI","Drop audio, video or MIDI here"),small?17:20,pal.ink,Strong,Center);
    if(r.h>=163)text({b.x,y+12,b.w,19},tr("Из видео автоматически извлечётся звуковая дорожка","Video files are automatically converted to audio"),14,pal.muted,Regular,Center);
    float by=r.h>=163?y+47:y+16;
    float w=std::min(small?143.f:162.f,(b.w-56)/4);
    if(button({x-2*w-15,by,w,33},ic::FolderOpen,tr("Выбрать файлы","Choose files"),Primary,{},13))importFiles();
    if(button({x-w-5,by,w,33},ic::Piano,tr("Создать MIDI","Create MIDI"),Fill,{},13))addTrack(true);
    if(button({x+5,by,w,33},ic::Disc3,tr("Автомикс","AutoMix"),Fill,tr("Свести два трека или сет · F12","Mix a pair or a full set · F12"),13,pal.mint))openDJ();
    if(button({x+w+15,by,w,33},ic::LayoutTemplate,tr("Шаблоны","Templates"),Fill,tr("Шаблоны проектов · Ctrl + Shift + N","Project templates · Ctrl + Shift + N"),13))openTemplates();
    unclip();
}
void Studio::timeline(R r){
    const float side=clamp(r.w*.164f,170.f,212.f),bar=(doc.markers.empty()?27.f:37.f)+(doc.loop?9.f:0.f);
    navigator.visible=overviewOpen(r.h);
    float bottom=navigator.visible?clamp(r.h*.144f,34.f,58.f):12.f;
    laneArea={r.x+side,r.y+bar,r.w-side-10,r.h-bar-bottom};
    const int trackCount=int(doc.tracks.size());
    const int count=trackCount+(automation?1+int(doc.returns.size())+int(doc.groups.size()):0);
    const int visible=std::max(1,int(laneArea.h/laneH));
    R ruler{laneArea.x,r.y,laneArea.w,bar};
    R rows{r.x,laneArea.y,r.w,laneArea.h};
    box(rows,pal.graph);
    box(r.top(bar),pal.head);
    if(!loopGesture(ruler)){
        if(hot(ruler))pointer(ImGuiMouseCursor_ResizeEW);
        if(hit(ruler))dragRange(0,snap(atX(mouse.x)));
        if(context(ruler))addMarker(snap(atX(mouse.x)));
    }
    if(hot(r.top(r.h-bottom))&&wheel&&!drag.key){
        if(ctrl||hot(ruler)){zoom(std::pow(.78,wheel),laneArea.nx(mouse.x));wheel=0;}
        else if(shift){navigator.history.save(currentView(),clock);viewStart=std::max(0.,viewStart-wheel*span*.085);autoFit=follow=false;wheel=0;}
        else if(alt){laneH=clamp(laneH+wheel*6,56.f,210.f);wheel=0;}
    }
    scroll(rows,laneScroll,count,visible);
    text(r.sub(13,0,side-82,bar),fmt(tr("Дорожки  ·  %d","Tracks  ·  %d"),trackCount),12,pal.muted,Strong);
    R nav=r.sub(side-69,(bar-24)*.5f,29,24);
    if(icon(nav,ic::PanelBottom,tr("Обзор проекта · Ctrl + Alt + V    ПКМ — вид","Arrangement overview · Ctrl + Alt + V    Right click for options"),navigator.visible))toggleOverview();
    if(context(nav))overviewMenu(nav);
    R height=r.sub(side-38,(bar-24)*.5f,30,24);
    if(icon(height,ic::ChevronsUpDown,tr("Высота дорожек · Alt + колесо","Track height · Alt + wheel"))){
        Choices options;
        for(int px:{56,68,84,108,140,186})options.emplace_back(fmt("%d px",px),[this,px]{laneH=px;},nullptr,"",px==int(laneH));
        pop(std::move(options),height,116);
    }
    R gridArea=ruler;gridArea.h+=laneArea.h;
    clip(gridArea);
    double q0=doc.quarter(viewStart),q1=doc.quarter(viewStart+span);
    float previous=ruler.x-95,lastLine=ruler.x-14;
    musicalGrid(doc,q0,q1,4./grid,laneArea.w,[&](double q,const BarPosition& pos,bool start,bool beat){
        auto x=std::round(xAt(doc.seconds(q)));
        if(start||x-lastLine>=5){
            line(x,laneArea.y-3,x,laneArea.bottom(),start?pal.border:beat?pal.line:pal.control);
            lastLine=x;
        }
        if(prefs.showSeconds||(!start&&(!beat||pos.meter.unit()*laneArea.w/(q1-q0)<52))||x-previous<53)return;
        auto label=pos.text(q);
        line(x,ruler.bottom()-7,x,ruler.bottom(),start?pal.muted:pal.faint);
        text({x+5,ruler.bottom()-20,82,17},label,11.5f,start?pal.text:pal.muted,Mono);
        previous=x+std::max(0.f,width(label,11.5f,Mono)-36);
    });
    if(prefs.showSeconds){
        double tick=step125(73*span/laneArea.w);
        for(double t=std::ceil(viewStart/tick)*tick;t<viewStart+span;t+=tick){
            auto x=std::round(xAt(t));
            line(x,ruler.bottom()-7,x,ruler.bottom(),pal.faint);
            text({x+5,ruler.bottom()-20,82,17},tick<1?timecode(t):timecode(t,false),11.5f,pal.muted,Mono);
        }
    }
    if(doc.tempoMap){
        float edge=ruler.x-60;
        auto& map=*doc.tempoMap;
        for(auto i=map.indexTime(viewStart);i<map.parts.size();++i){
            auto& p=map.parts[i];
            if(p.time>=viewStart+span)break;
            if(p.time<viewStart)continue;
            float x=std::round(xAt(p.time));
            if(x<edge+4)continue;
            bool sig=map.marks[i].meter.valid();
            C col=sig?pal.gold:pal.mint;
            box({x-1,ruler.bottom()-6,3,7},col,1);
            line(x,laneArea.y,x,laneArea.bottom(),alpha(col,sig?69:33));
            R node{x-4,ruler.bottom()-13,10,13};
            if(hot(node)){
                hint(node,p.meter.text()+fmt("    %.2f BPM",p.bpm)+tr("   ·   Карта темпа","   ·   Tempo map"));
                if(dbl&&!active(608)){openTempoMap(int(i));motion={};drag={};}
            }
            edge=x;
        }
    }
    if(doc.loop)paintLoop(ruler);
    for(int i=0;i<int(doc.markers.size());++i){
        auto& m=doc.markers[i];float x=xAt(m.time);
        R marker{x+3,r.y+1+(doc.loop?9:0),std::min(134.f,width(m.title,11)+24),15};
        box(marker,alpha(pal.gold,28),3);glyph(marker.left(17),ic::Flag,pal.gold,11);
        text(marker.sub(18,0,marker.w-19,15),m.title,11,pal.gold,Strong);
        if(hit(marker)&&!active(608)){drag={};motion={};seek(m.time);}
        if(hot(marker)&&dbl&&!active(608))editMarker(i);
        line(x,r.y,x,laneArea.bottom(),alpha(pal.gold,85));
    }
    unclip();
    clip(rows);
    for(int i=laneScroll;i<count;++i){
        float y=rows.y+(i-laneScroll)*laneH;
        if(y>=rows.bottom())break;
        R body{laneArea.x,y,laneArea.w,laneH};
        if(i<trackCount){
            auto& trk=doc.tracks[i];
            trackHeader({r.x,y,side,laneH},trk,i);
            lane(body,trk,i);
        }else{
            int group=i-trackCount-1-int(doc.returns.size());
            Bus& b=group>=0?doc.groups[group]:i==trackCount?doc.master:doc.returns[i-trackCount-1];
            R head{r.x,y,side,laneH};
            C color=group>=0?colors[(group+3)%8]:i==trackCount?pal.mint:pal.accent;
            box(head,pal.head);box(head.left(3),color);
            glyph(head.left(46),group>=0?ic::FolderTree:i==trackCount?ic::AudioLines:ic::CornerDownRight,color,18);
            text(head.sub(47,0,side-54,laneH),b.name,14,color,Strong);
            if(hit(head))focusBus(b.id,true);
            if(context(head))chooseAutomation(head,b);
            clip(body);drawAutomation(body,b);unclip();
        }
        box({r.x,body.bottom()-1,r.w,1},pal.base);
    }
    if(count-laneScroll<visible+1){
        R add{r.x+8,rows.y+(count-laneScroll)*laneH+7,side-16,28};
        if(button(add,ic::Plus,tr("Аудиодорожка","Audio track"),Plain,{},12,pal.muted))defer([this]{addTrack(false);});
    }
    unclip();
    clip(laneArea);
    if(edit.range()){
        float l=xAt(edit.a),r=xAt(edit.b);
        auto rows=rowsFor(doc,edit);
        // Bounds follow the selected track IDs when reordered.
        auto drawSpan=[&](R sel){
            if(sel.bottom()<=laneArea.y||sel.y>=laneArea.bottom())return;
            box(sel,alpha(pal.accent,28));box(sel.left(1),pal.accent);box(sel.end(1),pal.accent);
        };
        if(edit.allRows)drawSpan({l,laneArea.y,r-l,laneArea.h});
        else for(int i=rows.first;i<=rows.last;++i)if(rows.contains(i))drawSpan({l,laneArea.y+(i-laneScroll)*laneH,r-l,laneH});
    }
    if(hot(laneArea)&&tool==Tool::Split)box({xAt(snap(atX(mouse.x))),laneArea.y,1,laneArea.h},pal.red);
    unclip();
    float playhead=std::round(xAt(cursor));
    if(playhead>=laneArea.x&&playhead<=laneArea.right()){
        box({playhead-1,r.y+5,3,laneArea.bottom()-r.y-5},alpha(pal.shadow,95));
        box({playhead,r.y+5,1.3f,laneArea.bottom()-r.y-5},pal.ink);
        dl->AddTriangleFilled({playhead-5,r.y+1},{playhead+6,r.y+1},{playhead+.5f,r.y+9},pal.ink);
    }
    scrollbar(rows.end(7).pad(1,2),laneScroll,count,visible);
    if(navigator.visible){overview(r.foot(bottom),side);handleMotion();return;}
    R barRect{laneArea.x,laneArea.bottom()+3,laneArea.w,6};
    auto total=std::max({span,doc.duration()*1.04,viewStart+span});
    float width=clamp(float(span/total)*barRect.w,18.f,barRect.w);
    float px=total>span?float(viewStart/(total-span))*(barRect.w-width):0;
    box(barRect,pal.graph,3);box(barRect.left(width).shift(px),hot(barRect)?pal.muted:pal.border,3);
    if(hit(barRect)){navigator.history.save(currentView());startDrag(607,viewStart);}
    if(active(607)&&down){viewStart=clamp(drag.value+double(mouse.x-drag.from.x)*(total-span)/std::max(1.f,barRect.w-width),0.,total-span);autoFit=follow=false;}
    handleMotion();
}
void Studio::trackHeader(R r,Track& t,int index){
    bool selected=t.id==edit.track;
    auto color=colors[t.color%8];
    box(r,selected?blend(pal.head,color,.08f):pal.head);
    box(r.left(3),color);
    float y=r.cy()-24;
    if(r.h>=75)y-=5;
    R title{r.x+11,y,r.w-42,21};
    text(title.left(23),fmt("%02d",index+1),12,color,Mono);
    auto* peers=doc.linkFor(t.id);
    float reserve=t.output?20.f:0.f;
    if(peers){
        auto badge=title.sub(title.w-reserve-28,0,26,21);
        auto tone=peers->enabled?colors[(peers->index-1)%8]:pal.faint;
        box(badge,alpha(tone,hot(badge)?59:27),4);
        glyph(badge,peers->enabled?ic::Link2:ic::Link2Off,tone,15);
        if(hot(badge)){
            pointer();hint(badge,peers->name+fmt(tr(" · дорожек %d. Alt + щелчок — пауза связи"," · %d tracks. Alt + click to pause or resume"),int(peers->tracks.size())));
            if(hit(badge)){
                if(alt)pauseLinks(peers->index);else openLinks(t.id);
                return;
            }
        }
        reserve+=29;
        if(peers->enabled&&peers->contains(edit.track))box(r.left(5).end(2),tone);
    }
    text(title.sub(25,0,title.w-reserve-26,21),t.name,14,pal.ink,Strong);
    if(auto* g=doc.group(t.output)){
        R linked=title.end(19);
        glyph(linked,ic::FolderTree,pal.gold,14);
        if(hot(linked)){hint(linked,g->name);pointer();}
        if(hit(linked)){openRoutes(g->id);return;}
    }
    hint(title,t.name);
    if(hit(title)){
        edit.clear();edit.track=t.id;edit.clip=t.clips.empty()?0:t.clips.front().id;
        focusBus(t.id);if(dbl)prompt(tr("Имя дорожки","Track name"),t.name,[this,id=t.id](string s){editTrack(id,tr("Имя дорожки","Track name"),[&](Track& a){a.name=s;});});
    }
    if(icon({r.right()-31,y,26,21},t.frozen?ic::Snowflake:ic::Ellipsis,tr("Действия с дорожкой","Track actions"),false,t.frozen?pal.blue:pal.muted))trackMenu(t.id,mouse);
    if(context(r))trackMenu(t.id,mouse);
    float x=r.x+11;
    auto flag=[&](const char* title,const char* tip,bool& value,C col){
        R b{x,y+25,24,21};
        if(button(b,nullptr,title,value?Active:Fill,tip,12,value?col:pal.muted)){
            rememberChange(tip);value=!value;
        }
        x+=27;
    };
    flag("M",tr("Заглушить","Mute"),t.mute,pal.red);
    flag("S",tr("Соло","Solo"),t.solo,pal.gold);
    bool armed=monitor.armed==t.id;
    if(icon({x,y+25,23,21},ic::CircleDot,tr("Подготовить дорожку к записи","Arm track"),armed,armed?pal.red:pal.muted,14))arm(t.id);
    x+=27;
    R value{x,y+25,r.right()-x-10,21};
    field(value,t.volume,volumeParam(),true,{},selected?color:pal.text);
    if(r.h>=75){
        R bar{r.x+12,y+54,r.w-23,4};
        box(bar,pal.graph,2);
        auto it=meters.channels.find(t.id);
        if(it!=meters.channels.end())box(bar.left(bar.w*clamp((it->second+60)/60,0.f,1.f)),color,2);
    }
}
}

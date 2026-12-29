#include "studio.hpp"
namespace ml::ui {
void Studio::scanLog(R r){
    auto& ui=pluginDesk;auto& cache=prefs.pluginCache;
    auto tools=r.sub(0,40,r.w,30);
    vector<string> filters{tr("Все модули","All modules"),tr("Ошибки","Errors"),tr("Исключённые","Excluded"),tr("Отдельные файлы","Added files"),"VST3","VST2"};
    R filter=tools.left(178);
    if(select(filter,filters[ui.filter]))options(filter,filters,ui.filter,[this](int n){pluginDesk.filter=n;pluginDesk.offset=0;});
    auto searchBox=tools.end(tools.w-186);
    if(entry(searchBox,"##module_search",ui.query,sizeof ui.query,tr("Поиск по пути или ошибке…","Find a path or error…"),false))ui.offset=0;
    vector<std::pair<const Path*,const plug::ProbeRecord*>> rows;
    int errors=0,ignored=0;
    for(auto& [file,d]:cache.records){
        bool failed=!d.error.empty()&&!d.ignored;
        errors+=failed;ignored+=d.ignored;
        if((ui.filter==1&&!failed)||(ui.filter==2&&!d.ignored)||(ui.filter==3&&!d.pinned))continue;
        if(ui.filter>=4&&((ext(file)==".vst3")!=(ui.filter==4)))continue;
        if(ui.query[0]&&!SDL_strcasestr(utf8(file).c_str(),ui.query)&&!SDL_strcasestr(d.error.c_str(),ui.query))continue;
        rows.emplace_back(&file,&d);
    }
    auto list=r.sub(0,81,r.w,269);
    box(list,pal.graph,7);outline(list,pal.line,7);
    int total=int(rows.size());
    if(!total){
        glyph({list.cx()-20,list.cy()-47,40,40},ic::ScanLine,pal.muted,26);
        text(list.shift(0,10),cache.records.empty()?tr("Выполните поиск на соседней вкладке","Run a scan to fill this view"):
            tr("Нет подходящих модулей","No matching modules"),14,pal.text,Strong,Center);
    }
    scroll(list,ui.offset,total,6);
    for(int i=ui.offset;i<std::min(total,ui.offset+6);++i){
        auto& file=*rows[i].first;auto& d=*rows[i].second;
        auto y=list.sub(6,5+(i-ui.offset)*43,list.w-21,42);
        bool failed=!d.error.empty()&&!d.ignored;
        if(hot(y))box(y,pal.head,5);
        auto shade=d.ignored?pal.faint:failed?pal.gold:pal.mint;
        glyph(y.left(32),d.ignored?ic::Ban:failed?ic::CircleAlert:d.pinned?ic::Pin:ic::Check,shade,16);
        auto name=y.sub(36,2,y.w-142,20);
        auto title=utf8(file.filename());
        auto where=utf8(file);
        text(name,title,13,d.ignored?pal.muted:pal.ink,Strong);
        string sub=d.ignored?tr("Исключён из каталога","Excluded from the catalogue"):failed?d.error:utf8(file.parent_path());
        text(name.shift(0,18),sub,11.5f,failed?pal.gold:pal.muted);
        hint(y.left(y.w-109),failed?where+"\n"+d.error:where);
        auto actions=y.end(99).pad(0,5);
        if(icon(actions.left(31),ic::Copy,tr("Копировать путь","Copy path"))){
            SDL_SetClipboardText(where.c_str());ui.notice=tr("Путь скопирован","Path copied");
        }
        if(!d.ignored&&icon(actions.sub(34,0,31,32),ic::RefreshCw,tr("Проверить заново","Rescan module"))){
            scan({file},true);return;
        }
        if(icon(actions.end(31),d.ignored?ic::Power:ic::Ban,d.ignored?
           tr("Включить и проверить","Enable and rescan"):tr("Исключить весь модуль, не удаляя файл","Exclude this entire module and keep its file"),false,d.ignored?pal.mint:pal.muted)){
            ignorePlugin(file,!d.ignored);return;
        }
    }
    scrollbar(list.end(5).shift(-2),ui.offset,total,6);
    text(r.sub(0,354,r.w,29),ui.notice.empty()?
        tr("Исключение не меняет открытые экземпляры и файлы.","Excluding a module leaves its files and open instances untouched."):ui.notice,12,pal.muted);
    auto footer=r.foot(32);
    text(footer.left(footer.w-190),fmt(tr("В списке %d    ·    Ошибок %d    ·    Исключено %d","Listed %d    ·    Errors %d    ·    Excluded %d"),
        total,errors,ignored),12.2f,pal.text,Strong);
    if(button(footer.end(185),ic::RefreshCw,tr("Повторить ошибки","Retry failed scans"),errors?Active:Disabled,{},12)&&errors)
        scan({},false,plug::Refresh::Retry);
}
}

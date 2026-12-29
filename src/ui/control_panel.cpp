#include "control_state.hpp"
namespace ml::ui {
void Studio::controlPanel(R r){
    if(!controller){close();return;}
    using Access=ctl::Access;
    auto& c=*controller;
    auto left=r.left(293),right=r.end(r.w-319);
    line(left.right()+13,r.y,left.right()+13,r.bottom()-56,pal.line);
    auto marker=left.top(33);
    text(marker.left(160),tr("Локальный доступ","Local access"),15.5f,pal.ink,Strong);
    const auto enabled=c.access!=Access::Off;
    auto status=marker.end(110).pad(0,4);
    C statusColor=enabled?pal.mint:pal.muted;
    box(status,alpha(statusColor,20),12);
    circ(status.x+13,status.cy(),3.4f,statusColor);
    text(status.end(92),enabled?tr("Включён","Enabled"):tr("Отключён","Disabled"),12.6f,statusColor,Strong,Center);
    struct Level{Text name,info;const char* symbol;C color;};
    Level modes[]={
        {{"Отключить","Off"},{"Только ручной запуск сценариев","Only run scripts here"},ic::Unplug,pal.text},
        {{"Чтение","Read"},{"Структура проекта и анализ","Project structure and analysis"},ic::Eye,pal.blue},
        {{"Правки","Edit"},{"Чтение, монтаж и воспроизведение","Read, edit and play"},ic::Pencil,pal.mint},
        {{"Правки и файлы","Edit and files"},{"Импорт, экспорт и копии проекта","Import, export and project copies"},ic::FolderOpen,pal.gold}
    };
    for(int i=0;i<4;++i){
        auto& m=modes[i];
        auto area=left.sub(0,46+66*i,left.w,59);
        bool selected=int(c.access)==i;
        box(area,selected?blend(pal.graph,m.color,.09f):hot(area)?pal.control:pal.head,7);
        if(selected||hot(area))outline(area,selected?alpha(m.color,156):pal.border,7);
        glyph(area.left(46),m.symbol,selected?m.color:pal.muted,18);
        text(area.sub(46,8,212,21),m.name.get(),14.2f,selected?m.color:pal.ink,Strong);
        text(area.sub(46,31,242,19),m.info.get(),12.4f,pal.muted);
        circ(area.right()-20,area.y+19,6.6f,selected?m.color:pal.border,1.4f);
        if(selected)circ(area.right()-20,area.y+19,3.8f,m.color);
        if(hot(area))pointer();
        if(hit(area)){
            try{c.updateAccess(Access(i));}
            catch(const std::exception& e){c.detail=e.what();c.success=false;message(c.detail,true,6);}
        }
    }
    text(left.sub(0,318,left.w,22),tr("Папка обмена","Exchange folder"),13.4f,pal.text,Strong);
    auto folder=left.sub(0,346,left.w,33);
    if(button(folder.left(212),ic::FolderOpen,utf8(c.folder.filename()),Fill,utf8(c.folder))){
        c.setFolder(c.folder);
        if(!SDL_OpenURL(fileUrl(c.folder).c_str()))message(SDL_GetError(),true);
    }
    if(icon(folder.end(73).left(33),ic::Copy,tr("Копировать путь","Copy path"))){
        SDL_SetClipboardText(utf8(c.folder).c_str());message(tr("Путь скопирован","Path copied"));
    }
    if(icon(folder.end(33),ic::Ellipsis,tr("Выбрать папку","Choose folder"))){
        choose(Pick::Folder,"","",c.folder,false,[this](Files files){if(controller)controller->setFolder(files.front());});
    }
    auto guard=left.sub(0,395,left.w,62);
    glyph(guard.left(27).top(23),ic::ShieldCheck,pal.muted,16);
    paragraph(guard.end(260),tr("Доступ для локальных программ в вашей учётной записи. Сбрасывается при смене проекта или выходе.",
        "Available to local programs under your account. Access ends when you change projects or quit."),12.8f,pal.muted);
    auto bar=right.top(34);
    const Text title[]={{"Подключение","Connection"},{"Сценарий","Script"},{"Журнал","Activity"},{"Сравнить A/B","Review A/B"}};
    const char* symbols[]={ic::Cable,ic::Braces,ic::History,ic::AudioLines};
    float step=bar.w/4;
    for(int i=0;i<4;++i){
        auto part=bar.sub(i*step,0,step,34);
        if(tab(part,symbols[i],title[i].get(),c.tab==i)){
            if(c.tab==3&&i!=3)c.stopReview();
            c.tab=i;c.selected.clear();
        }
        if(i==3&&c.draft.outcome&&c.tab!=3)circ(part.right()-9,part.y+9,3,pal.mint);
    }
    box(bar.foot(1),pal.line);
    auto page=right.sub(0,50,right.w,408);
    auto copy=[&](string value){
        if(!SDL_SetClipboardText(value.c_str()))throw Error(SDL_GetError());
        message(tr("Скопировано","Copied"));
    };
    if(c.tab==3)c.reviewPanel(page);
    else if(c.tab==0){
        auto strip=page.top(77);
        box(strip,pal.graph,7);
        const char* icons[]={ic::Bot,ic::SquareTerminal,ic::AudioLines};
        const char* names[]={tr("ИИ или скрипт","Agent or script"),"MasterLabCtl","MasterLab"};
        C tints[]={pal.accent,pal.blue,enabled?pal.mint:pal.muted};
        for(int i=0;i<3;++i){
            auto place=strip.sub(i*214+14,4,159,68);
            auto color=tints[i];
            circ(place.cx(),place.y+21,17,alpha(color,22));
            glyph(place.top(42),icons[i],color,19);
            text(place.foot(26),names[i],13.5f,i==1?pal.ink:pal.text,Strong,Center);
            if(i<2){
                auto link=strip.sub(169+i*214,18,65,41);
                for(int k=0;k<8;++k)circ(link.x+8*k,link.cy(),1.42f,enabled?blend(tints[i],tints[i+1],k/7.f):pal.border);
                glyph(link.end(14),ic::ChevronRight,enabled?pal.mint:pal.faint,16);
            }
        }
        auto step=[&](int n,float y,const char* heading,const char* description){
            auto section=page.sub(0,y,page.w,73);
            auto color=n==1&&!enabled?pal.gold:pal.mint;
            circ(section.x+13,section.y+13,12,alpha(color,25));
            text(section.top(26).left(26),std::to_string(n),13,color,Mono,Center);
            text(section.sub(37,0,page.w-39,25),heading,15.2f,pal.ink,Strong);
            paragraph(section.sub(37,28,page.w-43,45),description,13.4f,pal.muted);
        };
        step(1,93,tr("Выберите доступ слева","Choose an access level on the left"),
             tr("Для анализа достаточно чтения. Для сведения выберите «Правки». Разрешите файлы, если нужно получить готовый микс или копию проекта.",
                "Read allows analysis. Choose Edit for mixing. Allow files when you need an audio export or a new project copy."));
        step(2,171,tr("Подключите помощника","Connect your assistant"),
             tr("В чате с доступом к этому компьютеру передайте команду проверки. Если клиент поддерживает MCP, скопируйте настройки сервера.",
                "Give the status command to an assistant with computer access. For MCP clients, copy the server configuration."));
        auto buttons=page.sub(37,243,page.w-37,34);
        if(button(buttons.left(282),ic::Terminal,tr("Копировать команду","Copy status command"),Fill,c.config(false)))copy(c.config(false));
        if(button(buttons.end(286),ic::Braces,tr("Настройки MCP","Copy MCP configuration"),Active,"MasterLabCtl --mcp"))copy(c.config(true));
        step(3,299,tr("Проверьте результат","Review the result"),
             tr("Попросите подготовить вариант для A/B. Прослушайте оба и примите или отклоните предложение. Ctrl + Z отменяет сразу всю серию правок.",
                "Ask the assistant to stage an A/B comparison. Listen to both versions and accept or discard the proposal. Ctrl + Z undoes one entire edit."));
        auto link=page.foot(34);
        if(button(link.left(300),ic::MessageSquareText,tr("Задание для помощника","Copy assistant prompt"),Subtle,
            tr("Скопировать инструкцию для чата. Допишите задачу своими словами.","Copy a chat message. Append your task in your own words."))){
            auto prompt=string(tr("Подключись к открытому проекту MasterLab на этом компьютере. Команда для проверки подключения",
                                  "Connect to the open MasterLab project on this computer. Check the connection with"))+"\n"+c.config(false)+"\n";
            prompt+=tr("Для списка команд используй describe, для обзора каналов, клипов и эффектов inspect session. Сначала изучи проект и его версию. Если задача требует правок, подготовь stage для предварительного сравнения A/B. Дождись итога с --wait. Оставь принятие варианта и запуск звука мне.\n\nМоя задача — ",
                "Use describe for commands and inspect session for channels, clips and devices. Check the project and its version first. For edits, use stage to prepare an A/B comparison. Use --wait for the result. Leave playback and approval to me.\n\nMy task is ");
            copy(prompt);
        }
        if(button(link.end(278),ic::ListChecks,tr("Скопировать справку API","Copy API reference"),Subtle))
            copy(ctl::encode(ctl::language(),2));
    }else if(c.tab==1){
        auto head=page.top(31);
        auto pick=head.left(293);
        vector<string> names={tr("Мягкая коррекция EQ","Gentle EQ"),tr("Мастер A и B · слоты 1 и 2","Master A and B · slots 1 and 2"),
            tr("Автомикс A.wav и B.wav","AutoMix A.wav and B.wav"),tr("Огибающая уровня","Volume envelope"),
            tr("Параллельная компрессия","Parallel compression"),
            tr("Голос и минус · Demucs","Vocals and backing · Demucs"),
            tr("Убрать гул 50 Гц","Reduce 50 Hz hum"),
            tr("Клип на 16 пэдов","Clip to 16 pads"),
            tr("Аудио в MIDI","Audio to MIDI"),
            tr("Согласовать две дорожки","Align two tracks"),
            tr("Метаданные альбома","Album metadata"),
            tr("Голос приглушает фон","Voice ducks the backing"),
            tr("Ускорение и смена размера","Tempo ramp and signature change"),
            tr("Пульсация аудиоклипа","Audio clip pulse"),tr("Смягчить резонансы","Soften resonances"),
            tr("Сдвиг и переход · 150 мс","Slide crossfade · 150 ms"),
            tr("Связать с тихой копией","Link to a muted copy"),
            tr("Тембр и нажим нот · MPE","Note slide and pressure · MPE"),
            tr("Компрессия на возврате","Return compression"),
            tr("Выравнивание вокала","Vocal gain riding"),
            tr("Паттерн на 8 ударных","Eight drum rows"),
            tr("Баланс каналов","Balance channels"),
            tr("Две зоны из клипа","Two layers from a clip")};
        if(select(pick,c.preset<0?tr("Свой сценарий","Custom script"):names[c.preset]))options(pick,names,c.preset,[this](int i){controller->sample(i);});
        if(button(head.end(312).left(118),ic::FolderOpen,tr("Открыть","Open"),Fill)){
            choose(Pick::Open,"MasterLab JSON","json",c.folder,false,[this](Files list){
                if(controller)controller->setScript(readText(list.front(),262144));
            });
        }
        if(button(head.end(185).left(118),ic::Save,tr("Сохранить","Save"),Fill)){
            choose(Pick::Save,"MasterLab JSON","json",c.folder/"Script.json",false,[this](Files list){
                if(controller)saveText(list.front(),controller->editor.data());
            });
        }
        if(icon(head.end(52),ic::Copy,tr("Скопировать сценарий","Copy script")))copy(c.editor.data());
        auto editBox=page.sub(0,42,page.w,235);
        if(codeBox(editBox,fmt("##script%d",c.generation).c_str(),c.editor.data(),c.editor.size())){
            c.lastCheck.clear();c.preset=-1;c.detail.clear();
        }
        auto mode=page.sub(0,285,page.w,30);
        text(mode.left(310),tr("JSON   ·   Массив операций   ·   UTF-8","JSON   ·   Array of operations   ·   UTF-8"),12.5f,pal.muted,Mono);
        if(c.access==Access::Files)text(mode.end(258),tr("Папка обмена подключена","Exchange folder enabled"),13,pal.gold,Strong,Right);
        else if(toggle(mode.end(263),tr("Файлы для ручного запуска","File access for local scripts"),c.localFiles,
            tr("Использовать папку обмена без внешнего доступа","Use the exchange folder without opening external access"))&&c.localFiles){
            try{c.setFolder(c.folder);}catch(...){c.localFiles=false;throw;}
        }
        auto result=page.sub(0,321,page.w,38);box(result,pal.graph,6);
        text(result.pad(10,0),c.detail.empty()?tr("Проверка и измерение не меняют проект.","Check and Measure leave your project unchanged."):c.detail,
            13,c.detail.empty()?pal.muted:c.success?pal.mint:pal.red);
        if(!c.detail.empty())hint(result,c.detail);
        auto row=page.foot(37);
        if(button(row.left(128),ic::ListChecks,tr("Проверить","Check"),Fill))c.runEditor("check");
        if(button(row.sub(136,0,135,37),ic::Activity,tr("Измерить","Measure"),Active,tr("Измерить результат до применения","Measure the candidate mix before applying")))c.runEditor("measure");
        if(button(row.sub(279,0,157,37),ic::AudioLines,tr("Сравнить A/B","Review A/B"),Active,
            tr("Подготовить прослушивание без правок. При выделении сравнить до 120 с, иначе первые 30 с.","Preview changes without applying. Use up to 120 s of a selection or the first 30 s.")))c.runEditor("stage");
        if(button(row.end(171),ic::Check,tr("Применить","Apply"),Primary,tr("Одна запись в истории","One undo step")))c.runEditor("apply");
    }else{
        auto head=page.top(32);
        text(head.left(312),tr("Последние запросы","Recent requests"),15.5f,pal.ink,Strong);
        if(button(head.end(147),ic::ListX,tr("Очистить","Clear"),Fill)){
            c.events.clear();c.clearResults();c.scroll=0;c.detail.clear();
        }
        auto list=page.sub(0,45,page.w,358);
        scroll(list,c.scroll,int(c.events.size()),8);
        if(c.events.empty()){
            box(list,pal.graph,7);glyph(list.top(158).foot(61),ic::History,pal.faint,30);
            text(list.sub(0,166,list.w,27),tr("Запросов пока нет","No requests yet"),16,pal.ink,Strong,Center);
            text(list.sub(0,196,list.w,28),tr("Здесь появятся обращения к открытому проекту.","Requests to this project will appear here."),13.5f,pal.muted,Regular,Center);
        }
        for(int i=c.scroll;i<std::min(int(c.events.size()),c.scroll+8);++i){
            auto& e=c.events[i];auto row=list.sub(0,45*(i-c.scroll),list.w-12,41);
            auto col=e.status<0?pal.red:e.status>0?pal.mint:pal.gold;
            box(row,hot(row)?pal.control:pal.graph,5);
            glyph(row.left(34),e.status<0?ic::CircleAlert:e.status>0?ic::Check:ic::Timer,col,15);
            text(row.sub(36,0,161,row.h),e.name,13.4f,pal.text,Strong);
            text(row.sub(198,0,356,row.h),e.detail,12.9f,e.status<0?pal.red:pal.muted);
            hint(row,e.detail);
            if(!e.id.empty()&&e.status&&icon(row.end(39),ic::Copy,tr("Копировать ответ JSON","Copy JSON result")))c.showResult(e.id);
        }
    }
    auto foot=r.foot(37);
    line(r.x,foot.y-10,r.right(),foot.y-10,pal.line);
    if(button(foot.left(192),ic::Unplug,tr("Отключить доступ","Disconnect"),enabled?Fill:Disabled))c.updateAccess(Access::Off);
    if(button(foot.sub(202,0,205,foot.h),ic::Clipboard,tr("Последний ответ","Copy latest result"),c.latest.empty()?Disabled:Fill))c.showResult(c.latest);
    text(foot.sub(430,0,290,foot.h),"Ctrl + Shift + Y    ·    MCP / JSON",12.5f,pal.muted,Mono);
    if(button(foot.end(161),ic::Check,tr("Готово","Done"),Primary))close();
}
}

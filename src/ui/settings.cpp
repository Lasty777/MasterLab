#include "studio.hpp"
namespace ml::ui {
void Studio::settingsPanel(R r){
    const struct {const char* sym;Text title;} sections[]={
        {ic::Monitor,{"Интерфейс","Interface"}},{ic::Headphones,{"Аудио","Audio"}},
        {ic::Plug,{"Плагины VST","VST plug-ins"}},{ic::HardDrive,{"Файлы","Files"}},{ic::Upload,{"Экспорт","Export"}},{ic::Piano,{"MIDI","MIDI"}},
        {ic::Ear,{"Мониторинг","Monitoring"}},{ic::Gauge,{"Графика","Graphics"}}};
    auto foot=r.foot(34);
    R main=r.top(r.h-56);
    R pane=main.end(main.w-210);
    R side=main.left(179);
    for(int i=0;i<int(std::size(sections));++i){
        R row=side.sub(0,i*44,side.w,38);
        bool on=i==settingsPage;
        if(on||hot(row))box(row,on?blend(pal.panel,pal.accent,.15f):pal.control,6);
        glyph(row.left(44),sections[i].sym,on?pal.accent:pal.muted,18);
        text(row.sub(46,0,row.w-52,row.h),sections[i].title.get(),14,on?pal.accent:pal.text,Strong);
        if(hot(row))pointer();
        if(hit(row)){settingsPage=i;calibration={};}
    }
    text(side.foot(20),"MasterLab  2.0",12,pal.faint,Mono);
    box({side.right()+15,side.y,1,side.h},pal.line);
    box({r.x,foot.y-12,r.w,1},pal.line);
    text(foot.left(foot.w-176),tr("Настройки сохраняются на этом устройстве","Preferences are saved on this device"),13,pal.muted);
    if(button(foot.end(140),ic::Check,tr("Готово","Done"),Primary,{},14)){close();return;}
    if(settingsPage==2){pluginsPanel(pane);return;}
    if(settingsPage==5){midiSettings(pane);return;}
    if(settingsPage==6){roomSettings(pane);return;}
    if(settingsPage==7){graphicsSettings(pane);return;}
    float y=pane.y;
    auto row=[&](float h=43.f){R b{pane.x,y,pane.w,h};y+=h;return b;};
    auto section=[&](const char* s){text(row(31),s,15,pal.ink,Strong);};
    auto note=[&](string_view s){paragraph(row(42).shift(0,6),s,13.7f,pal.muted);};
    auto fieldR=[&](const char* title,float w){
        R a=row();text(a.left(a.w-w-10),title,14,pal.text);
        return a.end(w).pad(0,6);
    };
    auto list=[&](const char* label,int& v,vector<int> values,string suffix,float w=188.f){
        auto b=fieldR(label,w);
        if(select(b,std::to_string(v)+suffix)){
            Choices rows;
            for(int n:values)rows.emplace_back(std::to_string(n)+suffix,[&v,n]{v=n;},nullptr,"",n==v);
            pop(std::move(rows),b);
        }
    };
    auto flag=[&](const char* title,bool& value,string_view tip={}){
        return toggle(row(39),title,value,tip);
    };
    auto directory=[&](const char* title,Path& folder){
        auto a=fieldR(title,347);
        R b=a.left(a.w-37);
        if(button(b,ic::FolderOpen,folder.empty()?tr("Выбрать папку","Choose folder"):utf8(folder),Fill,utf8(folder),13)){
            choose(Pick::Folder,"","",folder,false,[&folder](Files files){folder=files.front();});
        }
        if(icon(a.end(30),ic::X,tr("Очистить","Clear")))folder.clear();
    };
    switch(settingsPage){
    case 0:{
        section(tr("Язык и внешний вид","Language and appearance"));
        auto b=fieldR(tr("Язык","Language"),234);
        if(button(b.left(115),nullptr,"Русский",!english?Active:Fill))prefs.english=english=false;
        if(button(b.end(115),nullptr,"English",english?Active:Fill))prefs.english=english=true;
        const vector<string> names{tr("Графит","Graphite"),tr("Студия","Studio"),tr("Полночь","Midnight"),tr("Высокий контраст","High contrast")};
        auto style=fieldR(tr("Цветовая схема","Color theme"),234);
        if(select(style,names[prefs.theme]))options(style,names,prefs.theme,[this](int i){prefs.theme=i;});
        list(tr("Масштаб интерфейса","Interface scale"),prefs.scale,{75,85,90,95,100,105,110,115,125,135,150,175},"%",234);
        list(tr("Частота обновления","Display refresh rate"),prefs.fps,{20,24,30,45,50,60,75,90,120,144,165,180,240}," FPS",234);
        flag(tr("Экономичный режим","Low power mode"),prefs.eco);
        note(tr("В экономичном режиме интерфейс ограничен 30 кадрами в секунду, а спектр обновляется реже. Качество аудио не меняется.",
             "Low power mode caps the interface at 30 FPS and updates the spectrum less often. Audio quality stays the same."));
        flag(tr("Цветные волновые формы","Color waveforms by high-frequency content"),prefs.colors);
        flag(tr("Следовать за курсором воспроизведения","Follow the playhead"),prefs.follow);follow=prefs.follow;
        flag(tr("Подсказки при наведении","Show hover hints"),prefs.showHints);
    }break;
    case 1:audioSettings(pane);break;
    case 3:{
        section(tr("Библиотека и хранение","Library and storage"));
        directory(tr("Библиотека","Media library"),prefs.mediaPath);
        directory(tr("Экспорт","Export folder"),prefs.renderPath);
        flag(tr("Автоматически извлекать аудио из видео","Extract audio from imported video"),prefs.videoImport);
        flag(tr("Восстановление после сбоя","Keep a recovery copy"),prefs.autosave);
        list(tr("Интервал автосохранения","Recovery interval"),prefs.historyMinutes,{1,2,3,5,10,15,30},tr(" мин"," min"));
        flag(tr("Спрашивать о сохранении изменений","Confirm unsaved changes"),prefs.confirmExit);
        note(tr("Проект ссылается на исходные файлы. Для переноса используйте команду «Собрать проект с медиа» в меню «Файл».",
             "Projects refer to original files. Use Collect project and media in the File menu to move a project."));
        auto data=row(45);
        text(data.left(151),tr("Данные студии","Studio data"),14,pal.text);
        text(data.end(data.w-159),utf8(paths.data),13,pal.muted,Regular,Right);hint(data,utf8(paths.data));
        auto last=row(35);
        if(button(last.left(240),ic::History,tr("История проектов…","Project history…"),Fill)){close();openArchive();return;}
        if(button(last.end(200),ic::Clipboard,tr("Копировать путь","Copy path"),Fill))SDL_SetClipboardText(utf8(paths.data).c_str());
    }break;
    case 4:{
        section(tr("По умолчанию для новых проектов","Defaults for new projects"));
        auto formatBox=fieldR(tr("Формат рендера","Render format"),276);
        if(select(formatBox,formats[prefs.format].name)){
            vector<string> labels;for(auto& format:formats)labels.emplace_back(format.name);
            options(formatBox,labels,prefs.format,[this](int i){prefs.format=i;});
        }
        list(tr("Хвост эффектов","Effect tail"),prefs.tail,{0,1,2,3,5,8,10,15,30},tr(" с"," s"));
        auto target=fieldR(tr("Цель интегральной громкости","Integrated loudness target"),188);
        field(target,prefs.target,valueParam("LUFS",-36,-5,-14,.1f,Unit::LUFS),false,"LUFS");
        auto ceiling=fieldR(tr("Потолок пиков","Peak ceiling"),188);
        field(ceiling,prefs.ceiling,valueParam("dBTP",-12,0,-1,.1f,Unit::TruePeak),false,"dBTP");
        auto ditherBox=fieldR(tr("Дизеринг для целочисленного PCM","Dither for integer PCM"),190);
        const vector<string> names={tr("Нет","Off"),"TPDF",tr("TPDF · форма шума","TPDF · noise shaping")};
        int index=prefs.dither?1+int(prefs.shaped):0;
        if(select(ditherBox,names[index]))options(ditherBox,names,index,[this](int i){prefs.dither=i!=0;prefs.shaped=i==2;});
        flag(tr("Защита от межсемпловых пиков","True peak protection"),prefs.guard);
        flag(tr("Измерять готовый файл после кодирования","Re-measure the encoded file"),prefs.verify);
        note(tr("Во время экспорта параметры можно изменить. Отчёт по готовому файлу учитывает преобразования кодека.",
                "Adjust settings again at export. Measuring the exported file includes changes introduced by the codec."));
    }break;
    }
}
}

#include "studio.hpp"

namespace ml::ui {
namespace {
C issueColor(Issue k,const Palette& p){
    switch(k){
    case Issue::Peak:case Issue::FullScale:return p.red;
    case Issue::Phase:return p.accent;
    case Issue::Balance:return p.gold;
    case Issue::DC:return p.mint;
    default:return p.blue;
    }
}
}
void Studio::reportPanel(R r){
    auto& q=qc;
    const auto& m=report.wet;
    auto tabs=r.top(31);
    auto page=[&](int i,R box,const char* sym,string title){
        if(button(box,sym,title,q.page==i?Active:Plain))q.page=i;
    };
    page(0,tabs.left(118),ic::ChartSpline,tr("Сводка","Overview"));
    page(1,tabs.sub(125,0,162,tabs.h),ic::ListChecks,string(tr("События","Events"))+"  "+std::to_string(q.check.list.size()));
    page(2,tabs.sub(294,0,118,tabs.h),ic::Settings2,tr("Пороги","Thresholds"));
    if(report.field)page(3,tabs.sub(419,0,156,tabs.h),ic::AudioLines,tr("Стерео и пики","Stereo & peaks"));
    auto source=report.verified?tr("Готовый файл","Decoded export"):scanIsExport?tr("До кодека","Pre-encode"):tr("Весь микс","Entire mix");
    text(tabs.end(report.field?tabs.w-586:512),source+string("    ·    ")+timecode(m.seconds)+fmt("    ·    %d Hz",report.rate),12.5f,pal.muted,Mono,Right);
    auto body=r.sub(0,42,r.w,r.h-104);
    if(q.page==0)qcSummary(body);
    if(q.page==1)qcList(body);
    if(q.page==2)qcSettings(body);
    if(q.page==3&&report.field)qcField(body);
    if(modal!=Window::Report)return;
    auto footer=r.foot(37);
    line(r.x,footer.y-13,r.right(),footer.y-13,pal.line);
    bool listen=m.seconds>.001;
    if(listen&&(button(footer.left(114),cuePlay?ic::Square:ic::Play,cuePlay?tr("Стоп","Stop"):tr("Слушать","Listen"),cuePlay?Active:Fill,tr("Цикл на графике · Пробел","Loop graph selection · Space"))||
       (live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Space,false)))){
        if(cuePlay)stopCue();else qcPlay();
        return;
    }
    if(toggle(footer.sub(129,0,91,37),tr("Моно","Mono"),q.mono,tr("Только для прослушивания","Monitoring only"))&&cuePlay)qcPlay();
    if(button(footer.sub(227,0,86,37),ic::LocateFixed,tr("Пик","Peak"),listen?Fill:Disabled,tr("К максимальному истинному пику","Jump to maximum true peak"))){
        q.fieldPeak=q.fieldEvent=q.selected=-1;qcFocus(peakTime(m.peakQuarter,report.rate),true);
    }
    if(!scanIsExport){
        auto style=listen&&q.serial==revision?Fill:Disabled;
        if(button(footer.sub(320,0,110,37),ic::MoveRight,tr("Перейти","Locate"),style,tr("Открыть участок в аранжировке","Reveal on the timeline"))){qcGo(false);return;}
        if(button(footer.sub(437,0,41,37),ic::Flag,{},style,tr("Добавить метку в проект","Add project marker"))){qcGo(true);return;}
        if(button(footer.sub(490,0,151,37),ic::WandSparkles,tr("Автоуровень","Auto level"),listen?Active:Disabled)){stopCue();analyzeMix(true);return;}
    }else{
        auto file=footer.sub(326,0,309,37);
        if(report.encoderPasses>1){
            auto trim=fmt(tr("Кодирование %d×   %+.2f дБ","Encoded %d×   %+.2f dB"),report.encoderPasses,report.encoderTrim);
            text(file.top(18),trim,13,pal.mint,Strong);
            text(file.foot(18),utf8(lastExport.filename()),12,pal.muted);
            hint(file,fmt(tr("Первый файл %.2f dBTP → итог %.2f dBTP","First encode %.2f dBTP → final %.2f dBTP"),report.initialPeak,m.truePeak)+"\n"+utf8(lastExport));
        }else{
            text(file,utf8(lastExport.filename()),13,pal.muted);
            hint(file,utf8(lastExport));
        }
    }
    if(button(footer.end(280).left(77),ic::FileText,"TXT",Fill,tr("Сохранить сводку и список событий","Save summary and events"))){qcSave(false);return;}
    if(button(footer.end(196).left(77),ic::FileSpreadsheet,"CSV",Fill,tr("Измерения каждые 100 мс","Measurements every 100 ms"))){qcSave(true);return;}
    if(button(footer.end(106),ic::Check,tr("Готово","Done"),Primary))close();
}
void Studio::qcSummary(R b){
    auto& m=report.wet;
    auto& q=qc;
    float target=scanIsExport?exportTarget:doc.target;
    float cap=q.rules.ceiling;
    float w=(b.w-40)/6;
    int i=0;
    auto stat=[&](const char* title,string value,C color,string tip){
        auto a=b.sub((w+8)*i++,0,w,70);
        box(a,pal.head,6);
        text(a.sub(12,5,w-19,21),title,12.5f,pal.muted,Strong);
        text(a.sub(12,25,w-18,40),value,24,color,Mono);
        hint(a,tip);
    };
    stat("LUFS-I",level(m.integrated,2),pal.mint,tr("Громкость по всему файлу","Integrated loudness"));
    stat("LRA · LU",level(m.loudnessRange,2),pal.text,tr("Диапазон громкости","Loudness range"));
    stat("True peak · dBTP",level(m.truePeak,2),m.truePeak>cap+.01f?pal.red:pal.gold,tr("Оценка истинного пика с передискретизацией ×4","Estimated true peak at 4× oversampling"));
    stat("RMS · dBFS",level(m.rms,2),pal.accent,tr("Среднеквадратический уровень","Root mean square level"));
    stat(tr("Корреляция","Correlation"),fmt("%+.3f",m.correlation),m.correlation<0?pal.gold:pal.blue,tr("Сходство каналов L и R","Similarity between left and right channels"));
    stat("PLR · LU",m.valid()?level(m.truePeak-m.integrated,2):"–",pal.text,tr("Разница между максимумом dBTP и LUFS-I","Peak to loudness ratio"));
    qcChart(b.sub(0,81,b.w,b.h-201));
    auto row=b.foot(110).top(23);
    text(row.left(602),tr("Щелчок ставит курсор   ·   Потяните для цикла   ·   Колесо меняет масштаб","Click to locate   ·   Drag to loop   ·   Wheel to zoom   ·   Shift + drag to pan"),12.6f,pal.muted);
    text(row.end(320),timecode(q.from)+"  –  "+timecode(q.to),13,pal.accent,Mono,Right);
    row=row.shift(0,27);
    text(row,fmt(tr("Пики L / R   %.2f / %.2f dBFS        Крест-фактор   %.1f dB        DC   %.3f%%        Максимум TP   %.6f с",
                    "L / R peaks   %.2f / %.2f dBFS        Crest   %.1f dB        DC   %.3f%%        Maximum TP   %.6f s"),
                  m.peakL,m.peakR,m.crest,m.dc*100.,peakTime(m.peakQuarter,report.rate)),13.5f,pal.text);
    string status;
    if(m.overs)status=fmt(tr("Кадров на 0 dBFS или выше   %llu","Frames at or above 0 dBFS   %llu"),static_cast<unsigned long long>(m.overs));
    else if(m.truePeak>cap+.01f)status=fmt(tr("Пик выше потолка на %.2f дБ","Peak exceeds the ceiling by %.2f dB"),m.truePeak-cap);
    else status=tr("Превышений пиков нет","No peak overs");
    if(m.valid())status+=fmt(tr("    ·    Отклонение от цели %+.1f LU","    ·    Loudness vs target %+.1f LU"),m.integrated-target);
    text(row.shift(0,28),status,14,(m.overs||m.truePeak>cap+.01f)?pal.gold:pal.mint,Strong);
    row=row.shift(0,55);
    if(scanIsExport){text(row,utf8(lastExport),13,pal.muted);hint(row,utf8(lastExport));}
    else if(report.dry.valid()&&m.valid())text(row,fmt(tr("До мастер-цепи %.1f LUFS    ·    Изменение %+.1f LU","Pre-master %.1f LUFS    ·    Change %+.1f LU"),report.dry.integrated,m.integrated-report.dry.integrated),13,pal.muted);
}
void Studio::qcList(R b){
    auto& q=qc;
    qcChart(b.top(151));
    auto filters=b.sub(0,162,b.w,29);
    constexpr Text titles[]={{"Все","All"},{"Пик TP","True peak"},{"0 dBFS","0 dBFS"},{"Фаза","Phase"},{"Баланс","Balance"},{"DC","DC"},{"Тишина","Quiet"}};
    static_assert(int(std::size(titles))==int(Issue::Count)+1);
    float w=(filters.w-30)/7;
    for(int i=-1;i<int(Issue::Count);++i){
        auto c=i<0?pal.accent:issueColor(Issue(i),pal);
        int n=i<0?int(q.check.list.size()):q.check.counts[i];
        auto label=titles[i+1].get()+string("   ")+std::to_string(n);
        auto tip=i<0?tr("Все события","All events"):findingHint(Issue(i),q.rules);
        if(button(filters.sub((i+1)*(w+5),0,w,filters.h),nullptr,label,i==q.filter?Active:Fill,tip,12.5f,n?c:pal.muted))qcFilter(i);
    }
    auto list=b.foot(b.h-200);
    if(q.rows.empty()){
        text(list.top(list.h*.56f).foot(42),tr("Нет участков для проверки","No events to review"),17,pal.mint,Strong,Center);
        text(list.foot(list.h*.44f).top(29),tr("Для выбранных порогов и фильтра совпадений нет.","There are no matches for these thresholds and filter."),14,pal.muted,Regular,Center);
        return;
    }
    auto head=list.top(24);
    auto cols=[&](R r,string name,string start,string length,string value,string peak,C c,bool header){
        auto f=header?Strong:Mono;
        C ink=header?pal.muted:pal.text;
        float sz=header?12.f:13.f;
        text(r.sub(24,0,201,r.h),name,sz,header?ink:c,Strong);
        text(r.sub(236,0,146,r.h),start,sz,ink,f);
        text(r.sub(396,0,141,r.h),length,sz,ink,f);
        text(r.sub(547,0,183,r.h),value,sz,ink,f);
        text(r.sub(746,0,163,r.h),peak,sz,ink,f);
    };
    cols(head,tr("Событие","Event"),tr("Начало","Start"),tr("Длина","Duration"),tr("Значение","Value"),tr("Курсор","Focus"),pal.muted,true);
    auto rows=list.foot(list.h-28);
    int total=int(q.rows.size()),visible=5;
    float h=rows.h/visible;
    auto pick=[&](int pos){
        pos=clamp(pos,0,total-1);
        q.selected=q.rows[pos];q.offset=clamp(q.offset,std::max(0,pos-visible+1),pos);
        qcFocus(q.check.list[q.selected].focus,true);
    };
    if(live&&!nextFocus){
        int dir=int(ImGui::IsKeyPressed(ImGuiKey_DownArrow))-int(ImGui::IsKeyPressed(ImGuiKey_UpArrow));
        if(dir){
            auto pos=std::lower_bound(q.rows.begin(),q.rows.end(),q.selected)-q.rows.begin();
            pick(q.selected<0?q.offset:int(pos)+dir);
        }
    }
    scroll(rows,q.offset,total,visible);
    scrollbar(rows.end(5),q.offset,total,visible);
    for(int i=0;i<visible&&i+q.offset<total;++i){
        auto row=rows.sub(0,i*h,rows.w-11,h-3);
        int id=q.rows[i+q.offset];
        auto& item=q.check.list[id];
        bool on=id==q.selected;
        C c=issueColor(item.kind,pal);
        box(row,on?alpha(c,40):hot(row)?pal.hot:pal.head,5);
        circ(row.x+12,row.cy(),3.2f,c);
        cols(row,findingName(item.kind).get(),timecode(item.begin),fmt("%.3f s",item.end-item.begin),item.valueText(),timecode(item.focus),c,false);
        if(hot(row)){
            pointer();hint(row,findingHint(item.kind,q.rules));
            if(hit(row)){pick(q.offset+i);if(dbl&&!cuePlay){qcPlay();return;}}
        }
    }
}
void Studio::qcSettings(R b){
    auto& q=qc;
    auto& x=q.rules;
    auto title=b.top(31);
    text(title.left(b.w-172),tr("Пороги меняют только отчёт. Звук и настройки экспорта сохраняются.","Thresholds affect this report only. Audio and export settings stay unchanged."),14,pal.text);
    float cap=scanIsExport?exportCeiling:doc.ceiling;
    if(button(title.end(140),ic::RotateCcw,tr("Сбросить","Reset"),Fill)){x={};x.ceiling=cap;}
    int index=0;
    auto setting=[&](Issue kind,float& value,const Param& p){
        auto a=b.sub(0,46+index++*57.f,b.w,51);
        C c=issueColor(kind,pal);
        box(a,pal.head,5);circ(a.x+15,a.cy(),3.7f,c);
        text(a.sub(30,0,168,a.h),p.title.get(),14,pal.ink,Strong);
        field(a.sub(201,9,119,33),value,p,false,{},c);
        auto hintText=&value==&x.duration?tr("Короткие паузы не попадают в список событий.","Shorter gaps are excluded from the event list."):findingHint(kind,x);
        text(a.sub(339,0,a.w-348,a.h),hintText,13.2f,pal.text);
    };
    setting(Issue::Peak,x.ceiling,valueParam(tr("Потолок TP","Peak ceiling"),-12,0,cap,.1f,Unit::TruePeak));
    setting(Issue::Phase,x.phase,valueParam(tr("Корреляция","Correlation"),-.99f,0,-.35f,.01f));
    setting(Issue::Balance,x.balance,valueParam(tr("Перекос L/R","L/R imbalance"),3,40,12,.1f,Unit::dB));
    setting(Issue::DC,x.dc,valueParam(tr("Смещение DC","DC offset"),.001f,.1f,.005f,.001f));
    setting(Issue::Quiet,x.quiet,valueParam(tr("Нижний порог","Quiet threshold"),-96,-36,-65,1,Unit::dB));
    setting(Issue::Quiet,x.duration,valueParam(tr("Длина паузы","Quiet duration"),.2f,8,.6f,.1f,Unit::Second));
    if(!down&&q.rules!=q.check.rules){q.check=inspect(report,q.rules);qcFilter(q.filter);}
    text(b.foot(24),findingHint(Issue::FullScale,x),13,pal.muted);
}
}

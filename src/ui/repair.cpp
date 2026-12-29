#include "studio.hpp"

namespace ml::ui {
void Studio::openRepair(){
    auto* c=current();
    if(!c||!c->src||c->midi||c->duration<.001){
        message(tr("Выберите аудиоклип","Select an audio clip"),true);return;
    }
    if(recording()||recordingSession){message(tr("Сначала завершите запись","End recording first"),true);return;}
    if(transport.playing())pause();
    if(track()&&track()->frozen){message(tr("Сначала разморозьте дорожку","Unfreeze this track first"),true);return;}
    repair={};
    auto& o=repair.options;
    o.end=c->duration;o.high=clamp(c->src->rate,8000,192000)*.5f;
    if(edit.range()&&edit.a<c->end()&&edit.b>c->start){
        o.start=std::max(0.,edit.a-c->start);
        o.end=std::min(c->duration,edit.b-c->start);
    }
    calculateRepair(RepairTask::Scan);
}
void Studio::calculateRepair(RepairTask task,double first,double last){
    auto* c=current();if(!c||!c->src)return;
    stopCue();
    auto title=task==RepairTask::Learn?tr("Измеряю профиль шума","Learning noise profile"):
        task==RepairTask::Preview?tr("Готовлю сравнение","Preparing comparison"):
        task==RepairTask::Apply?tr("Обрабатываю клип","Restoring clip"):tr("Строю спектрограмму","Computing spectrogram");
    job(title,[this,c=*c,state=repair,task,first,last](const Progress& cb)mutable->Action{
        try{
            state.warning.clear();
            if(task==RepairTask::Scan){
                auto image=analyzeSpectrum(c,first,last,state.options.channel,1360,362,cb);
                state.image=make_shared<const SpectrumImage>(std::move(image));state.lastFloor=1;
            }else if(task==RepairTask::Learn){
                state.options.profile=learnNoise(c,state.options,cb);
                state.options.start=state.image->start;state.options.end=state.image->end;
            }else if(task==RepairTask::Preview){
                state.preview=previewRepair(c,state.options,cb);state.processed=state.options;
                state.head=0;
            }else{
                auto next=restoreAudio(c,state.options,paths,paths.data/"Processed",cb);
                return [this,next=std::move(next)]()mutable{
                    editClip(next.id,tr("Чистка записи","Restore audio"),[&](Clip& value){value=std::move(next);});
                    message(tr("Клип обработан. Исходный файл сохранён.","Clip processed. Original file preserved."));
                };
            }
            return [this,state=std::move(state),task]()mutable{
                repair=std::move(state);show(Window::Repair);
                if(task==RepairTask::Preview)listenRepair();
            };
        }catch(const Cancelled&){}
        catch(const std::exception& e){state.warning=e.what();}
        return [this,state=std::move(state)]()mutable{
            if(state.image){repair=std::move(state);show(Window::Repair);}
            else if(!state.warning.empty())message(state.warning,true);
        };
    });
}
void Studio::listenRepair(){
    if(!repair.preview.before||repair.options!=repair.processed){
        calculateRepair(RepairTask::Preview);return;
    }
    auto& a=repair.preview;
    Project test;test.rate=doc.rate;test.master.fx.clear();
    test.addTrack("A").clips.push_back(Clip::audio(a.before));
    test.ref().src=a.after;test.loop=true;test.loopEnd=test.duration();
    Monitor listen;
    listen.mode=repair.compare==0?Monitor::Mode::Master:repair.compare==1?Monitor::Mode::Reference:Monitor::Mode::CodecDiff;
    listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
    transport.publish(test,listen);graphDirty=true;
    if(!cuePlay||!transport.playing()){
        pauseAt=edit.cursor;cuePlay=true;transport.play(repair.head);
    }
}
void Studio::drawRepair(R r){
    auto& s=repair;
    auto& o=s.options;
    auto& image=*s.image;
    if(s.floor!=s.lastFloor||!backend.preview){
        constexpr C ramp[]={rgb(0x080c14),rgb(0x12213c),rgb(0x18456a),rgb(0x33738c),rgb(0x61bbbf),
                           rgb(0xa6e6c6),rgb(0xffd987),rgb(0xff9467),rgb(0xfff6df)};
        std::array<C,1025> lut{};
        for(int i=0;i<=1024;++i){
            float v=clamp((i/1024.f*150.f-140.f-s.floor)/(6-s.floor),0.f,1.f)*8;
            int k=std::min(int(v),7);lut[i]=blend(ramp[k],ramp[k+1],v-k);
        }
        vector<C> pixels(image.db.size());
        for(size_t i=0;i<pixels.size();++i)pixels[i]=lut[clamp(int((image.db[i]+140.f)*(1024.f/150)),0,1024)];
        backend.setPicture(image.width,image.height,std::move(pixels));s.lastFloor=s.floor;
    }
    box(r,pal.graph,7);
    auto area=r.sub(55,12,r.w-69,r.h-41);
    if(backend.preview)dl->AddImage(ImTextureRef(ImTextureID(intptr_t(backend.preview))),area.a(),area.b());
    auto time=[&](float x){return std::lerp(image.start,image.end,double(area.nx(x)));};
    auto X=[&](double t){return area.x+float((t-image.start)/(image.end-image.start))*area.w;};
    auto Y=[&](float f){return area.y+image.row(f)*area.h;};
    float prev=area.bottom()+50;
    for(int freq:{20,50,100,200,500,1000,2000,5000,10000,16000,20000,32000,64000}){
        float y=Y(freq);
        if(freq>image.high||prev-y<20)continue;
        line(area.x,y,area.right(),y,alpha(pal.ink,30));
        text({r.x+2,y-9,44,18},freq>=1000?fmt("%dk",freq/1000):std::to_string(freq),12,pal.muted,Mono,Right);
        prev=y;
    }
    for(int i=0;i<=8;++i){
        double t=std::lerp(image.start,image.end,i/8.);
        float x=X(t);
        if(i>0&&i<8)line(x,area.y,x,area.bottom(),alpha(pal.ink,28));
        float w=area.w/8;
        text({clamp(x-w*.5f,area.x,area.right()-w),area.bottom()+5,w,19},timecode(t),11,pal.muted,Mono,
            i==0?Left:i==8?Right:Center);
    }
    constexpr Id areaDrag=91874;
    if(hit(area)){
        stopCue();startDrag(areaDrag,0);s.anchor=mouse;s.warning.clear();
    }
    if(active(areaDrag)&&down&&live){
        auto left=time(std::min(s.anchor.x,mouse.x)),right=time(std::max(s.anchor.x,mouse.x));
        auto min=std::min(.001,image.end-image.start);
        o.start=std::min(left,image.end-min);o.end=std::max(o.start+min,right);
        if(o.spectral()&&!shift&&std::abs(mouse.y-s.anchor.y)>4){
            o.low=std::min(image.high-1,image.frequency(area.ny(std::max(mouse.y,s.anchor.y))));
            o.high=std::max(o.low+1,image.frequency(area.ny(std::min(mouse.y,s.anchor.y))));
        }else{o.low=0;o.high=image.high;}
    }
    if(context(area)){
        stopCue();o.start=image.start;o.end=image.end;o.low=0;o.high=image.high;s.warning.clear();
    }
    auto x1=clamp(X(o.start),area.x,area.right()),x2=clamp(X(o.end),area.x,area.right());
    auto y1=o.spectral()?Y(o.high):area.y,y2=o.spectral()?Y(o.low):area.bottom();
    auto shade=alpha(pal.base,119);
    box(area.left(x1-area.x),shade);
    box(area.end(area.right()-x2),shade);
    box({x1,area.y,x2-x1,y1-area.y},shade);
    box({x1,y2,x2-x1,area.bottom()-y2},shade);
    R selected{x1,y1,std::max(1.f,x2-x1),std::max(1.f,y2-y1)};
    box(selected,alpha(pal.accent,35));outline(selected,pal.accent,1,1.3f);
    if(o.kind==RepairKind::Noise&&o.learned()){
        auto a=clamp(X(o.profile->start),area.x,area.right()),b=clamp(X(o.profile->end),area.x,area.right());
        if(b>a)box({a,area.y,b-a,4},pal.gold,1);
    }
    if(cuePlay&&s.preview.before){
        s.head=transport.position();
        auto x=X(s.preview.start+s.head);
        if(x>=area.x&&x<=area.right())line(x,area.y,x,area.bottom(),pal.ink,1.8f);
    }
    if(hot(area)){
        pointer(ImGuiMouseCursor_Hand);
        auto u=clamp(int(area.nx(mouse.x)*image.width),0,image.width-1);
        auto v=clamp(int(area.ny(mouse.y)*image.height),0,image.height-1);
        auto label=timecode(time(mouse.x))+"    "+hz(image.frequency(area.ny(mouse.y)))+fmt("    %.1f dB",image.db[u+v*image.width]);
        line(area.x,mouse.y,area.right(),mouse.y,alpha(pal.ink,116));
        line(mouse.x,area.y,mouse.x,area.bottom(),alpha(pal.ink,116));
        R tag{clamp(mouse.x+12,area.x,area.right()-275),mouse.y<area.y+36?mouse.y+12:mouse.y-33,275,26};
        box(tag,alpha(pal.base,240),4);text(tag,label,12,pal.ink,Mono,Center);
    }
}
void Studio::repairPanel(R b){
    auto& s=repair;
    if(!s.image||!current())return;
    auto& o=s.options;
    auto& image=*s.image;
    auto first=b.top(33);
    const char* modes[]={tr("Спектральный уровень","Spectral gain"),tr("Шум по образцу","Noise print"),
        tr("Удаление щелчков","De-click"),tr("Сетевой гул","De-hum"),tr("Постоянное смещение","DC offset"),tr("Пики с перегрузкой","De-clip")};
    const char* channels[]={tr("Стерео","Stereo"),tr("Левый","Left"),tr("Правый","Right"),"Mid","Side"};
    R mode=first.left(205),channel=first.sub(216,0,124,33);
    if(select(mode,modes[int(o.kind)])){
        Choices rows;
        for(int i=0;i<6;++i)rows.emplace_back(modes[i],[this,i]{
            stopCue();repair.warning.clear();repair.options.kind=RepairKind(i);
        },nullptr,"",i==int(o.kind));
        pop(std::move(rows),mode);
    }
    if(select(channel,channels[int(o.channel)])){
        Choices rows;
        for(int i=0;i<5;++i)rows.emplace_back(channels[i],[this,i]{
            repair.options.channel=RepairChannel(i);
            calculateRepair(RepairTask::Scan,repair.image->start,repair.image->end);
        },nullptr,"",i==int(o.channel));
        pop(std::move(rows),channel);
    }
    auto name=first.sub(352,0,b.w-676,33);
    text(name,current()->name,14,pal.ink,Strong,Center);
    hint(name,utf8(current()->file));
    if(button(first.end(314).left(146),ic::ZoomIn,tr("Приблизить","Zoom to region"),
        o.end-o.start>=.01&&o.end-o.start<(image.end-image.start)*.999?Fill:Disabled)){
        calculateRepair(RepairTask::Scan,o.start,o.end);return;
    }
    if(button(first.end(160),ic::Maximize2,tr("Весь клип","Whole clip"),Fill)){
        o.start=0;o.end=current()->duration;o.low=0;o.high=image.high;
        if(image.start>0||image.end<current()->duration){calculateRepair(RepairTask::Scan);return;}
        stopCue();
    }
    drawRepair(b.sub(0,44,b.w,262));
    auto row=b.sub(0,314,b.w,31);
    auto times=row.left(212);
    text(times,timecode(o.start)+" — "+timecode(o.end),13,pal.text,Mono);
    if(hit(times)){
        stopCue();
        returnTo=Window::Repair;
        prompt(tr("Начало и конец, с","Start and end, seconds"),fmt("%.4f %.4f",o.start,o.end),[this](string v){
            std::replace(v.begin(),v.end(),',','.');
            double a=0,b=0;
            if(std::sscanf(v.c_str(),"%lf %lf",&a,&b)!=2||!std::isfinite(a)||!std::isfinite(b)||a<0||b-a<.00001||b>current()->duration+.00001){
                repair.warning=tr("Введите две позиции в пределах клипа.","Enter two times within this clip.");return;
            }
            repair.options.start=a;repair.options.end=std::min(b,current()->duration);
            if(a<repair.image->start||b>repair.image->end+.00001)calculateRepair(RepairTask::Scan);
        },tr("Два числа через пробел","Enter two numbers separated by a space"));
        return;
    }
    hint(times,tr("Щёлкните для ввода времени в секундах","Click to enter the times in seconds"));
    if(hot(times))pointer();
    if(o.spectral()){
        field(row.sub(220,0,113,31),o.low,valueParam(tr("Нижняя частота","Low frequency"),0,image.high-1,0,1,Unit::Hz),false,{},pal.mint);
        o.low=std::min(o.low,image.high-1);
        field(row.sub(342,0,113,31),o.high,valueParam(tr("Верхняя частота","High frequency"),1,image.high,image.high,1,Unit::Hz,true),false,{},pal.mint);
        o.high=clamp(o.high,o.low+1,image.high);
        auto fft=row.sub(464,0,121,31);
        if(select(fft,fmt("FFT · %d",o.fft))){
            Choices list;
            for(int n:{1024,2048,4096,8192,16384})list.emplace_back(fmt("%d",n),[this,n]{stopCue();repair.options.fft=n;},nullptr,fmt("%.1f Hz",2*image.high/n),o.fft==n);
            pop(std::move(list),fft);
        }
    }else text(row.sub(222,0,345,31),tr("Весь спектр выделенного времени","Full bandwidth within selection"),13,pal.muted);
    text(row.end(320).left(135),tr("Порог графика","Display floor"),13,pal.muted,Strong,Right);
    fader(row.end(170).left(96),s.floor,valueParam("",-130,-48,-95,1),pal.blue,false,false,false);
    text(row.end(65),fmt("%.0f dB",s.floor),13,pal.blue,Mono,Right);
    box(b.sub(0,356,b.w,1),pal.line);
    auto controls=b.sub(0,365,b.w,66);
    auto control=[&](int i,const char* label,float& v,float min,float max,float def,float step,Unit unit,C color){
        auto area=controls.sub(i*142,0,131,64);
        text(area.top(21),label,13,pal.muted,Strong);
        field(area.foot(34),v,valueParam(label,min,max,def,step,unit),false,{},color);
    };
    control(0,tr("Обработка","Amount"),s.strength,0,100,100,1,Unit::Percent,pal.accent);
    control(1,tr("Переход","Time fade"),o.fadeMs,0,500,5,.1f,Unit::Ms,pal.text);
    o.amount=s.strength*.01f;
    if(o.kind==RepairKind::Band){
        control(2,tr("Усиление","Gain"),o.gain,-96,18,-24,.1f,Unit::dB,pal.gold);
        control(3,tr("Край полосы","Feather"),o.feather,0,50,8,1,Unit::Percent,pal.text);
    }else if(o.kind==RepairKind::Noise||o.kind==RepairKind::Click){
        control(2,tr("Чувствит.","Sensitivity"),o.sensitivity,0,24,6,.1f,Unit::dB,pal.gold);
        if(o.kind==RepairKind::Noise){
            control(3,tr("Подавление","Reduction"),o.limit,0,60,18,.1f,Unit::dB,pal.mint);
            if(button(controls.sub(570,30,187,34),ic::ScanLine,o.learned()?tr("Обновить образец","Relearn noise"):tr("Измерить шум","Learn noise"),Active)){
                calculateRepair(RepairTask::Learn);return;
            }
            if(o.learned()){
                text(controls.sub(570,0,187,23),fmt(tr("Образец · %.2f с","Noise print · %.2f s"),o.profile->end-o.profile->start),13,pal.gold,Strong);
                if(button(controls.end(178).foot(34),ic::X,tr("Сброс образца","Clear profile"),Fill))o.profile.reset();
            }
        }
    }else if(o.kind==RepairKind::Hum){
        control(2,tr("Сеть","Frequency"),o.mains,40,400,50,.1f,Unit::Hz,pal.gold);
        control(3,tr("Гармоники","Harmonics"),s.harmonics,1,16,6,1,Unit::Plain,pal.mint);o.harmonics=int(s.harmonics);
        control(4,tr("Ширина","Width"),o.bandwidth,.5f,20,2,.1f,Unit::Hz,pal.mint);
        for(int i=0;i<2;++i){
            auto hz=50+10*i;
            if(button(controls.sub(727+i*109,30,103,34),nullptr,fmt("%d Hz",hz),o.mains==hz?Active:Fill))o.mains=float(hz);
        }
    }else if(o.kind==RepairKind::Clip){
        control(2,tr("Порог","Threshold"),o.clipDb,-24,0,-.2f,.1f,Unit::dB,pal.gold);
    }
    if(o.kind!=RepairKind::Noise&&o.kind!=RepairKind::Hum){
        const char* hint=o.kind==RepairKind::Clip?tr("Оценка по соседним отсчётам. Пики могут превысить 0 dBFS. Проверьте лимитер.",
            "Estimates peaks from adjacent samples. Check your limiter for peaks above 0 dBFS."):
            o.kind==RepairKind::DC?tr("Среднее значение вычитается для каждого выбранного канала.","The mean is removed from each selected channel."):
            o.kind==RepairKind::Click?tr("Повышайте чувствительность постепенно и проверяйте атаки в режиме разницы.",
                "Increase sensitivity gradually and listen for transients in the difference signal."):
            tr("Выделите прямоугольник мышью. С Shift выбирается только время. Правая кнопка сбрасывает выделение.",
                "Drag a rectangle. Hold Shift to select time only. Right-click to reset the region.");
        paragraph(controls.end(362).pad(0,5),hint,13,pal.muted);
    }
    if(cuePlay&&o!=s.processed)stopCue();
    auto tip=b.sub(0,441,b.w,26);
    bool ready=o.kind!=RepairKind::Noise||o.learned();
    auto help=!ready?tr("Выделите участок с одним шумом и нажмите «Измерить шум».","Select noise alone and click Learn noise."):
        current()->warp?tr("Метки Warp будут закреплены в новой копии. Оригинал сохранится.","Warp changes will be baked into a new copy. The original is kept."):
        tr("Сравнение до 15 с. Применение создаёт новую копию без перезаписи исходника.","Preview up to 15 s. Apply creates a processed copy and preserves your original.");
    text(tip,s.warning.empty()?help:s.warning,13,s.warning.empty()?pal.muted:pal.red);
    auto footer=b.foot(39);
    if(button(footer.left(148),cuePlay?ic::Square:ic::Play,cuePlay?tr("Стоп","Stop"):tr("Прослушать","Preview"),cuePlay?Active:ready?Fill:Disabled,{},14)||
       (ready&&live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Space,false))){
        if(cuePlay){stopCue();s.head=0;}else{listenRepair();return;}
    }
    const char* labels[]={tr("До","Before"),tr("После","After"),tr("Δ Разница","Δ Difference")};
    for(int i=0;i<3;++i)if(button(footer.sub(158+118*i,0,112,39),nullptr,labels[i],s.compare==i?Active:Fill,{},14)){
        s.compare=i;if(cuePlay)listenRepair();
    }
    if(cuePlay&&s.preview.before)text(footer.sub(514,0,165,39),timecode(s.preview.start+s.head),13,pal.mint,Mono,Center);
    if(button(footer.end(228),ic::WandSparkles,tr("Применить к клипу","Apply to clip"),ready?Primary:Disabled,{},14))
        calculateRepair(RepairTask::Apply);
}
}
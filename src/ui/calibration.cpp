#include "studio.hpp"

namespace ml::ui {
void Studio::runCalibration(){
    auto device=prefs.audio;
    if(recording()||!calibration.ready||!calibration.open||calibration.result)return;
    if((!device.asio&&(device.input.empty()||device.output.empty()))||(device.asio&&device.asio.inputs==0))return;
    if(transport.playing())pause();
    catalog.player.stop();catalog.requestPlay=false;
    const auto rate=doc.rate;
    Calibration q=calibration;q.ready=false;q.why.clear();
    job(tr("Измеряю задержку записи","Measuring recording latency"),[this,device,rate,q](const Progress& cb)mutable->Action{
        try{
            transport.releaseDevices();
            q.result=measureIO(device,rate,q.out,q.in,cb);
        }catch(const Cancelled&){
            q.why=tr("Измерение отменено","Measurement cancelled");
        }catch(const std::exception& e){q.why=e.what();}
        return [this,q=std::move(q)]()mutable{
            settingsPage=1;show(Window::Settings);calibration=std::move(q);
        };
    });
}

void Studio::calibrationPanel(R r){
    auto& q=calibration;auto& a=prefs.audio;auto& d=a.asio;
    if(icon(r.top(32).left(32),ic::ArrowLeft,tr("К настройкам звука","Back to audio settings"))){
        q={};return;
    }
    text(r.sub(43,0,r.w-206,32),tr("Калибровка записи","Recording calibration"),16,pal.ink,Strong);
    text(r.top(32).end(151),fmt("%d Hz   /   %d",doc.rate,d&&a.nativeBuffer?d.block:a.block),13,pal.muted,Mono,Right);
    R route=r.sub(0,43,r.w,91);
    box(route,pal.graph,7);
    float w=(r.w-60)*.5f;
    glyph(route.sub(w+10,0,40,route.h),ic::ArrowRight,pal.muted,19);
    auto port=[&](bool input){
        auto area=route.sub(input?r.w-w-12:12,9,w,73);
        int pair=input?std::max(0,a.inputPair):a.mainPair;
        int n=input?d.inputs:d.outputs;
        auto& current=input?q.in:q.out;
        const auto& name=input?a.inputName():a.outputName();
        auto color=input?pal.mint:pal.accent;
        auto label=input?tr("ВХОД","INPUT"):tr("ВЫХОД","OUTPUT");
        text(area.top(26).left(70),label,12.3f,color,Strong);
        auto dev=area.top(26).end(area.w-70);
        text(dev,name.empty()?tr("По умолчанию","Default"):name,12.7f,pal.text,Regular,Right);
        hint(dev,name);
        vector<string> names;
        for(int i=0;i<2;++i){
            int index=pair*2+i;
            if(d&&index>=n)break;
            auto& channel=(input?d.inputNames:d.outputNames)[clamp(index,0,7)];
            auto side=i?tr("Правый","Right"):tr("Левый","Left");
            names.push_back(fmt("%02d   ·   ",index+1)+(d&&!channel.empty()?channel:side));
        }
        auto b=area.foot(34);
        if(names.empty()){text(b,tr("Нет входов","No input"),14,pal.gold);return;}
        if(names.size()<2)current=false;
        if(!q.result&&names.size()>1){
            if(select(b,names[current],names[current],color))
                options(b,names,current,[this,input](int i){
                    (input?calibration.in:calibration.out)=bool(i);
                    calibration.ready=false;calibration.why.clear();
                });
        }else text(b,names[current],14,color,Strong);
    };
    port(false);port(true);
    auto action=r.foot(36);
    if(q.result){
        const auto& data=*q.result;
        auto ms=[](double t){return fmt(tr("%.3f мс","%.3f ms"),t);};
        auto details=r.sub(0,149,r.w,159);
        box(details,pal.graph,7);
        auto content=details.pad(15,9);
        auto cols=[&](int i,const char* label,const string& value,C color){
            float width=content.w/3;
            auto a=content.sub(width*i,0,width-6,52);
            text(a.top(22),label,12.5f,pal.muted);
            text(a.foot(29),value,17.4f,color,Mono);
        };
        cols(0,tr("Измерено","Measured"),ms(data.measuredMs()),pal.mint);
        cols(1,tr("Уже учтено","Already corrected"),ms(1000.*data.applied/data.rate),pal.text);
        cols(2,tr("Поправка записи","Recording offset"),fmt(tr("%+.3f мс","%+.3f ms"),data.correction),pal.accent);
        box(content.sub(0,60,content.w,1),pal.line);
        for(int i=0;i<3;++i){
            auto row=content.sub(0,69+i*24,content.w,23);
            text(row.left(100),fmt(tr("Возврат %d","Return %d"),i+1),12.8f,pal.muted);
            auto count=1000.*(data.applied+data.residual[i])/data.rate;
            auto meter=row.sub(109,10,row.w-227,3);
            box(meter,pal.control,2);
            float ratio=clamp(float(count/std::max(1.,std::ceil(data.measuredMs()*1.25))),0.f,1.f);
            box(meter.left(meter.w*ratio),pal.mint,2);
            circ(meter.x+ratio*meter.w,meter.y+1.5f,3.8f,pal.mint);
            text(row.end(110),ms(count),13,pal.text,Mono,Right);
        }
        string stats=fmt(tr("Сходство %.1f %%    ·    Разброс %.3f мс    ·    Пик %.1f dBFS",
                            "Match %.1f %%    ·    Spread %.3f ms    ·    Peak %.1f dBFS"),
                            100*data.correlation,data.spread,data.peakDb);
        text(r.sub(0,317,r.w,24),stats,13.2f,pal.text,Strong);
        string info=data.inverted?tr("Обратная полярность. Проверьте кабель и коммутацию.","Reversed polarity. Check the cable and routing."):
            tr("Поправка заменит текущую и сдвинет только новые записи. После смены частоты или буфера измерьте задержку заново.",
               "This replaces the current offset for new recordings. Repeat the test after changing the sample rate or buffer.");
        paragraph(r.sub(0,348,r.w,48),info,13.2f,data.inverted?pal.gold:pal.muted);
        if(button(action.left(136),ic::RefreshCw,tr("Повторить","Retest"),Fill)){q.result.reset();q.ready=false;return;}
        if(button(action.end(205),ic::Check,tr("Применить поправку","Apply offset"),Primary)){
            a.recordOffset=data.correction;q={};return;
        }
        return;
    }
    auto row=[&](int i,const char* label){
        auto a=r.sub(0,152+i*46,r.w,42);
        circ(a.x+13,a.y+11,11,pal.control);
        text(a.top(22).left(26),std::to_string(i+1),12.6f,pal.accent,Mono,Center);
        paragraph(a.sub(39,1,a.w-42,a.h),label,13.7f,pal.text);
    };
    row(0,tr("Отключите колонки и прямой мониторинг на звуковой карте. Уберите наушники и снизьте уровень выхода.",
             "Switch off speakers and direct monitoring. Take off headphones and lower the output level."));
    row(1,tr("Соедините выбранный выход с линейным входом кабелем. Отключите фантомное питание. Не используйте микрофон.",
             "Connect the selected line output to a line input with a cable. Switch off phantom power. Do not use a microphone."));
    row(2,tr("За 3 секунды пройдут три импульса на уровне −30 dBFS. Звук с входа не передаётся на выход и не сохраняется в файл.",
             "The test sends three bursts at −30 dBFS in 3 seconds. Input audio is never monitored or saved to a file."));
    bool valid=d?d.inputs>0:!a.input.empty()&&!a.output.empty();
    auto status=q.why;
    if(!valid)status=d?tr("У этого устройства нет входов.","This interface has no inputs."):
        tr("Сначала выберите выход и линейный вход по имени на вкладке «Аудио».",
           "First select the output and line input by name on the Audio tab.");
    R strip=r.sub(0,294,r.w,51);
    if(!status.empty()){
        box(strip,blend(pal.panel,pal.gold,.075f),6);
        glyph(strip.left(40),ic::TriangleAlert,pal.gold,17);
        paragraph(strip.sub(43,7,strip.w-53,40),status,13,pal.gold);hint(strip,status);
    }else{
        paragraph(strip.pad(0,6),tr("Измерение уточнит положение записи на шкале времени. Задержка при прослушивании останется прежней.",
                "This checks where takes land on the timeline. Live monitoring latency stays the same."),13.3f,pal.muted);
    }
    if(valid)toggle(r.sub(0,353,r.w,29),tr("Кабель подключён, колонки и прямой мониторинг отключены",
        "Cable connected, speakers and direct monitoring off"),q.ready);
    text(action.left(310),fmt(tr("Сейчас    %+.3f мс","Current    %+.3f ms"),a.recordOffset),13,pal.muted,Mono);
    if(button(action.end(205),ic::AudioWaveform,tr("Начать измерение","Start test"),valid&&q.ready?Primary:Disabled))
        runCalibration();
}
}

#include "inspection.hpp"

namespace ml {
Text findingName(Issue kind){
    static constexpr Text names[]={
        {"Выше потолка","Over ceiling"},{"Предел 0 dBFS","Full scale"},{"Противофаза","Negative phase"},
        {"Перекос L/R","L/R imbalance"},{"Смещение DC","DC offset"},{"Тихий участок","Quiet section"}
    };
    static_assert(int(std::size(names))==int(Issue::Count));
    return names[clamp(int(kind),0,int(Issue::Count)-1)];
}
string findingHint(Issue kind,const InspectionRules& x){
    switch(kind){
    case Issue::Peak:return fmt(tr("Оценка истинного пика выше %.2f dBTP с допуском 0,01 дБ","Estimated true peak over %.2f dBTP with 0.01 dB tolerance"),x.ceiling);
    case Issue::FullScale:return tr("Отсчёт хотя бы одного канала достиг 0 dBFS. Проверьте искажения на слух.","A channel reached 0 dBFS. Listen for possible distortion.");
    case Issue::Phase:return fmt(tr("Корреляция ниже %+.2f в течение 0,4 с или дольше. Сравните с моно.","Correlation below %+.2f for at least 0.4 s. Compare in mono."),x.phase);
    case Issue::Balance:return fmt(tr("Разница уровней каналов больше %.1f дБ от одной секунды.","Channel difference above %.1f dB for at least one second."),x.balance);
    case Issue::DC:return fmt(tr("Среднее смещение за секунду выше %.2f%% шкалы.","Absolute one-second average above %.2f%% of full scale."),x.dc*100);
    case Issue::Quiet:return fmt(tr("RMS ниже %.0f dBFS не менее %.1f с. Это может быть пауза.","RMS below %.0f dBFS for at least %.1f s. This may be intentional."),x.quiet,x.duration);
    default:return {};
    }
}
string Finding::valueText()const{
    switch(kind){
    case Issue::Peak:return fmt("%.2f dBTP",value);
    case Issue::FullScale:return fmt("%llu",static_cast<unsigned long long>(count))+tr(" кадр."," frames");
    case Issue::Phase:return fmt("%+.3f",value);
    case Issue::Balance:return fmt("%c  +%.1f dB",value>0?'R':'L',std::abs(value));
    case Issue::DC:return fmt("%.3f%%",value*100);
    case Issue::Quiet:return value<=-145?tr("Тишина","Silence"):fmt("%.1f dBFS",value);
    default:return {};
    }
}
Inspection inspect(const Analysis& a,InspectionRules limits){
    Inspection result;result.rules=limits;
    auto& history=a.history;
    if(history.empty()||a.rate<=0)return result;
    const auto stop=a.wet.seconds;
    // Merge consecutive 100 ms bins per type. Sample counts and peak
    // locations remain independent of plot zoom and pixel resolution.
    for(int id=0;id<int(Issue::Count);++id){
        auto kind=Issue(id);
        bool active=false;
        Finding item;
        double minimum=kind==Issue::Balance?1.:kind==Issue::Quiet?limits.duration:kind==Issue::Phase?.4:0.;
        auto close=[&]{
            if(!active)return;
            if(item.end-item.begin+1.e-6>=minimum){
                if(kind==Issue::Quiet)item.focus=(item.begin+item.end)*.5;
                result.list.push_back(item);++result.counts[id];
            }
            active=false;
        };
        double dcL=0,dcR=0;
        for(size_t i=0;i<history.size();++i){
            auto& p=history[i];
            double t=i*.1;
            double end=std::min(t+.1,stop);
            float value=0;
            bool issue=false;
            bool precise=kind==Issue::Peak||kind==Issue::FullScale;
            double when=precise?peakTime(p.peakQuarter,a.rate):.5*(t+end);
            switch(kind){
            case Issue::Peak:issue=(value=p.peak)>limits.ceiling+.01f;break;
            case Issue::FullScale:issue=p.overs!=0;value=p.samplePeak;when=double(p.sampleFrame)/a.rate;break;
            case Issue::Phase:value=p.correlation;issue=value<limits.phase&&p.rms>-55&&std::abs(p.balance)<30;break;
            case Issue::Balance:
                value=p.balance;issue=std::abs(value)>limits.balance&&p.rms>-55;
                if(active&&value*item.value<0)close();
                break;
            case Issue::Quiet:value=p.rms;issue=value<limits.quiet;break;
            case Issue::DC:{
                dcL+=p.dcL;dcR+=p.dcR;
                if(i>=10){dcL-=history[i-10].dcL;dcR-=history[i-10].dcR;}
                value=float(std::max(std::abs(dcL),std::abs(dcR))*.1);
                t=std::max(0.,t-.9);
                issue=i>=9&&end-t>.999&&value>limits.dc;
                when=t+.5;
            }break;
            default:break;
            }
            if(!issue){close();continue;}
            if(!active){item={kind,t,end,clamp(when,0.,stop),value,0};active=true;}
            item.end=end;
            item.count+=p.overs;
            bool stronger=kind==Issue::Balance?std::abs(value)>std::abs(item.value):
                (kind==Issue::Quiet||kind==Issue::Phase)?value<item.value:value>item.value;
            if(stronger){item.value=value;item.focus=clamp(when,0.,stop);}
        }
        close();
    }
    std::stable_sort(result.list.begin(),result.list.end(),[](auto& a,auto& b){return a.begin<b.begin;});
    return result;
}
string diagnosticSummary(const Analysis& a,const Inspection& check,size_t limit){
    auto peak=peakTime(a.wet.peakQuarter,a.rate);
    string s=fmt(tr("Время максимального пика  %.6f с\n","Maximum true peak position  %.6f s\n"),peak);
    s+=fmt(tr("\nУчастки для проверки  %zu\n","\nSections for review  %zu\n"),check.list.size());
    if(!check.list.empty()){
        for(int i=0;i<int(Issue::Count);++i)if(check.counts[i]){
            s+=string(findingName(Issue(i)).get())+fmt("  %d    ",check.counts[i])+findingHint(Issue(i),check.rules)+"\n";
        }
        s+="\n";
        for(size_t i=0;i<std::min(limit,check.list.size());++i){
            const auto& item=check.list[i];
            s+=timecode(item.begin)+" – "+timecode(item.end)+"    "+findingName(item.kind).get()+"    "+item.valueText()+"    @"+timecode(item.focus)+"\n";
        }
        if(check.list.size()>limit)s+=fmt(tr("Ещё %zu участков\n","%zu further sections\n"),check.list.size()-limit);
    }
    return s;
}
void saveMeasurements(const Analysis& a,const Path& dest,const Progress& cb){
    auto tmp=dest;
    tmp+=path("."+std::to_string(newId())+".tmp");
    try {
        std::ofstream out(tmp,std::ios::binary);
        out<<"start_s,end_s,lufs_m,lufs_s,true_peak_dbtp,true_peak_time_s,sample_peak_dbfs,rms_dbfs,correlation,right_minus_left_db,dc_left,dc_right,frames_at_full_scale\n";
        for(size_t i=0;i<a.history.size();++i){
            if(!(i%2048))progress(cb,float(i)/a.history.size());
            auto& p=a.history[i];
            out<<fmt("%.3f,%.6f,%.3f,%.3f,%.3f,%.8f,%.3f,%.3f,%.5f,%.3f,%.7f,%.7f,%u\n",.1*i,
                std::min(a.wet.seconds,.1*(i+1)),p.momentary,p.shortTerm,p.peak,
                peakTime(p.peakQuarter,a.rate),p.samplePeak,p.rms,p.correlation,p.balance,p.dcL,p.dcR,p.overs);
        }
        out.close();
        if(!out)throw Error(tr("Не удалось записать CSV","Could not write CSV"));
        progress(cb,1);
        replaceFile(tmp,dest);
    }catch(...){
        std::error_code ec;fs::remove(tmp,ec);throw;
    }
}
}

#include "studio.hpp"
namespace ml::ui {
namespace {
void measureReference(Reference& ref,const Progress& cb){
    if(!ref.src)return;
    auto analysis=scanSource(*ref.src,cb,ref.start,ref.end);
    analysis.history.clear();analysis.history.shrink_to_fit();
    ref.analysis=make_shared<const Analysis>(std::move(analysis));
}
}
void Studio::syncReference(){
    const auto& ref=doc.ref();
    meters.hasReference=ref.src&&ref.analysis;
    if(meters.hasReference)setReference(*ref.analysis);
    if(!ref.src&&monitor.mode==Monitor::Mode::Reference)monitor.mode=Monitor::Mode::Master;
}
void Studio::switchReference(int index){
    if(index<0||index>=referenceCount||!doc.references[index].src)return;
    doc.referenceIndex=index;
    syncReference();graphDirty=true;
}
void Studio::scanReferences(bool showPanel){
    job(tr("Измеряю референсы","Measuring references"),[this,items=doc.references,showPanel](const Progress& cb)mutable{
        int count=int(std::count_if(items.begin(),items.end(),[](auto& ref){return ref.src&&!ref.analysis;})),n=0;
        for(auto& ref:items)if(ref.src&&!ref.analysis){
            measureReference(ref,[&](float v){progress(cb,(n+v)/count);});++n;
        }
        return [this,items=std::move(items),showPanel]()mutable{
            doc.references=std::move(items);syncReference();
            if(showPanel)show(Window::Reference);
        };
    });
}
void Studio::importReferences(Files files,int index){
    if(files.empty()||recording())return;
    if(!prefs.videoImport&&std::any_of(files.begin(),files.end(),[](auto& file){return isVideo(file);})){
        info(tr("Импорт видео отключён","Video import disabled"),tr("Включите импорт видео в настройках файлов.","Enable video import in file preferences."));return;
    }
    vector<int> slots;
    if(index>=0&&index<referenceCount)slots.push_back(index);
    for(int k=0;k<referenceCount;++k){
        int i=(doc.referenceIndex+k)%referenceCount;
        if(i!=index&&doc.references[i].file.empty()&&!doc.references[i].src)slots.push_back(i);
    }
    if(slots.size()<files.size()){
        info(tr("Слишком много референсов","Too many references"),fmt(tr("Свободных мест · %d. Уберите один из референсов или используйте замену файла.",
            "%d slots available. Remove a reference or use Replace."),int(slots.size())));return;
    }
    job(tr("Загружаю и измеряю референсы","Importing and measuring references"),
        [this,files=std::move(files),slots=std::move(slots),items=doc.references](const Progress& cb)mutable{
        for(size_t i=0;i<files.size();++i){
            auto& target=items[slots[i]];target={};
            target.src=importMedia(files[i],paths,[&](float v){progress(cb,float((i+v*.45)/files.size()));});
            target.file=target.src->file;
            measureReference(target,[&](float v){progress(cb,float((i+.45+v*.55)/files.size()));});
        }
        return [this,items=std::move(items),next=slots.front()]()mutable{
            show(Window::Reference);
            rememberChange(tr("Загрузить референсы","Add references"));
            doc.references=std::move(items);switchReference(next);
        };
    });
}
void Studio::setReferenceRegion(double start,double end){
    auto ref=doc.ref();
    if(!ref.src)return;
    if(end>start&&end-start<.4)return;
    ref.start=start;ref.end=end;ref.constrain();ref.offset=ref.region()?-std::max(0.,cursor):0.;
    job(tr("Измеряю фрагмент","Measuring selection"),[this,ref=std::move(ref)](const Progress& cb)mutable{
        measureReference(ref,cb);
        return [this,ref=std::move(ref)]()mutable{
            show(Window::Reference);rememberChange(tr("Фрагмент референса","Reference region"));
            doc.ref()=std::move(ref);syncReference();
        };
    });
}
void Studio::measureForReference(bool level,bool apply){
    if(recording())return;
    if(apply){analyzeMix(false,true);return;}
    if(doc.duration()<=0||doc.missingPlugins()){
        info(tr("Измерение","Measurement"),tr("Добавьте материал и проверьте доступность плагинов.","Add material and check that all plug-ins are available."));return;
    }
    Range span=matchRange&&edit.range()?Range{edit.a,edit.b}:Range{};
    stop();
    job(tr("Измеряю микс","Measuring the mix"),[this,data=doc,span,level](const Progress& cb)mutable{
        data.capturePlugins(true);
        auto result=analyze(std::move(data),paths,span,cb);
        return [this,level,result=std::move(result),span]()mutable{
            show(Window::Reference);
            if(level&&result.wet.valid()){
                rememberChange(tr("Сравнять громкость","Match reference levels"));
                for(auto& item:doc.references)if(item.analysis&&item.analysis->wet.valid()){
                    item.gain=clamp(result.wet.integrated-item.analysis->wet.integrated,-48.f,24.f);
                }
                syncReference();
            }
            if(span.start==span.end){
                report=result;hasScan=true;scanIsExport=false;
                if(result.dry.valid()&&result.wet.valid())monitor.matchDb=clamp(result.wet.integrated-result.dry.integrated,-36.f,24.f);
            }
            refSelection=span;refMeasure=std::move(result);refMeasureRevision=revision;
        };
    });
}
}

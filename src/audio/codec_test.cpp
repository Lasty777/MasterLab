#include "render.hpp"

namespace ml {
namespace {
// Codecs differ in pre-roll and padding. Compare the decoded audio with
// the exact samples that went to the encoder, even for random plug-ins.
int estimateDelay(const Source& a,const Source& b,const Progress& cb){
    constexpr int width=2048;
    if(a.count<32||b.count<32||a.peak<1.e-6f)return 0;
    int64_t first=0,last=a.count-1,hot=0;
    const auto floor=a.peak*.005f;
    while(first<last&&a[first].peak()<floor)++first;
    while(last>first&&a[last].peak()<floor)--last;
    double bestPower=0;
    for(int64_t start=0;start<a.count;start+=width){
        double power=0;
        for(int i=0;i<width;i+=8){
            auto s=a[start+i]-a[start+i-1];power+=s.l*s.l+s.r*s.r;
        }
        if(power>bestPower){hot=start;bestPower=power;}
    }
    const int64_t centers[]={first,hot+width/2,(first+last)/2,last};
    auto similarity=[&](int lag,int step){
        double dot=0,xx=0,yy=0;
        for(auto mid:centers){
            double x=0,y=0,d=0;
            for(int j=-width/2;j<width/2;j+=step){
                auto p=a[mid+j],q=b[mid+j+lag];
                d+=p.l*q.l+p.r*q.r;x+=p.l*p.l+p.r*p.r;y+=q.l*q.l+q.r*q.r;
            }
            if(x<1.e-15)continue;
            double scale=1./x;
            dot+=d*scale;xx+=x*scale;yy+=y*scale;
        }
        return xx*yy>0?dot/std::sqrt(xx*yy):0.;
    };
    double best=similarity(0,1);
    if(best>.999999)return 0;
    int delay=0;
    // Keep several candidates so periodic content cannot bias the fine pass.
    std::array<std::pair<double,int>,10> shortlist{};
    for(int lag=-2048;lag<=4096;++lag){
        double score=similarity(lag,13);
        if(score>shortlist.back().first){
            shortlist.back()={score,lag};
            std::sort(shortlist.begin(),shortlist.end(),std::greater<>());
        }
        if((lag&255)==0)progress(cb,(lag+2048)/6144.f);
    }
    for(auto [unused,lag]:shortlist){
        double score=similarity(lag,1);
        if(score>best+1.e-6||(score>=best-1.e-7&&std::abs(lag)<std::abs(delay))){best=score;delay=lag;}
    }
    return best>.20?delay:0;
}
}
CodecTest compareCodec(Project project,const Paths& paths,Range span,int format,const Progress& cb){
    if(std::find(auditionFormats.begin(),auditionFormats.end(),format)==auditionFormats.end())
        throw Error(tr("Выберите формат сжатия","Choose a lossy format"));
    span.start=clamp(span.start,0.,project.duration());
    span.end=std::min({span.end,project.duration(),span.start+60.});span.tail=0;
    if(span.end-span.start<.04)throw Error(tr("Фрагмент слишком короткий","Select at least 40 ms of audio"));
    CodecTest compare;compare.format=format;compare.start=span.start;
    const auto id=std::to_string(newId());
    TemporaryFile raw(paths.cache/("listen-"+id+".wav"));
    TemporaryFile coded(paths.cache/("listen-"+id+formats[format].suffix));
    auto sub=[&](float lo,float hi)->Progress{return [=](float f){progress(cb,std::lerp(lo,hi,f));};};
    project.rate=formatRate(format,project.rate);
    project.capturePlugins(true);
    int rate=project.rate;
    RenderOptions settings;settings.span=span;settings.format=2;settings.rate=rate;settings.verify=false;
    compare.input=exportMix(std::move(project),paths,raw.name,settings,sub(0,.39f)).wet;
    compare.original=Source::read(raw.name,paths.cache,sub(.39f,.46f));
    auto& a=*compare.original;
    if(format<8){
        Writer writer(coded.name,{Format(format),rate,false},a.count);
        for(int64_t i=0;i<a.count;i+=16384){
            writer.write({a.samples+i,size_t(std::min<int64_t>(16384,a.count-i))});
            progress(cb,.46f+.26f*float(double(i)/a.count));
        }
        writer.finish();
    }else convert(raw.name,coded.name,format,paths,sub(.46f,.72f));
    compare.sizeMB=double(fs::file_size(coded.name))/1048576;
    compare.decoded=importMedia(coded.name,paths,sub(.72f,.81f));
    auto& b=*compare.decoded;
    if(a.rate!=b.rate)throw Error(tr("Частота декодированного файла изменилась","Decoder changed sample rate"));
    compare.output=scanSource(b,sub(.81f,.94f)).wet;
    compare.delay=estimateDelay(a,b,sub(.94f,.99f));
    double diff=0,xx=0,yy=0,dot=0;
    for(int64_t i=0;i<a.count;i++){
        auto x=a[i],y=b[i+compare.delay],d=x-y;
        diff+=d.l*d.l+d.r*d.r;
        xx+=x.l*x.l+x.r*x.r;yy+=y.l*y.l+y.r*y.r;dot+=x.l*y.l+x.r*y.r;
    }
    compare.deltaDb=toDb(float(std::sqrt(diff/(2*a.count))));
    compare.similarity=xx*yy>1.e-18?float(clamp(dot/std::sqrt(xx*yy),-1.,1.)):0;
    if(compare.input.valid()&&compare.output.valid())
        compare.matchDb=clamp(compare.input.integrated-compare.output.integrated,-12.f,12.f);
    progress(cb,1.f);
    return compare;
}
}

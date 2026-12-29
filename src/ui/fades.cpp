#include "studio.hpp"

namespace ml::ui {
using Edge=fade::Mode;
void Studio::openFades(Id focus,Id second){
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    if(!focus)focus=edit.clip;
    if(!focus){
        if(auto* t=track())for(auto& c:t->clips){
            if(c.sessionOnly||!fade::available(c))continue;
            if(edit.range()?(c.start<edit.b&&c.end()>edit.a):(edit.cursor>=c.start&&edit.cursor<=c.end())){
                focus=c.id;break;
            }
        }
    }
    auto [t,c]=doc.find(focus);
    if(!t||!c||!fade::available(*c)){message(tr("Сначала выберите аудиоклип","Select an audio clip first"));return;}
    if(t->frozen){message(tr("Сначала разморозьте дорожку","Unfreeze this track first"));return;}
    if(transport.playing())pause();
    auto& d=fadeDraft;d={};
    d.focus=focus;d.track=t->id;
    const Clip *preceding=nullptr,*following=nullptr;
    if(!c->sessionOnly)for(auto& other:t->clips){
        if(other.id==focus||!fade::available(other)||other.sessionOnly)continue;
        if(other.start<c->start){
            if(!preceding||preceding->start<other.start)preceding=&other;
        }else if(!following||following->start>other.start)following=&other;
    }
    if(second)if(auto* other=t->find(second);other&&fade::available(*other)&&other->start>=c->start)following=other;
    d.prior=preceding?preceding->id:0;
    d.next=following?following->id:0;
    double target=edit.range()?(edit.a+edit.b)*.5:edit.cursor;
    bool left=preceding&&!second&&(!following||
        (edit.selected(preceding->id)&&!edit.selected(following->id))||
        (!edit.selected(following->id)&&std::abs(target-c->start)<std::abs(target-c->end())));
    auto mode=preceding||following?Edge::Join:target<c->start+c->duration*.5?Edge::In:Edge::Out;
    if(!second&&edit.range()){
        if(edit.a<=c->start+minSpan&&edit.b<c->end()-minSpan&&(!preceding||edit.a>=c->start-minSpan))mode=Edge::In;
        if(edit.b>=c->end()-minSpan&&edit.a>c->start+minSpan&&(!following||edit.b<=c->end()+minSpan))mode=Edge::Out;
    }
    fadeStart(mode,left);
    show(Window::Fades);
}
void Studio::fadeStart(Edge mode,bool prior){
    auto& d=fadeDraft;
    auto* t=doc.track(d.track);if(!t)return;
    auto* primary=t->find(d.focus);
    if(!primary)return;
    auto* neighbor=mode==Edge::Join?t->find(prior?d.prior:d.next):nullptr;
    if(mode==Edge::Join&&!neighbor)return;
    d.left=prior;d.activeB=false;
    d.a=prior&&neighbor?*neighbor:*primary;
    d.b=neighbor?(prior?*primary:*neighbor):Clip{};
    d.opt=fade::initial(d.a,d.b,mode,doc.rate);
    if(edit.range()){
        if(mode==Edge::In&&edit.a<=d.a.start+minSpan&&edit.b>d.a.start&&edit.b<=d.a.end())
            d.opt.lengthMs=float((edit.b-d.a.start)*1000);
        if(mode==Edge::Out&&edit.b>=d.a.end()-minSpan&&edit.a<d.a.end()&&edit.a>=d.a.start)
            d.opt.lengthMs=float((d.a.end()-edit.a)*1000);
        auto bounds=fade::bounds(d.a,d.b,d.opt,doc.rate);
        if(mode==Edge::Join&&edit.a<bounds.middle&&edit.b>bounds.middle){
            d.opt.lengthMs=float(std::min(bounds.maximum(),edit.b-edit.a)*1000);
            if(!d.opt.slide)d.opt.shiftMs=float(((edit.a+edit.b)*.5-bounds.middle)*1000);
        }
    }
    d.before=false;
    d.breadth=1.65f;
    d.restore=true;fadeRebuild();d.saved=d.opt;
    d.back.clear();d.forward.clear();
    if(cuePlay)fadePlay(false);
}
void Studio::fadeRebuild(){
    auto& d=fadeDraft;auto& o=d.opt;
    auto bounds=fade::bounds(d.a,d.b,o,doc.rate);
    const bool join=o.mode==Edge::Join;
    float high=float(bounds.maximum()*1000.);
    float low=join?std::max(.025f,1000.f/doc.rate):0.f;
    o.lengthMs=clamp(o.lengthMs,std::min(high,low),high);
    if(!join||o.slide)o.shiftMs=0;
    else{
        auto room=std::max(0.,bounds.maximum()*.5-.0005*o.lengthMs);
        auto center=(bounds.left+bounds.right)*.5-bounds.middle;
        o.shiftMs=clamp(o.shiftMs,float((center-room)*1000),float((center+room)*1000));
    }
    if(o.linked){o.bendB=-o.bendA;o.b=o.a;}
    d.preview=fade::prepare(d.a,d.b,o,doc,doc.rate);
    fade::measure(d.preview,o.mode,doc.rate);
    if(o!=d.calculated&&!d.restore&&!d.changing){
        if(d.back.size()>=128)d.back.erase(d.back.begin());
        d.back.push_back(d.calculated);d.forward.clear();
    }
    d.restore=false;d.changing=down;d.calculated=o;d.refresh=true;
    d.warning=d.preview.valid?"":tr("Мало звука за границами. Выберите «Сдвиг B».","Not enough audio beyond the edges. Select Slide B.");
}
void Studio::fadePlay(bool toggle){
    auto& d=fadeDraft;auto& pair=d.preview;
    if(toggle&&cuePlay){stopCue();return;}
    if(!toggle&&!cuePlay)return;
    if(!pair.valid){stopCue();return;}
    auto copy=doc;
    auto* t=copy.track(d.track);if(!t)return;
    try{
        if(!d.before)linked::commitFade(copy,d.track,d.a,d.b,d.opt);
        bool arrangement=d.opt.mode==Edge::Join;
        for(auto& c:t->clips){
            if(c.id==d.a.id||(arrangement&&c.id==d.b.id)){c.muted=false;c.sessionOnly=false;}
            else if(d.solo)c.muted=true;
        }
        for(auto& g:copy.groups){g.solo=false;if(d.solo)g.mute=false;}
        for(auto& other:copy.tracks)other.solo=false;
        t->mute=false;t->solo=d.solo;
        double pad=d.context*.001;
        double lo=pair.from,hi=pair.to;
        if(arrangement&&d.opt.slide){
            lo=std::min(lo,d.b.start);hi=std::min(std::max(hi,d.b.start),hi+1.);
        }
        copy.loop=true;
        copy.loopStart=std::max(0.,lo-pad);
        copy.loopEnd=std::max(copy.loopStart+.12,hi+pad);
        Monitor listen;
        listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
        transport.publish(copy,listen);graphDirty=true;
        if(!cuePlay||!transport.playing()){
            pauseAt=edit.cursor;cuePlay=true;transport.play(copy.loopStart);
        }else if(transport.position()<copy.loopStart||transport.position()>=copy.loopEnd)transport.seek(copy.loopStart);
        d.refresh=false;d.lastPublish=clock;
    }catch(const std::exception& e){stopCue();d.warning=e.what();}
}
void Studio::fadeApply(){
    auto& d=fadeDraft;
    if(d.opt!=d.calculated)fadeRebuild();
    auto* t=doc.track(d.track);
    if(!d.preview.valid||!t||t->frozen)return;
    stopCue();
    auto candidate=doc;
    try{linked::commitFade(candidate,d.track,d.a,d.b,d.opt);}
    catch(const std::exception& e){d.warning=e.what();return;}
    rememberChange(tr("Фейды и переходы","Fades and crossfades"));
    for(auto id:linked::tracks(doc,d.track,linked::Scope::Edges))doc.track(id)->clips.swap(candidate.track(id)->clips);
    edit.clear();edit.track=t->id;edit.clip=d.focus;
    edit.cursor=(d.preview.from+d.preview.to)*.5;
    close();
}
}

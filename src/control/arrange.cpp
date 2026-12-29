#include "session.hpp"
#include "audio/album.hpp"
#include "audio/arrangement.hpp"
#include "audio/duplicate.hpp"
#include "audio/editing.hpp"
#include "audio/instruments.hpp"
#include "audio/transform.hpp"

namespace ml::ctl {
namespace {
constexpr string_view transforms="scale chord arpeggio strum repeat euclidean velocity chance length groove time human";
void configure(Follow& f,const J& j){
    f.kind=FollowKind(choice(j,"follow",follows,int(f.kind)));
    f.repeats=whole(j,"repeats",1,128,f.repeats);
    f.chance=whole(j,"chance",0,100,f.chance);
    f.beats=number(j,"beats",0,256,f.beats);
    f.target=whole(j,"jump",0,63,f.target);
}
J transform(const Script& script,Clip& c,const J& j){
    Recipe r;r.select(Transform(choice(j,"kind",transforms)));
    const auto& spec=transformSpec(r.type);
    r.key=script.p.key;
    r.key.root=whole(j,"root",0,11,r.key.root);
    r.key.scale=whole(j,"scale",0,scaleCount-1,r.key.scale);
    r.style=whole(j,"style",0,std::max(0,int(spec.styles.size())-1),0);
    r.division=whole(j,"division",1,32,r.division);r.seed=whole(j,"seed",0,2147483647,r.seed);
    if(j.contains("params")){
        auto& params=j.at("params");
        ensure(params.is_object(),"params maps indices to actual values");
        for(auto it=params.begin();it!=params.end();++it){
            auto i=stringIndex(it.key(),int(spec.args.size())-1);
            auto& a=spec.args[i];
            r.amount[i]=a.safe(float(number(params,it.key().c_str(),a.min,a.max)));
        }
    }
    vector<Note> groove;
    if(r.type==Transform::Groove){
        auto [src,pattern]=script.clip(j.contains("groove")?J{{"clip",j.at("groove")}}:J::object());
        if(pattern.midi)groove=pattern.notes;
        else groove=notesForHits(detectRhythm(pattern,script.progress),script.p,36,pattern.start);
        ensure(!groove.empty(),"No groove notes or transient hits");
    }else ensure(!j.contains("groove"),"Only the groove operation uses a groove source");
    std::set<Id> selected;
    if(j.contains("ids"))for(auto& id:rows(j,"ids",1,50000)){
        ensure(id.is_string()&&selected.insert(script.resolve(id.get<string>())).second,"Use distinct note IDs");
    }
    vector<Note> part,remaining;
    for(auto& n:c.notes)(selected.empty()||selected.contains(n.id)?part:remaining).push_back(n);
    ensure(!part.empty()&&(selected.empty()||part.size()==selected.size()),"No notes or invalid note selection");
    auto count=part.size();
    auto result=transformNotes(std::move(part),r,groove);
    ensure(!result.empty()&&result.size()+remaining.size()<=2000000,"Empty or excessively large result");
    for(auto& n:result){
        ensure(n.beat>=0&&n.length>0&&n.key>=0&&n.key<=127,"Invalid transformed note");
        c.duration=std::max(c.duration,script.p.spanTime(c.start,n.beat+n.length));
    }
    ensure(c.end()<=86400,"MIDI result extends past the project limit");
    remaining.insert(remaining.end(),result.begin(),result.end());
    std::stable_sort(remaining.begin(),remaining.end(),[](auto& a,auto& b){return a.beat<b.beat;});
    c.notes=std::move(remaining);
    return {{"clip",uid(c.id)},{"selected",count},{"transformed",result.size()},{"total",c.notes.size()},{"duration",c.duration}};
}
}
J describeFollow(const Follow& f){
    return {{"follow",optionAt(int(f.kind),follows)},{"repeats",f.repeats},{"chance",f.chance},{"beats",f.beats},{"jump",f.target}};
}
J Script::arrangeView()const{
    const auto& j=request;
    auto view=word(j,"view");
    Page page(j);
    if(view=="album"){
        auto& a=p.album;
        return {{"view",view},{"title",a.title},{"artist",a.artist},{"genre",a.genre},{"date",a.date},{"barcode",a.barcode},
            {"artwork",utf8(a.artFile.filename())},{"width",a.artwork?a.artwork->width:0},{"height",a.artwork?a.artwork->height:0},
            {"markers",p.markers.size()}};
    }
    if(view=="variations"){
        auto& b=bus(j);
        for(auto& v:b.macros.states)if(page.next())
            page.values.push_back({{"index",page.total-1},{"name",v.name},{"values",v.values},{"empty",v.name.empty()}});
    }else if(view=="scales"){
        for(int i=0;i<scaleCount;++i)if(page.next()){
            Tonality key;key.scale=i;
            J notes=J::array();for(int k=0;k<12;++k)if(key.contains(k))notes.push_back(k);
            page.values.push_back({{"index",i},{"name",scaleName(i)},{"intervals",std::move(notes)}});
        }
    }else if(view=="transforms"){
        for(int i=0;i<int(Transform::Count);++i)if(page.next()){
            auto& t=transformSpec(Transform(i));
            J styles=J::array(),params=J::array();
            for(auto& style:t.styles)styles.push_back(style.en);
            for(auto& a:t.args)
                params.push_back({{"index",params.size()},{"name",a.title.en},{"name_ru",a.title.ru},{"min",a.min},
                    {"max",a.max},{"step",a.step},{"default",a.initial},{"unit",optionAt(int(a.unit),units)}});
            page.values.push_back({{"kind",optionAt(i,transforms)},{"name",t.title.en},{"name_ru",t.title.ru},{"description",t.summary.en},
                {"grid",t.grid},{"random",t.random},{"styles",std::move(styles)},{"params",std::move(params)}});
        }
    }
    return page.finish(view);
}
J Script::arrange(const J& j,const string& op){
    if(op=="scene.set"){
        auto index=whole(j,"index",0,63);
        auto& scene=p.scenes[index];
        scene.name=word(j,"name",scene.name);
        scene.color=whole(j,"color",-1,7,scene.color);scene.stopEmpty=flag(j,"stop_empty",scene.stopEmpty);
        configure(scene.follow,j);
        return {{"index",index},{"name",scene.name},{"color",scene.color},{"stop_empty",scene.stopEmpty},{"follow",describeFollow(scene.follow)}};
    }
    if(op=="clip.follow"){
        auto [t,c]=clip(j);editable(t.id);
        ensure(c.scene>=0,"Assign a scene before configuring follow actions");
        configure(c.follow,j);
        return {{"id",uid(c.id)},{"scene",c.scene},{"follow",describeFollow(c.follow)}};
    }
    if(op=="macro.variation"){
        auto& b=bus(j);editable(b.id);auto& m=b.macros;
        int mode=choice(j,"mode","store recall morph clear random");
        int index=mode==4?-1:whole(j,"index",0,macroVariants-1);
        auto require=[&](int i){ensure(!m.states[i].name.empty(),"Empty variation slot");};
        if(mode==0)m.store(index,word(j,"name",string{}));
        else if(mode==1){require(index);m.recall(index);}
        else if(mode==2){
            auto to=whole(j,"to",0,macroVariants-1);
            require(index);require(to);m.morph(index,to,float(number(j,"amount",0,1)));
        }else if(mode==3)m.states[index]={};
        else m.randomize(whole(j,"seed",0,2147483647,19),float(number(j,"amount",0,100,15)));
        b.applyMacros();
        J values=J::array();for(auto& d:m.dials)values.push_back(d.value);
        return {{"bus",uid(b.id)},{"index",index},{"values",std::move(values)}};
    }
    if(op=="track.freeze"||op=="track.unfreeze"){
        auto& t=track(j);
        if(op=="track.freeze"){
            editable(t.id);ensure(t.end()>0,"Nothing to freeze");
            ensure(!t.midiOut.enabled()||!t.midiOut.hardwareOnly,"Cannot freeze external MIDI hardware");
            p.capturePlugins(true);
            auto file=freezeTrack(p,t.id,env.paths,destination(),[&](float v){progress(.86f*v);});
            t.frozen=Source::read(file,env.paths.cache,[&](float v){progress(.86f+.14f*v);});
            t.frozenFile=file;
        }else{
            ensure(bool(t.frozen),"This track is not frozen");t.frozen.reset();t.frozenFile.clear();
        }
        return {{"track",uid(t.id)},{"frozen",bool(t.frozen)},{"seconds",t.frozen?t.frozen->duration():0}};
    }
    if(op=="time.edit"||op=="time.consolidate"){
        Edit e;e.a=number(j,"from",0,86400);e.b=number(j,"to",e.a,86400);
        ensure(e.range(),"Empty timeline selection");
        if(op=="time.edit"){
            auto mode=TimeEdit(choice(j,"mode","insert remove repeat"));
            if(mode!=TimeEdit::Insert)ensure(e.b<=p.duration()+.00001,"Range exceeds arrangement length");
            else ensure(e.a<=p.duration(),"Insertion point must be in the arrangement");
            editTime(p,e,mode);
            ensure(p.markers.size()<=50000,"Marker limit reached");
            for(auto& t:p.tracks)ensure(t.clips.size()<=50000,"Clip limit reached");
            return overview(p);
        }
        e.track=track(j).id;e.through=j.contains("through")?track(j,"through").id:e.track;
        auto paths=env.paths;paths.data=destination();
        consolidate(p,e,paths,progress);
        ensure(e.clip!=0,"No active material in range");
        alias(j,e.clip);
        J clips=J::array();
        for(auto& t:p.tracks)for(auto& c:t.clips)if(e.selected(c.id))clips.push_back(clipInfo(c,t.id));
        return {{"clips",std::move(clips)},{"first",uid(e.clip)}};
    }
    if(op=="notes.transform"){
        auto [t,c]=clip(j);editable(t.id);
        ensure(c.midi,"Select a MIDI clip");return transform(*this,c,j);
    }
    ensure(op=="track.copy"||op=="notes.arp","Unknown arrangement operation");
    ensure(p.tracks.size()<maxTracks,"Track limit reached");
    Track out;
    if(op=="track.copy"){
        auto& t=track(j);
        out=duplicateTrack(t,env.paths,p.rate,flag(j,"clips",true));
        out.mute=flag(j,"mute",out.mute);
    }else{
        auto [t,c]=clip(j);editable(t.id);
        ensure(c.midi,"Select a MIDI clip");
        Clip pattern=c;bool found=false;
        for(auto& slot:t.fx)if(slot.type==Fx::Arp&&slot.enabled){
            pattern=bakeArp(pattern,slot,p,c.start);
            found=true;
        }
        ensure(found&&!pattern.notes.empty(),"This clip has no active arpeggiator output");
        out=duplicateTrack(t,env.paths,p.rate,false);
        for(auto& slot:out.fx)if(slot.type==Fx::Arp)slot.enabled=false;
        pattern.id=newId();pattern.name+=" · Arp";
        out.name=pattern.name;
        if(j.contains("clip_as"))alias({{"as",j.at("clip_as")}},pattern.id);
        out.clips.push_back(std::move(pattern));
        if(flag(j,"mute",true))c.muted=true;
    }
    for(auto& m:out.fx)if(m.type==Fx::Plugin){
        ensure(!m.missing(),"Cannot clone an offline plug-in");freshPlugins.insert(m.id);
    }
    alias(j,out.id);out.name=word(j,"name",out.name);
    auto info=busInfo(out,"track");info["clips"]=out.clips.size();
    p.tracks.push_back(std::move(out));
    return info;
}
}

#include "check.hpp"
#include "storage.hpp"

using namespace ml;
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Path inbox=temp.dir/"Inbox",out=temp.dir/path("Готово");
    fs::create_directories(inbox);fs::create_directories(out);
    Project p;p.master.fx.clear();p.title="Signal";p.rate=48000;
    vector<Frame> buf(48000);
    for(int i=0;i<48000;++i)buf[i]={float(.25*std::sin(2*pi*i/48)),0};
    auto input=inbox/"Source.wav";
    {Writer w(input,{Format::Float32,48000,false});w.write(buf);w.finish();}
    p.addTrack("Signal").clips.push_back(Clip::audio(Source::fromPCM(std::move(buf),48000,input)));
    RenderPreset preset;
    preset.settings.report=true;preset.settings.span.tail=.5;preset.mask=(1u<<1)|(1u<<4)|(1u<<6);
    preset.name="Test";preset.target=-18;preset.ceiling=-1.5;
    Preferences a,b;a.renderPresets={preset};a.queueWorkers=3;a.save(dirs);b.read(dirs);
    auto& saved=b.renderPresets.at(0);
    CHECK(b.queueWorkers==3&&saved.count()==3&&saved.mask==preset.mask&&saved.settings.report);
    CHECK(saved.name=="Test"&&saved.settings.span.tail==.5&&saved.target==-18&&saved.ceiling==-1.5);
    RenderQueue q;
    auto complete=[&](int seconds=15){
        auto limit=now()+seconds;
        while(q.pending()&&now()<limit){q.poll(dirs,3);SDL_Delay(2);}
        CHECK(q.pending()==0);
    };
    q.pause(true);
    auto multi=RenderPlan::capture(p,preset,out,false);
    q.add(multi);q.add(multi);
    p.master.volume=-48;
    q.poll(dirs,4);
    CHECK(q.pending()==6&&!q.running());
    JobNumber last=q.jobs().back()->id;
    q.advance(last);CHECK(q.jobs().front()->id==last);
    q.cancel(last);CHECK(q.pending()==5);
    q.retry(last);CHECK(q.pending()==6);
    q.pause(false);q.poll(dirs,3);CHECK(q.running()==3);
    q.pause(true);
    q.cancel(q.jobs()[4]->id);
    q.pause(false);
    complete();
    std::set<Path> names;
    int success=0;
    for(const auto& item:q.jobs()){
        if(item->state==RenderState::Cancelled)continue;
        if(!item->error.empty())std::cerr<<item->error<<std::endl;
        CHECK(item->state==RenderState::Done&&item->result.scan.verified&&!item->plan.mix);
        CHECK(item->result.scan.wet.samplePeak>-15.f&&item->result.scan.wet.seconds>=1.49);
        CHECK(names.insert(item->result.dest).second);
        auto report=item->result.dest;report+=".txt";CHECK(fs::exists(report));++success;
    }
    CHECK(success==5);
    q.clear();
    preset.mask=(1u<<1);preset.settings.span.tail=0;
    auto old=out/"Source - Master.wav";
    saveText(old,"existing file");
    auto missing=inbox/"Missing.wav";
    auto plan=RenderPlan::capture(p,preset,out,true);
    q.add(plan,{missing,input,input});
    complete();
    CHECK(q.jobs()[0]->state==RenderState::Failed);
    CHECK(q.jobs()[1]->state==RenderState::Done&&q.jobs()[2]->state==RenderState::Done);
    CHECK(q.jobs()[1]->result.dest!=q.jobs()[2]->result.dest&&readText(old)=="existing file");
    fs::copy_file(input,missing);q.retry(q.jobs()[0]->id);complete();
    CHECK(q.jobs()[0]->state==RenderState::Done);
    q.clear();
    FolderSource folder;FolderScan snap=FolderSource::read(inbox);
    CHECK(snap.size()==2&&folder.changed(snap,0).empty()&&folder.changed(snap,50).empty());
    snap[input].bytes++;
    CHECK(folder.changed(snap,51).empty());snap[input].bytes++;
    CHECK(folder.changed(snap,52).empty()&&folder.changed(snap,53.999).empty());
    CHECK(folder.changed(snap,54)==vector<Path>{input}&&folder.changed(snap,58).empty());
    bool rejected=false;
    try{q.observe(plan,out);}catch(const Error&){rejected=true;}
    CHECK(rejected);
    q.observe(plan,inbox);
    auto until=now()+10;
    while(!q.initialized()&&now()<until){q.poll(dirs);SDL_Delay(8);}
    CHECK(q.initialized()&&q.jobs().empty());
    auto incoming=inbox/"Incoming.wav";fs::copy_file(input,incoming);
    fs::copy_file(input,inbox/"Ignore-video.mp4");
    while(q.jobs().empty()&&now()<until){q.poll(dirs,1,false);SDL_Delay(12);}
    CHECK(q.jobs().size()==1&&q.jobs().front()->input==incoming);
    q.stopObserving();
    complete();
    CHECK(q.jobs().front()->state==RenderState::Done);
    q.clear();
    p.tracks[0].clips[0].start=60;
    q.add(RenderPlan::capture(p,preset,out,false));
    q.poll(dirs);q.pause(true);q.cancelAll();complete();
    CHECK(q.jobs().front()->state==RenderState::Cancelled);
    for(auto& d:fs::directory_iterator(out))CHECK(!utf8(d.path().filename()).starts_with(".mlq-"));
    std::cout<<"Frozen snapshot, multi-format parallel jobs, publish collisions, retry, pause, cancellation and stable folder input OK\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}

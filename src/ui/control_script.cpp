#include "control_state.hpp"
namespace ml::ui {
using ctl::J;
void Studio::ControlState::sample(int index){
    static constexpr string_view samples[]={
R"([
  { "op": "effect.add", "bus": "master",
    "kind": "eq", "as": "$tone" },
  { "op": "eq.band", "device": "$tone",
    "band": 2, "hz": 310, "db": -1.5, "q": 1.1 },
  { "op": "eq.band", "device": "$tone",
    "band": 7, "type": "high_shelf",
    "hz": 9500, "db": 0.8 }
])",
R"([
  { "op": "mix.store", "index": 0, "name": "A" },
  { "op": "master.assist", "style": "natural",
    "target": -14, "ceiling": -1, "budget": 3 },
  { "op": "mix.store", "index": 1, "name": "B" }
])",
R"([
  { "op": "track.add", "as": "$audio" },
  { "op": "media.import", "track": "$audio",
    "file": "A.wav", "as": "$a" },
  { "op": "media.import", "track": "$audio",
    "file": "B.wav", "as": "$b" },
  { "op": "automix", "clips": ["$a", "$b"],
    "style": "bass", "bars": 8, "level": -16, "find": true }
])",
R"([
  { "op": "automation.write", "target": "volume",
    "bus": "selected_track", "points": [
      { "time": 0, "value": -60, "bend": -0.5 },
      { "time": 2, "value": -4 },
      { "time": 12, "value": -4 },
      { "time": 15, "value": -60 }
    ] }
])",
R"([
  { "op": "effect.add", "bus": "selected_track",
    "kind": "parallel", "as": "$pair" },
  { "op": "effect.add", "bus": "selected_track",
    "kind": "compressor", "as": "$comp",
    "params": { "0": -23, "1": 6, "2": 8 } },
  { "op": "chain.assign", "device": "$comp",
    "parent": "$pair", "branch": "B" }
])",
R"([
  { "op": "clip.stems", "clip": "selected_clip",
    "mode": "vocals", "mute": true,
    "track_as": ["$voice","$backing"], "as": "$stems" },
  { "op": "bus.set", "bus": "$voice", "volume": -1.5 }
])",
R"([
  { "op": "clip.repair", "clip": "selected_clip",
    "mode": "hum", "mains": 50, "harmonics": 6,
    "bandwidth": 1.5, "amount": 0.86 }
])",
R"([
  { "op": "clip.slice", "clip": "selected_clip",
    "as": "$kit", "clip_as": "$pattern", "count": 16,
    "root": 36 },
  { "op": "sample.set", "track": "$kit", "key": 36,
    "name": "01", "fade_out": 2 }
])",
R"([
  { "op": "clip.to_midi", "clip": "selected_clip",
    "mode": "melody", "expression": true, "mute": true,
    "as": "$melody" }
])",
R"([
  { "op": "id.bind", "kind": "track", "index": 0,
    "as": "$a" },
  { "op": "id.bind", "kind": "track", "index": 1,
    "as": "$b" },
  { "op": "track.align", "track": "$b", "anchor": "$a",
    "window_ms": 25 }
])",
R"([
  { "op": "album.set", "artist": "Artist", "title": "Album",
    "date": "2026" },
  { "op": "album.append", "files": ["A.wav","B.wav"],
    "gap": -1, "match": true }
])",
R"([
  { "op": "id.bind", "kind": "track", "index": 0, "as": "$voice" },
  { "op": "id.bind", "kind": "track", "index": 1, "as": "$bed" },
  { "op": "mod.add", "bus": "$bed", "wave": "follower",
    "source": "$voice", "target": "volume",
    "attack": 7, "release": 280, "highpass": 100,
    "floor": -48, "ceiling": -17,
    "relative": true, "low": 0, "high": -8 }
])",
R"([
  { "op": "tempo.replace", "points": [
      { "beat": 0, "bpm": 100, "ramp": true },
      { "beat": 16, "bpm": 128, "numerator": 7, "denominator": 8 },
      { "beat": 30, "bpm": 120, "numerator": 4, "denominator": 4 }
    ], "move_automation": true, "move_markers": true },
  { "op": "marker.add", "bar": 5, "title": "7/8" }
])",
R"([
  { "op": "envelope.set", "clip": "selected_clip", "target": "gain",
    "period": 1, "offset": 0, "enabled": true, "loop": true,
    "points": [
      { "phase": 0, "value": -7, "bend": 0.4 },
      { "phase": 0.36, "value": 0, "bend": -0.2 },
      { "phase": 0.9, "value": 0 },
      { "phase": 1, "value": -7 }
    ] }
])",
R"([
  { "op": "effect.add", "bus": "master", "kind": "spectral",
    "fft": 4096, "as": "$air",
    "params": {
      "0": 0, "1": 47, "2": -52, "3": 2.5,
      "4": 9, "5": 180, "6": 600, "7": 16500,
      "8": 78, "9": 2, "10": 4300, "11": 1.5, "12": 1.2
    } }
])",
R"([
  { "op": "clip.crossfade", "clip": "selected_clip",
    "slide": true, "length": 0.15, "auto": true }
])",
R"([
  { "op": "track.add", "name": "Double", "as": "$double" },
  { "op": "clip.copy", "clip": "selected_clip", "track": "$double",
    "as": "$layer" },
  { "op": "clip.set", "clip": "$layer", "mute": true },
  { "op": "link.set", "name": "A + B",
    "tracks": [ "selected_track", "$double" ], "edges": true,
    "levels": false, "takes": false }
])",
R"([
  { "op": "notes.expression", "clip": "selected_clip",
    "slide": [
      { "phase": 0, "value": 55, "bend": -0.22 },
      { "phase": 0.42, "value": 94, "bend": 0.35 },
      { "phase": 1, "value": 64 }
    ],
    "pressure": [
      { "phase": 0, "value": 0 },
      { "phase": 0.18, "value": 68 },
      { "phase": 0.81, "value": 84, "bend": -0.2 },
      { "phase": 1, "value": 16 }
    ] }
])",
R"([
  { "op": "return.add", "kind": "compressor",
    "as": "$parallel", "name": "Parallel" },
  { "op": "send.set", "bus": "selected_track",
    "destination": "$parallel", "db": -15, "pan": 0, "pre": false },
  { "op": "bus.set", "bus": "$parallel", "volume": -3 }
])",
R"([
  { "op": "gain.ride", "bus": "selected_track", "mode": "balance",
    "amount": 74, "speed": 360, "up": 6, "down": 9,
    "protect": 80, "floor": -51, "headroom": -2 }
])",
R"([
  { "op": "track.add", "instrument": "drums",
    "name": "Kit", "as": "$drums" },
  { "op": "pattern.add", "kit": "$drums", "name": "Kit 01",
    "length": 16, "grid": 4, "as": "$pattern" },
  { "op": "pattern.insert", "pattern": "$pattern",
    "bar": 1, "copies": 4, "link": true }
])",
R"([
  { "op": "mix.balance", "mode": "relative", "scope": "tracks",
    "strength": 60, "limit": 5, "headroom": -3, "floor": -55,
    "verify": true }
])",
R"([
  { "op":"track.add", "name":"Multi", "instrument":"multi", "as":"$multi" },
  { "op":"layer.add", "track":"$multi", "clip":"selected_clip", "root":60, "name":"Soft" },
  { "op":"layer.add", "track":"$multi", "copy":0, "name":"Open" },
  { "op":"layer.map", "track":"$multi", "layout":"velocity", "fade":20 },
  { "op":"layer.set", "track":"$multi", "index":0, "filter":"low_pass", "cutoff":2300, "gain":-3 },
  { "op":"layer.set", "track":"$multi", "index":1, "attack":5, "release":230, "gain":-3 }
])"
    };
    setScript(string(samples[clamp(index,0,int(std::size(samples))-1)]));preset=index;
}
void Studio::ControlState::setScript(string text){
    if(text.size()>262144||text.find('\0')!=string::npos)throw Error(tr("Редактор принимает до 256 КБ текста UTF-8","The editor accepts up to 256 KiB of UTF-8 text"));
    editor.assign(262145,0);std::copy(text.begin(),text.end(),editor.begin());
    preset=-1;++generation;lastCheck.clear();checkVersion.clear();detail.clear();selected.clear();
}
string Studio::ControlState::config(bool json)const{
    if(json)return ctl::encode(J{{"mcpServers",{{"masterlab",{{"command",utf8(binary)},{"args",J::array({"--mcp"})}}}}}},2);
    string result;
#ifdef _WIN32
    result="& '";
    for(char ch:utf8(binary)){if(ch=='\'')result+='\'';result+=ch;}
#else
    result="'";
    for(char ch:utf8(binary)){if(ch=='\'')result+="'\\''";else result+=ch;}
#endif
    return result+"' status";
}
void Studio::ControlState::runEditor(string command){
    try{
        auto data=ctl::parse(editor.data());
        if(data.is_object()&&data.contains("op"))data=J::array({std::move(data)});
        if(data.is_array())data=J{{"ops",std::move(data)}};
        ctl::keys(data,"ops label");
        if(command=="apply"&&lastCheck==editor.data()&&!checkVersion.empty()&&checkVersion!=version())
            throw Error(tr("С момента проверки проект изменился. Проверьте сценарий ещё раз.","Project changed after validation. Run Check again."));
        if(localFiles||access==Access::Files)setFolder(folder);
        data["action"]=command;data["version"]=version();
        if(command=="measure")data["type"]="quality";
        if(command=="stage"&&s.edit.range()&&s.edit.a>=0&&s.edit.b<=s.doc.duration()){
            data["from"]=s.edit.a;data["to"]=std::min(s.edit.b,s.edit.a+120.);
        }
        auto response=request(data,true);
        if(!response.value("ok",false))throw Error(response.value("error",string("Error")));
        selected.clear();
    }catch(const std::exception& e){detail=e.what();success=false;log(command,detail,-1);}
}
void Studio::ControlState::showResult(const string& id){
    for(auto& row:results)if(row.first==id){
        if(!SDL_SetClipboardText(ctl::encode(row.second,2).c_str()))throw Error(SDL_GetError());
        s.message(tr("Результат JSON скопирован","Copied JSON result"));return;
    }
    s.message(tr("Результат недоступен","Result unavailable"),true);
}
void Studio::controlDemo(int page){
    openControl();
    auto& c=*controller;
    c.tab=(page-171)/2;
    if(c.tab==3){
        auto env=c.context(true,true);
        J r=ctl::parse(R"({"action":"stage","label":"A/B","from":0,"to":4.5,"ops":[
          {"op":"effect.add","bus":"master","kind":"eq","as":"$tone"},
          {"op":"eq.band","device":"$tone","band":2,"hz":310,"db":-2.2},
          {"op":"eq.band","device":"$tone","band":7,"type":"high_shelf","hz":9500,"db":1.1},
          {"op":"bus.set","bus":"master","volume":-2.4}
        ]})");
        r["version"]=env.version;
        auto& d=c.draft;
        d.label=tr("Более мягкий мастер","Softer master");
        d.ops=r["ops"];d.local=true;d.version=env.version;d.head=1.46;
        d.outcome=make_shared<ctl::Outcome>(ctl::run(doc,env,r));d.id=d.outcome->data["proposal"];
    }
    if(c.tab==2){
        c.log(tr("Локальный доступ","Local access"),"edit");
        c.log("inspect","tracks");c.log("inspect","devices");
        c.log("check",tr("Проверено операций · 3","Checked 3 operations"));
        c.log("measure","−14.01 LUFS    −1.04 dBTP    5.2 LU LRA");
        c.log("apply",tr("Применено операций · 3","Applied 3 operations"));
    }
}
}

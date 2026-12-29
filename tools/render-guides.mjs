// Optional maintainer utility. Use only a trusted build containing the test fixture.
import {spawnSync} from "node:child_process";
import {copyFileSync, existsSync, mkdirSync, mkdtempSync, readFileSync} from "node:fs";
import {resolve, join} from "node:path";
const bin = resolve(process.argv[2] || (process.platform === "win32" ? "build/bin/MasterLab.exe" : "build/bin/MasterLab"));
const output = resolve(process.argv[3] || "build/guide-images");
const names = new Set(process.argv.slice(4));
const pages = {
  "dj": 96,
  "assistant": 128,
  "templates": 115,
  "library": 110,
  "multirecord": 158,
  "midiout": 161,
  "qc": 140,
  "tuning": 150,
  "analyzer": 123,
  "phase": 156,
  "macros": 91,
  "queue": 83,
  "performance": 154,
  "parallel": 163,
  "control": 171,
  "motion": 179,
  "tempo": 187,
  "curves": 193,
  "interface": 201,
  "spectrumfx": 213,
  "limiting": 221,
  "fades": 229,
  "links": 237,
  "expression": 243,
  "sends": 249,
  "rider": 257,
  "surface": 263,
  "writer": 269,
  "patterns": 275,
  "balance": 283,
  "zones": 289,
  "projectmedia": 299,
  "imaging": 307,
  "peaks": 313,
  "sonogram": 319,
  "field": 325,
  "replay": 331,
  "graphics": 335,
  "cues": 339,
  "pluginlog": 345,
  "plugpresets": 349,
  "navigator": 355,
  "archive": 359,
  "review": 177
};
const items = [["studio",[1,17],1536,940], ...Object.entries(pages).map(([name,i])=>["view-"+name,[i,i+1],1366,768])];
const env={...process.env, MASTERLAB_CHECK_GUIDE:"1",MASTERLAB_TEST_EDITOR:"1",MASTERLAB_TEST_HIDDEN:"1"};
if(!existsSync(bin))throw Error("Build the app and bundled test fixtures first");
if(!existsSync(join(bin,"..","fixture3.vst3"))&&!names.size)throw Error("Missing test plug-in fixture3");
mkdirSync(output,{recursive:true});
const temp=mkdtempSync(join(output,"preview-"));
let failed=0, rendered=0;
for(const [base,ids,w,h] of items){
    if(names.size&&!names.has(base)&&!names.has(base.replace(/^view-/,"")))continue;
    let ok=true;
    const runs=ids[1]===ids[0]+1?[[ids[0],ids[1]]]:ids.map(i=>[i,i]);
    for(const [a,b] of runs){
        const result=spawnSync(bin,["--snapshot",temp,w,h,a,b].map(String),{env,windowsHide:true,encoding:"utf8",timeout:120000});
        if(result.status!==0){ok=false;console.error(base,"failed",result.status,result.error?.message||result.stderr);}
    }
    if(!ok){failed++;continue;}
    for(const [j,id] of ids.entries()){
        const pic=join(temp,String(id).padStart(2,"0")+".png");
        const png=readFileSync(pic);
        if(png.readUInt32BE(0)!==0x89504E47||png.readUInt32BE(16)!==w||png.readUInt32BE(20)!==h)throw Error("Invalid screenshot "+id);
        copyFileSync(pic,join(output,base+"-"+(j?"EN":"RU")+".png"));
        ++rendered;
    }
    console.log("OK",base);
}
console.log(rendered,"screenshots written.",failed,"failed.");
if(failed||!rendered)process.exitCode=1;

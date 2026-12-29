// Check only the Git index (default) or a specific commit. Never print matched text.
// Uses Git and stock Node.js. This is a maintainer tool, independent of the app.
import {spawnSync} from "node:child_process";
import {createHash} from "node:crypto";
import {posix} from "node:path";
const run=(args,input)=>{
    const r=spawnSync("git",args,{input,maxBuffer:160*1024*1024,windowsHide:true});
    if(r.error||r.status)throw Error("git "+args[0]+" failed");
    return r.stdout;
};
const ref=process.argv[2];
if(ref&&!/^[a-zA-Z0-9][a-zA-Z0-9_./^-]*$/.test(ref))throw Error("Use a commit or branch name");
const tree=ref?run(["rev-parse","--verify",ref+"^{tree}"]).toString().trim():run(["write-tree"]).toString().trim();
const list=run(["ls-tree","-rz",tree]).toString().split("\0").filter(Boolean).map(line=>{
    const i=line.indexOf("\t"),[mode,kind,id]=line.slice(0,i).split(" ");
    return {mode,kind,id,file:line.slice(i+1)};
});
const allowed=/^(?:\.gitattributes|\.gitignore|CMakeLists\.txt|README\.md|CONTRIBUTING\.md|LICENSE(?:\.md|\.txt)?|(?:src|tests|tools|third_party|docs|licenses|installer|assets)\/.+)$/;
const blocked=/\.(?:exe|dll|so|dylib|vst3?|onnx|pfx|p12|key|pem|mlab|mlp|mlfx|mldj|wav|mp3|mov|mp4|flac|ogg|m4a|mid|midi|aiff?|vstpreset|fxp|zip|log|pdb|tmp|user|bak)$/i;
const fingerprints=[
    ["home path",/\b[A-Za-z]:[\\/]+Users[\\/]+[a-z\d._-]+[\\/]|\/(?:home|Users)\/[a-z\d._-]+\//i],
    ["private key",/-----BEGIN (?:OPENSSH |EC |RSA |DSA |ENCRYPTED )?PRIVATE KEY-----/],
    ["access token",/\b(?:gh[pousr]_[a-zA-Z0-9]{28,}|github_pat_[a-zA-Z0-9_]{40,}|sk-[a-zA-Z0-9_-]{32,}|AKIA[A-Z0-9]{16})\b/],
    ["credential in URL",/https?:\/\/[^/\s"']{2,64}:[^\s/"']{6,}@/],
    ["credential assignment",/\b(?:api_key|access_token|client_secret|password)["']?\s*[:=]\s*["'][^\s"']{12,}["']/i]
];
const names=new Set(),sources=new Map(),errors=[];
for(const {mode,kind,file} of list){
    if(kind!=="blob"||!["100644","100755"].includes(mode)||!allowed.test(file)||blocked.test(file)||
        /(^|\/)(?:\.env(?:\..*)?|\.git|\.tools|node_modules|\.cache)(?:\/|$)/i.test(file))errors.push("unexpected file "+file);
    if(names.has(file.toLowerCase()))errors.push("case collision "+file);
    names.add(file.toLowerCase());
}
if(errors.length){console.error(errors.join("\n"));process.exit(1);}
const raw=run(["cat-file","--batch"],list.map(x=>x.id).join("\n")+"\n");
let offset=0;
for(const {file,id} of list){
    let end=raw.indexOf(10,offset);
    const [sha,type,length]=raw.subarray(offset,end).toString().split(" ");
    if(sha!==id||type!=="blob")throw Error("Invalid object at "+file);
    const blob=raw.subarray(end+1,end+1+Number(length));
    offset=end+2+Number(length);
    if(blob.length>24*1024*1024)errors.push("large file "+file);
    if(/^third_party\/packages\/[^/]+\.tar\.(gz|xz)$/.test(file)){
        sources.set(posix.basename(file),createHash("sha256").update(blob).digest("hex"));continue;
    }
    if(/^assets\/[^/]+\.(png|ttf)$|^installer\/MasterLab\.(ico|icns)$/.test(file))continue;
    if(blob.includes(0)){errors.push("unreviewed binary "+file);continue;}
    const source=blob.toString("utf8");
    for(const [label,pattern] of fingerprints)if(pattern.test(source))errors.push(label+" in "+file);
    if(file==="third_party/packages/SHA256SUMS")sources.set("manifest",source);
    if(/^assets\/Studio-.+\.json$/.test(file))try{JSON.parse(source);}catch{errors.push("invalid example "+file);}
    if(/^(?:docs\/|README|CONTRIBUTING).*\.md$/.test(file)){
        for(const [,url] of source.matchAll(/\]\(([^)]+)\)/g)){
            if(url.startsWith("#")||/^https?:/.test(url))continue;
            const target=posix.join(posix.dirname(file),decodeURIComponent(url.split("#")[0]));
            if(!list.some(f=>f.file===target))errors.push("missing document link "+target+" in "+file);
        }
    }
    if(/^assets\/(Guide|Control)-..\.html$/.test(file)){
        for(const [,url] of source.matchAll(/(?:src|href)="([^"]+)"/g)){
            if(url.startsWith("https://"))continue;
            if(url.startsWith("#")){
                if(!source.includes('id="'+url.slice(1)+'"'))errors.push("missing local anchor in "+file);
            }else if(!list.some(f=>f.file===posix.normalize("assets/"+url.split("#")[0])))errors.push("missing asset in "+file);
        }
    }
}
const manifest=sources.get("manifest")||"";
sources.delete("manifest");
const records=manifest.trim().split(/\r?\n/);
if(!manifest||records.length!==sources.size)errors.push("archive manifest mismatch");
for(const line of records){
    const [expected,name]=line.split(/ +/);
    if(!name||sources.get(name)!==expected)errors.push("archive mismatch "+name);
    sources.delete(name);
}
if(sources.size)errors.push("unlisted source package");
for(const file of ["README.md","CMakeLists.txt","src/main.cpp","licenses/Third-party.txt","tests/studio.cpp",
    "assets/Guide-RU.html","assets/Guide-EN.html","assets/Control-RU.html","assets/Control-EN.html"]){
    if(!list.some(x=>x.file===file))errors.push("missing "+file);
}
if(errors.length){console.error(errors.join("\n"));process.exit(1);}
console.log("Checked",tree,list.length,"files,",records.length,"source archives and local guide links.");

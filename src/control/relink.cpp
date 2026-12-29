#include "session.hpp"
#include "project_media.hpp"

namespace ml::ctl {
J Script::mediaView()const{
    Page page(request);
    int missing=0,uses=0;
    for(auto& row:media::inventory(p)){
        missing+=row.missing;uses+=row.uses;
        if(!page.next())continue;
        J roles=J::array();
        for(int i=0;i<int(media::Role::Count);++i)if(row.has(media::Role(i)))roles.push_back(media::tag(media::Role(i)));
        page.values.push_back({{"asset",row.key.id()},{"file",utf8(row.key.file.filename())},{"stream",row.key.stream},
            {"cover",row.key.cover},{"uses",row.uses},{"roles",std::move(roles)},{"missing",row.missing},
            {"fingerprinted",bool(row.stamp.code)},{"bytes",row.stamp.bytes},{"rate",row.stamp.rate},{"frames",row.stamp.count},
            {"duration",row.stamp.duration()},{"min_duration",row.required}});
    }
    auto data=page.finish("media");
    data["missing"]=missing;data["uses"]=uses;
    return data;
}
J Script::mediaRepair(const J& j,const string& op){
    auto rows=media::inventory(p);
    media::Plan plan;
    J result;
    if(op=="media.locate"){
        auto scan=media::locate(rows,exchange(),env.paths,false,progress,[&](const Path& f){
            try{
                bool image=ext(f)==".png"||ext(f)==".jpg"||ext(f)==".jpeg";
                return sourcePath({{"file",utf8(f.filename())}},image)==f;
            }catch(const std::exception&){return false;}
        });
        ensure(!scan.verified.empty(),"No exact match found in the exchange folder. Use media.relink to select a file explicitly");
        plan=std::move(scan.verified);
        result={{"checked",scan.read},{"errors",scan.errors},{"duplicates",scan.duplicates},{"truncated",scan.truncated}};
    }else{
        const auto asset=word(j,"asset",80);
        auto it=std::find_if(rows.begin(),rows.end(),[&](auto& a){return a.key.id()==asset;});
        ensure(it!=rows.end(),"Unknown asset. Inspect media to get its current ID");
        auto f=sourcePath(j,it->key.cover);
        int stream=whole(j,"stream",0,it->key.cover?0:127,it->key.stream);
        auto choice=media::preview(*it,f,env.paths,stream,progress);
        ensure(flag(j,"allow_different",false)||choice.verified,
               "Source content differs or cannot be verified. Explicit allow_different required");
        result={{"asset",asset},{"verified",choice.verified},{"uses",it->uses},{"file",utf8(choice.to.file.filename())},
                {"new_asset",choice.to.id()},{"stream",stream}};
        plan.emplace(it->key,std::move(choice));
    }
    p=media::linked(std::move(p),plan);
    int missing=0;
    for(auto& a:media::inventory(p))missing+=a.missing;
    result["relinked"]=plan.size();result["missing"]=missing;
    return result;
}
}

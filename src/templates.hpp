#pragma once
#include "storage.hpp"

namespace ml {
enum class Workspace:int {Master,Beat,Poly,Mix,Vocals,Live,Speech,Picture,Count};
struct TemplateInfo {
    Text title,summary,tip;
    int color;
};
const TemplateInfo& starterInfo(Workspace);
Project createStarter(Workspace,const Preferences&);
Project extractLayout(Project source,bool keepClips);
Path storeTemplate(Project,const Paths&,string name,bool keepClips,const Progress& cb={});
vector<Path> userTemplates(const Paths&);
}

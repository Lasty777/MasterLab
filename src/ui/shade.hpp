#pragma once
#include "canvas.hpp"

namespace ml::ui {
// Use a single shared strip of triangles for a continuous antialiased curve.
inline void shade(ImDrawList* dl,const V* points,int count,float base,C top,C bottom){
    if(count<2)return;
    const auto uv=ImGui::GetFontTexUvWhitePixel();
    dl->PrimReserve((count-1)*6,count*2);
    auto idx=dl->_VtxCurrentIdx;
    for(int i=0;i<count;++i){
        dl->PrimWriteVtx(points[i],uv,top);
        dl->PrimWriteVtx({points[i].x,base},uv,bottom);
        if(i+1<count){
            dl->PrimWriteIdx(ImDrawIdx(idx));dl->PrimWriteIdx(ImDrawIdx(idx+2));dl->PrimWriteIdx(ImDrawIdx(idx+1));
            dl->PrimWriteIdx(ImDrawIdx(idx+2));dl->PrimWriteIdx(ImDrawIdx(idx+3));dl->PrimWriteIdx(ImDrawIdx(idx+1));
            idx+=2;
        }
    }
}
}

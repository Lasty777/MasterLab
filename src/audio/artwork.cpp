#include "artwork.hpp"
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_MAX_DIMENSIONS 8192
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include <stb/stb_image.h>

namespace ml {
namespace {
string u32be(uint32_t v){
    char b[]={char(v>>24),char(v>>16),char(v>>8),char(v)};
    return {b,4};
}
string u32le(uint32_t v){
    char b[]={char(v),char(v>>8),char(v>>16),char(v>>24)};
    return {b,4};
}
string encoded64(string_view bytes){
    constexpr char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    string output;
    output.reserve((bytes.size()+2)/3*4);
    for(size_t i=0;i<bytes.size();i+=3){
        uint32_t v=uint32_t(uint8_t(bytes[i]))<<16;
        if(i+1<bytes.size())v|=uint32_t(uint8_t(bytes[i+1]))<<8;
        if(i+2<bytes.size())v|=uint8_t(bytes[i+2]);
        output+=alphabet[v>>18];output+=alphabet[(v>>12)&63];
        output+=i+1<bytes.size()?alphabet[(v>>6)&63]:'=';
        output+=i+2<bytes.size()?alphabet[v&63]:'=';
    }
    return output;
}
string flacPicture(const Artwork& art){
    // RFC 9639 section 8.8. Type 3 is the front cover.
    return u32be(3)+u32be(uint32_t(std::strlen(art.mime())))+art.mime()+u32be(0)+
        u32be(art.width)+u32be(art.height)+u32be(art.bits)+u32be(0)+u32be(uint32_t(art.encoded.size()))+art.encoded;
}
string id3Picture(const Artwork& art){
    // ID3v2.3 APIC payload, Latin-1 MIME type, empty description. The
    // enclosing tag uses a synchsafe size, frame sizes are big-endian.
    string header=string("\0",1)+art.mime()+string("\0\3\0",3);
    uint32_t n=uint32_t(header.size()+art.encoded.size()),size=n+10;
    string tag("ID3\3\0\0",6);
    for(int k:{21,14,7,0})tag+=char((size>>k)&127);
    tag+="APIC"+u32be(n)+string(2,'\0')+header;
    tag+=art.encoded;
    return tag;
}
}
shared_ptr<const Artwork> readArtwork(const Path& file){
    auto f=ext(file);
    if(f!=".png"&&f!=".jpg"&&f!=".jpeg"&&f!=".jfif")
        throw Error(tr("Выберите обложку в PNG или JPEG","Choose a PNG or JPEG cover"));
    auto art=make_shared<Artwork>();
    if(!fs::is_regular_file(file)||fs::file_size(file)>12u*1024u*1024u)
        throw Error(tr("Для обложки нужен файл до 12 МБ","Choose a cover up to 12 MB"));
    art->encoded=readText(file,12u*1024u*1024u);
    int w=0,h=0,n=0,size=int(art->encoded.size());
    const auto* p=reinterpret_cast<const stbi_uc*>(art->encoded.data());
    if(size<12||!stbi_info_from_memory(p,size,&w,&h,&n)||w<=0||h<=0||w>8192||h>8192||int64_t(w)*h>25000000)
        throw Error(tr("Проверьте изображение. Максимум 25 Мп и 8192 пикселя по стороне.",
                       "Invalid cover. Use up to 25 MP and 8192 pixels per side."));
    art->jpeg=p[0]==255&&p[1]==216;
    art->bits=n*(stbi_is_16_bit_from_memory(p,size)?16:8);
    auto pixels=std::unique_ptr<stbi_uc,decltype(&stbi_image_free)>(stbi_load_from_memory(p,size,&w,&h,&n,4),stbi_image_free);
    if(!pixels)throw Error(tr("Не удалось прочитать обложку","The cover image cannot be decoded"));
    art->width=w;art->height=h;
    double zoom=std::min(1.,500./std::max(w,h));
    int tw=art->previewW=std::max(1,int(w*zoom)),th=art->previewH=std::max(1,int(h*zoom));
    art->preview.resize(tw*th);
    for(int y=0;y<th;++y)for(int x=0;x<tw;++x){
        uint32_t rgb[3]{},den=0;
        for(int j=y*h/th;j<(y+1)*h/th;++j)for(int i=x*w/tw;i<(x+1)*w/tw;++i){
            auto* rgba=pixels.get()+4*(i+w*j);
            for(int k=0;k<3;++k)rgb[k]+=(rgba[k]*rgba[3]+20u*(255-rgba[3]))/255;
            ++den;
        }
        art->preview[x+y*tw]=0xff000000u|(rgb[0]/den)|((rgb[1]/den)<<8)|((rgb[2]/den)<<16);
    }
    return art;
}

CoverTags::CoverTags(const Paths& paths,shared_ptr<const Artwork> artwork,int format):
    art(std::move(artwork)),image(Path{}),comment(Path{}){
    if(!art||format<3)return;
    auto block=flacPicture(*art);
    if(format==13||format==17||format==18||format==21||format==22){
        comment.name=paths.cache/("cover-"+std::to_string(newId())+".txt");
        saveText(comment.name,"METADATA_BLOCK_PICTURE="+encoded64(block));
    }else{
        // A short, silent FLAC is a local carrier for the encoded image. The
        // converter only copies its picture stream, never the carrier audio.
        image.name=paths.cache/("cover-"+std::to_string(newId())+".flac");
        Writer seed(image.name,{Format::Flac16,44100,false},1024);
        std::array<Frame,1024> blank{};
        seed.write(blank);seed.finish();
        auto bytes=readText(image.name);
        if(bytes.size()<42||!bytes.starts_with("fLaC")||(bytes[4]&127)!=0||bytes[7]!=34)
            throw Error(tr("Ошибка контейнера обложки","Could not prepare artwork stream"));
        uint32_t flag=uint8_t(bytes[4])&128;
        bytes[4]=0;
        bytes.insert(42,u32be(((flag|6)<<24)|uint32_t(block.size()))+block);
        saveText(image.name,bytes);
    }
}
vector<string> CoverTags::inputs(string_view suffix)const{
    if(!art||suffix==".wav")return {"-map","0:a:0"};
    if(!comment.name.empty())return {"-map","0:a:0","-/metadata",utf8(comment.name)};
    if(image.name.empty())return {"-map","0:a:0"};
    return {"-protocol_whitelist","file,pipe","-i",utf8(image.name),"-map","0:a:0","-map","1:v:0","-c:v","copy","-disposition:v:0","attached_pic",
            "-metadata:s:v:0","title=Album cover","-metadata:s:v:0","comment=Cover (front)"};
}
void CoverTags::finishWave(const Path& file)const{
    if(!art)return;
    auto bytes=fs::file_size(file);
    std::fstream f(file,std::ios::binary|std::ios::in|std::ios::out);
    char header[16]{};f.read(header,16);
    bool large=std::memcmp(header,"RF64",4)==0&&std::memcmp(header+12,"ds64",4)==0;
    if(!f||(!large&&std::memcmp(header,"RIFF",4))||std::memcmp(header+8,"WAVE",4))
        throw Error(tr("Некорректный заголовок WAV","Unexpected WAV header"));
    auto tag=id3Picture(*art);
    uint64_t updated=bytes+tag.size()+(tag.size()%2);
    if(!large&&updated>0xfffffffeu)
        throw Error(tr("С обложкой размер RIFF превышает 4 ГБ","Cover would exceed the 4 GB RIFF limit"));
    f.seekp(0,std::ios::end);
    auto chunk="id3 "+u32le(uint32_t(tag.size()));
    f.write(chunk.data(),8);f.write(tag.data(),std::streamsize(tag.size()));
    if(tag.size()%2)f.put(0);
    f.seekp(large?20:4);
    f.write(u32le(uint32_t(updated)).data(),4);
    if(large)f.write(u32le(uint32_t(updated>>32)).data(),4);
    f.close();
    if(!f)throw Error(tr("Не удалось записать обложку WAV","Cannot write WAV artwork"));
}
}
#include "studio.hpp"

namespace ml::ui {
void Studio::importArt(Path file){
    job(tr("Загружаю обложку","Loading artwork"),[this,file](const Progress& cb)->Action{
        try{
            auto art=readArtwork(file);
            progress(cb,1);
            return [this,file,art=std::move(art)]{
                rememberChange(tr("Обложка альбома","Album cover"));
                doc.album.artwork=art;doc.album.artFile=fs::absolute(file);
                albumPage=2;show(Window::Album);
            };
        }catch(const Cancelled&){return [this]{show(Window::Album);};}
        catch(const std::exception& e){return [this,msg=string(e.what())]{show(Window::Album);message(msg,true,6);};}
    });
}
void Studio::artworkPanel(R b){
    auto& album=doc.album;
    auto& art=album.artwork;
    auto selectFile=[this]{
        choose(Pick::Open,tr("Изображения","Images"),"png;jpg;jpeg;jfif",
               doc.album.artFile.empty()?prefs.mediaPath:doc.album.artFile.parent_path(),false,
               [this](Files files){importArt(files.front());});
    };
    auto card=b.sub(0,60,350,350);
    box(card,pal.graph,8);
    if(art){
        if(!backend.preview||shownArt.lock()!=art){
            backend.setPicture(art->previewW,art->previewH,art->preview);shownArt=art;
        }
        float scale=328.f/std::max(art->width,art->height),w=art->width*scale,h=art->height*scale;
        R area{card.cx()-w*.5f,card.cy()-h*.5f,w,h};
        if(backend.preview)dl->AddImage(ImTextureRef(ImTextureID(intptr_t(backend.preview))),area.a(),area.b());
    }else{
        glyph(card.sub(0,92,card.w,71),ic::ImagePlus,pal.accent,45);
        text(card.sub(0,172,card.w,26),tr("Перетащите обложку сюда","Drop your cover here"),17,pal.ink,Strong,Center);
        text(card.sub(0,206,card.w,24),tr("или выберите файл","or click to choose a file"),14,pal.muted,Regular,Center);
    }
    if(hot(card)){pointer();outline(card,pal.accent,8);hint(card,utf8(album.artFile));}
    if(hit(card))selectFile();
    auto side=b.sub(383,67,b.w-383,340);
    text(side.top(30),album.title.empty()?doc.title:album.title,21,pal.ink,Strong);
    text(side.sub(0,37,side.w,25),album.artist.empty()?tr("Исполнитель не указан","No artist specified"):album.artist,15,pal.text);
    box(side.sub(0,80,side.w,1),pal.line);
    auto label=album.artFile.empty()?tr("Добавьте PNG или JPEG","Choose a PNG or JPEG"):utf8(album.artFile.filename());
    text(side.sub(0,101,side.w,24),label,16,pal.ink,Strong);hint(side.sub(0,101,side.w,24),utf8(album.artFile));
    string detail=art?fmt("%d × %d px     ·     %s     ·     %.2f MB",art->width,art->height,art->jpeg?"JPEG":"PNG",art->encoded.size()/1048576.):
        album.artFile.empty()?tr("До 12 МБ, 25 Мп и 8192 пикселей по стороне","Up to 12 MB, 25 MP and 8192 pixels per side"):
            tr("Файл не найден. Выберите его заново.","Missing image. Relink it to continue.");
    text(side.sub(0,135,side.w,24),detail,13,art?pal.mint:pal.gold,Mono);
    paragraph(side.sub(0,180,side.w,91),tr(
        "Встроить в общий WAV и каждый трек альбома. Программа также положит обложку в папку выпуска. Файл копируется вместе с метаданными, включая EXIF, если они есть.",
        "The cover is embedded in the master WAV and each album track. A separate copy goes into the release folder. Image data is preserved, including any EXIF information."),14,pal.muted);
    if(button(side.foot(37).left(214),ic::ImagePlus,art?tr("Заменить обложку","Replace cover"):tr("Выбрать обложку","Choose cover"),Active,{},14))selectFile();
    if(button(side.foot(37).end(211),ic::Trash2,tr("Убрать из альбома","Remove from album"),art||!album.artFile.empty()?Fill:Disabled,{},14)){
        rememberChange(tr("Убрать обложку","Remove cover"));album.artFile.clear();art.reset();shownArt.reset();
    }
    auto foot=b.foot(36);
    box(foot.top(1).shift(0,-16),pal.line);
    text(foot.left(590),tr("Показ обложек WAV зависит от проигрывателя","WAV cover display depends on the player"),13,pal.muted);
    if(button(foot.end(235),ic::ListMusic,tr("К меткам и экспорту","Tracks and export"),Primary,{},14))albumPage=0;
}
}
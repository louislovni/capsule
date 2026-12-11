// GPL-3.0. The cartridge's map for the HUD's minimap and Capsule's assistant (its places).
#include "map_view.h"
#include "data_gen.h"
#include "companion_style.h"
#include <string_view>
#include <algorithm>
extern "C" {
#include "pd_canvas.h"
}

namespace {
bool has_art(const DsMapArt& art){
  return art.width>0&&art.height>0&&art.background.size()==size_t(art.width)*art.height;
}
struct MapHead {
  const std::vector<uint32_t>* pixels=nullptr;
  int size=0;
};
MapHead head(const DsCompanion& s,const DsMapArt& art){
  const bool unova=ds_unova(s.game);
  const unsigned index=unova?0:s.playerGender==1?1:0;
  return index<art.heads.size()?MapHead{&art.heads[index],unova?48:16}:MapHead{};
}
const char* map_label(const DsCompanion& s,int x,int y){
  using namespace pd_ds_data;
  if(s.game==DsGame::Platinum)return ds_map_name(ds_map_section(x,y));
  if(s.game==DsGame::Johto&&x>=0&&x<47&&y>=0&&y<20){
    const unsigned id=pgGrid[y*47+x];
    return id<std::size(pgPlaces)?pgPlaces[id]:"";
  }
  if(ds_unova(s.game)){
    const bool sequel=ds_unova_sequel(s.game);
    const auto* points=sequel?sequelMapPoints:unovaMapPoints;
    const size_t count=sequel?std::size(sequelMapPoints):std::size(unovaMapPoints);
    for(size_t i=0;i<count;++i)if(points[i][2]/8==x&&points[i][3]/8==y)return ds_place(points[i][0],s.game);
  }
  return "";
}
void map_head(pd_canvas* c,const DsCompanion& s,const DsMapArt& art,int x,int y){
  const auto sprite=head(s,art);
  if(!sprite.pixels)return;
  for(int row=0;row<sprite.size;++row)for(int col=0;col<sprite.size;++col){
    const auto p=(*sprite.pixels)[row*sprite.size+col];
    if(p>>24)pd_fill(c,x-sprite.size/2+col,y-sprite.size/2+row,1,1,p&0xffffff);
  }
}
}

DsMapPosition ds_map_cursor_max(DsGame game){
  if(game==DsGame::Johto)return {46,19};
  if(ds_unova(game))return {31,20};
  return {29,29};
}


DsMapPosition ds_map_position(const DsCompanion& s){
  using namespace pd_ds_data;
  if(s.mapX<0||s.mapY<0)return {};
  if(s.game==DsGame::Platinum)return {int(mapOriginX)+s.mapX*int(mapTile)+3,int(mapOriginY)+s.mapY*int(mapTile)+3};
  if(ds_unova(s.game)){
    const bool sequel=ds_unova_sequel(s.game);
    const auto* zones=sequel?sequelMapZones:unovaMapZones;
    const size_t count=sequel?std::size(sequelMapZones):std::size(unovaMapZones);
    if(size_t(s.map)>=count||zones[s.map]<0)return {};
    const auto& p=(sequel?sequelMapPoints:unovaMapPoints)[zones[s.map]];
    return {p[2],p[3]};
  }
  return {s.mapX*8+4,s.mapY*8+4};
}



void ds_draw_minimap(pd_canvas* c,const DsCompanion& s,const DsMapArt& art,int x,int y,int w,int h){
  const auto player=ds_map_position(s);
  if(!has_art(art)||player.x<0||player.y<0)return;
  w=std::min(w,art.width);h=std::min(h,art.height);
  const int left=std::clamp(player.x-w/2,0,art.width-w);
  const int top=std::clamp(player.y-h/2,0,art.height-h);
  for(int row=0;row<h;++row)for(int col=0;col<w;++col)
    pd_fill(c,x+col,y+row,1,1,art.background[(top+row)*art.width+left+col]&0xffffff);
  pd_clip(c,x,y,w,h);
  map_head(c,s,art,x+player.x-left,y+player.y-top);
  pd_unclip(c);
}

std::string ds_map_place_at(const DsCompanion& s,int px,int py){
  using namespace pd_ds_data;
  const auto bounds=ds_map_cursor_max(s.game);
  int best=1<<30;std::string name;
  for(int y=0;y<=bounds.y;++y)for(int x=0;x<=bounds.x;++x){
    const std::string_view label=map_label(s,x,y);
    if(label.empty())continue;
    int cx=x*8+4,cy=y*8+4;
    if(s.game==DsGame::Platinum){cx=int(mapOriginX)+x*int(mapTile)+3;cy=int(mapOriginY)+y*int(mapTile)+3;}
    const int d=(cx-px)*(cx-px)+(cy-py)*(cy-py);
    if(d<best){best=d;name=std::string(label);}
  }
  return best<=12*12?name:std::string();
}

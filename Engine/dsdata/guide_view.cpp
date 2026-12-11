// GPL-3.0. The DS games' wild monsters by place and time (the HUD's WILD, Capsule's assistant), their encounter rates
// and FLY's places: the same sets as Android's.
#include "guide_view.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string_view>
extern "C" {
#include "pd_tables.h"
}

namespace ds_guide_data {
using Encounter=DsGuideEncounter;
struct Location {int key,offset,count;};
}
#include "guide_gen.h"

namespace {
using namespace ds_guide_data;
template<size_t N>
constexpr DsWildRates rates(const int32_t (&data)[N]){
  static_assert(N%3==0);
  return {data,int(N/3)};
}
template<size_t N>
DsGuideHere here(const Location (&locations)[N],const Encounter* entries,int key){
  const auto end=std::end(locations);
  const auto match=std::lower_bound(std::begin(locations),end,key,[](const Location& p,int n){return p.key<n;});
  return match!=end && match->key==key ? DsGuideHere{entries+match->offset,match->count}:DsGuideHere{};
}
constexpr const char* methods[]={"LAND","DARK GRASS","RUSTLING GRASS","SURF","RIPPLING WATER",
  "SUPER ROD","RIPPLING FISHING","OLD ROD","GOOD ROD","ROCK SMASH"};

}

DsWildRates ds_wild_rates(DsGame game,int month,bool soulSilver){
  using namespace ds_guide_data;
  const int season=(std::clamp(month,1,12)-1)%4;
  switch(game){
    case DsGame::Platinum:return rates(ptRates0);
    case DsGame::Johto:return soulSilver?rates(ssRates0):rates(hgRates0);
    case DsGame::Black:{
      constexpr DsWildRates seasons[]={rates(blackRates0),rates(blackRates1),rates(blackRates2),rates(blackRates3)};
      return seasons[season];
    }
    case DsGame::White:{
      constexpr DsWildRates seasons[]={rates(whiteRates0),rates(whiteRates1),rates(whiteRates2),rates(whiteRates3)};
      return seasons[season];
    }
    case DsGame::Black2:{
      constexpr DsWildRates seasons[]={rates(black2Rates0),rates(black2Rates1),rates(black2Rates2),rates(black2Rates3)};
      return seasons[season];
    }
    case DsGame::White2:{
      constexpr DsWildRates seasons[]={rates(white2Rates0),rates(white2Rates1),rates(white2Rates2),rates(white2Rates3)};
      return seasons[season];
    }
    default:return {};
  }
}

const std::vector<DsFlySpot>& ds_fly_spots(DsGame game){
  using namespace ds_guide_data;
  static const std::vector<DsFlySpot> platinum(std::begin(platinumFly),std::end(platinumFly));
  static const std::vector<DsFlySpot> johto(std::begin(heartgoldFly),std::end(heartgoldFly));
  static const std::vector<DsFlySpot> black(std::begin(blackFly),std::end(blackFly));
  static const std::vector<DsFlySpot> white(std::begin(whiteFly),std::end(whiteFly));
  static const std::vector<DsFlySpot> white2(std::begin(white2Fly),std::end(white2Fly));
  static const std::vector<DsFlySpot> empty;
  switch(game){
    case DsGame::Platinum:return platinum;
    case DsGame::Johto:return johto;
    case DsGame::Black:return black;
    case DsGame::White:return white;
    case DsGame::White2:return white2;
    default:return empty;
  }
}

bool ds_fly_unlocked(const DsCompanion& s,const DsFlySpot& spot){
  if(spot.flag<0 || !ds_event_flag(s,spot.flag))return false;
  if(s.game!=DsGame::Johto || spot.region==2 || s.mapX<0 || s.mapY<2)return true;
  // Android's Pokégear region rule uses the cartridge Y, two cells above the rendered map Y.
  const int x=s.mapX,y=s.mapY-2;
  const int here=x<=21 || (x==25 && y==8)?0:x==28 && (y==6 || (y>=9 && y<=12))?2:1;
  return here==2 || spot.region==here;
}


const char* ds_guide_method(int method){return methods[method];}
DsGuideHere ds_guide_here(DsGame game,int map,int hour,int month,bool soulSilver){
  using namespace ds_guide_data;
  if(map<0 || map>65535 || hour<0 || hour>23 || month<1 || month>12)return {};
  const int time=hour>=4 && hour<10?0:hour>=10 && hour<20?1:2;
  const int key=map*4+(ds_unova(game)?(month-1)%4:time);
  switch(game){
    case DsGame::Platinum:return here(ptLocations,ptEncounters,key);
    case DsGame::Johto:return soulSilver?here(ssLocations,ssEncounters,key):here(hgLocations,hgEncounters,key);
    case DsGame::Black:return here(blackLocations,blackEncounters,key);
    case DsGame::White:return here(whiteLocations,whiteEncounters,key);
    case DsGame::Black2:return here(black2Locations,black2Encounters,key);
    case DsGame::White2:return here(white2Locations,white2Encounters,key);
    default:return {};
  }
}
DsGuideHere ds_guide_here(const DsCompanion& s,bool soulSilver){
  const auto now=std::time(nullptr);
  std::tm local{};
  return localtime_r(&now,&local)?ds_guide_here(s.game,s.map,local.tm_hour,local.tm_mon+1,soulSilver):DsGuideHere{};
}

// GPL-3.0. The DS core's own settings (<save dir>/capsule-ds/settings.ini): the HUD's, the layout, the buttons. Once the
// settings of PokeDaisy's DS companion, whose pages are gone (Capsule's assistant is the app's).
#include "ds_settings.h"
#include "layout.h"
#include "libretro.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>
extern "C" {
#include "pd_tables.h"
}
namespace {
constexpr int dsTabs=(1<<PD_TAB_PARTY)|(1<<PD_TAB_BAG)|(1<<PD_TAB_MAP)|(1<<PD_TAB_GUIDE)|(1<<PD_TAB_DEX);
const unsigned buttonIds[]={RETRO_DEVICE_ID_JOYPAD_L2,RETRO_DEVICE_ID_JOYPAD_R2,RETRO_DEVICE_ID_JOYPAD_X,RETRO_DEVICE_ID_JOYPAD_Y};
const int hudButtonIds[]={RETRO_DEVICE_ID_JOYPAD_X,RETRO_DEVICE_ID_JOYPAD_Y,RETRO_DEVICE_ID_JOYPAD_L2,RETRO_DEVICE_ID_JOYPAD_R2,-1};
}
void DsSettings::defaults(){
  pd_settings_defaults(&settings);settings.hud=false;
  settings.tabBar=dsTabs;
  layout=0;autoBattles=1;companionButton=0;screenButton=1;penSpeed=1;battleStrip=true;hudMinimal=false;darkMode=false;autoRun=false;
}
void DsSettings::init(const std::string& directory,int legacyLayout,bool legacyHud){
  *this=DsSettings{};defaults();layout=std::clamp(legacyLayout,0,4);settings.hud=legacyHud;
  if(!directory.empty()){
    // Capsule: "capsule-ds" (was "pokedaisy-ds": moved over once, as it was)
    const std::string sub=directory+"/capsule-ds";
    std::rename((directory+"/pokedaisy-ds").c_str(),sub.c_str());
    if(mkdir(sub.c_str(),0755)==0 || errno==EEXIST)path=sub+"/settings.ini";
  }
  bool loaded=false;
  if(!path.empty()){
    std::string loadPath=path;
    // Only migrate a DS-authored legacy file; never import the GB/GBA settings.
    if(access(path.c_str(),F_OK)!=0){
      for(const char* folder:{"/capsule/settings.ini","/pokedaisy/settings.ini"}){
        const std::string legacy=directory+folder;
        std::ifstream old(legacy);std::string line;
        bool found=false;
        while(std::getline(old,line))if(line.rfind("ds_layout=",0)==0){loadPath=legacy;found=true;break;}
        if(found)break;
      }
    }
    loaded=pd_settings_load(&settings,loadPath.c_str());
    if(!loaded){defaults();layout=std::clamp(legacyLayout,0,4);settings.hud=legacyHud;}
    std::ifstream file(loadPath);std::string line;
    while(std::getline(file,line)){
      auto at=line.find('=');if(at==std::string::npos)continue;
      auto key=line.substr(0,at),text=line.substr(at+1);char* end=nullptr;
      long v=std::strtol(text.c_str(),&end,10);
      if(end==text.c_str() || (*end && *end!='\r') || v<0 || v>8)continue;
      if(key=="ds_layout" && v<DS_LAYOUTS)layout=v;
      if(key=="ds_battles" && v<2)autoBattles=v;
      if(key=="ds_companionbtn" && v<4)companionButton=v;
      if(key=="ds_screenbtn" && v<5)screenButton=v;
      if(key=="ds_hudminimal" && v<2)hudMinimal=v;
      if(key=="ds_battlestrip" && v<2)battleStrip=v;
      if(key=="ds_darkmode" && v<2)darkMode=v;
      if(key=="ds_autorun" && v<2)autoRun=v;
      if(key=="ds_penspeed" && v<3)penSpeed=v;
    }
  }
  if(companionButton==screenButton)screenButton=(companionButton+1)%4;
  if(hud_id()<0)settings.hudBtn=PD_BTN_NONE;
  settings.tabBar &= dsTabs;
  if (!settings.tabBar) settings.tabBar=dsTabs;
  (void)loaded;
}
bool DsSettings::save(){
  if(path.empty()){error="Settings storage unavailable";return false;}
  const std::string temp=path+".tmp";
  if(!pd_settings_save(&settings,temp.c_str())){error="Could not save settings";return false;}
  FILE* f=std::fopen(temp.c_str(),"a");bool ok=f;
  if(f){
    ok=std::fprintf(f,"ds_layout=%d\nds_battles=%d\nds_companionbtn=%d\nds_screenbtn=%d\nds_penspeed=%d\nds_battlestrip=%d\nds_hudminimal=%d\nds_darkmode=%d\nds_autorun=%d\n",layout,autoBattles,companionButton,screenButton,penSpeed,battleStrip,hudMinimal,darkMode,autoRun)>0;
    if(std::fflush(f) || fsync(fileno(f)))ok=false;
    if(std::fclose(f))ok=false;
  }
  if(ok && std::rename(temp.c_str(),path.c_str())==0){error.clear();return true;}
  std::remove(temp.c_str());error="Could not save settings";return false;
}
void DsSettings::set_game(DsGame game){
  // Origin HeartGold, Heartfelt Gold, Chaos Purple: Fairy as type 9.
  pd_type_fairy9=game==DsGame::Johto&&ds_origin()?1:0;
}
unsigned DsSettings::companion_id()const{return buttonIds[companionButton];}
int DsSettings::screen_id()const{return screenButton<4?int(buttonIds[screenButton]):-1;}
int DsSettings::hud_id()const{
  const int id=hudButtonIds[settings.hudBtn];
  return id==int(companion_id()) || id==screen_id() ? -1 : id;
}
int DsSettings::pen_step()const{return penSpeed==0?1:penSpeed==1?3:6;}

// GPL-3.0. The DS core's own settings (<save dir>/capsule-ds/settings.ini): the HUD's, the layout, the buttons.
#pragma once
#include "companion.h"
#include <string>
extern "C" {
#include "pd_settings.h"
#include "pd_ui.h"
}
struct DsSettings {
  pd_settings settings{};
  unsigned displayRevision=0;
  int layout=0, autoBattles=1, companionButton=0, screenButton=1, penSpeed=1;
  bool battleStrip=true,hudMinimal=false,darkMode=false,autoRun=false;
  std::string path,error;
  void init(const std::string& directory,int legacyLayout=0,bool legacyHud=false);
  void set_game(DsGame game);
  bool save();
  unsigned companion_id() const; // the button that opens the assistant
  int hud_id() const;
  int screen_id() const;
  int pen_step() const;
private:
  void defaults();
};

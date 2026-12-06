// CO-OP PRESENCE on HeartGold / SoulSilver (Origin HeartGold too): the players see each other on the map, as the GBA
// core's (libretro/pd_coop.inc). Included by pd_ds_libretro.cpp inside namespace pd_ds, after sky.
//
// The same wire as the GBA core's, so the apps carry it unchanged (Presence.kt's PresenceCodec, 20 bytes, little
// endian): u8 version 1, u8 flags (bit 0 valid, bit 1 female), u8 map group, u8 map num, u16 fineX, u16 fineY, u8 facing
// (1 S / 2 N / 3 W / 4 E), u8 mode, u8 step, u8 look, u32 time ms, u32 0. Here a fine unit is a world unit (16 a tile):
// the player MapObject's fx32 x and z. The map: outdoors (the header's matrix the overworld's, one grid for every route
// and town) group 0xFE num 0, so a partner a route away is seen across the edge; indoors the zone (group = zone >> 8, num
// = zone & 0xFF). The partner's follower (version 2: u8 2, u8 0, u16 national | female << 12 | shiny << 13) trails them.
// Versions 3 (looks) and 4 (status) are heard and dropped here.
//
// Drawn over the top screen (the stage, before the HUD): the partner's hero from this cart's own models (mmodel, the
// classic hero and heroine), placed by the field camera's perspective (calibrated on HeartGold's overworld camera: a
// world unit is a DS pixel across at the player's depth, nearer the camera a little more; 0.66 down).
namespace coop {
constexpr int SIZE=20, SLOTS=3, RING=64, OFFSETS=64, MAX_LERP=48, MAX_FINE=32767;
constexpr uint32_t SEND_MS=100, DELAY_MS=150, STALE_MS=3000, FOLLOW_SEND_MS=3000, FOLLOW_STALE_MS=10000;
struct Update { uint32_t t=0; bool valid=false,female=false; int group=0,num=0,fx=0,fy=0,facing=1,mode=0,step=0,look=0; };
inline int32_t diff(uint32_t a,uint32_t b){return int32_t(a-b);}
bool in_range(const Update& u){
  return u.group>=0&&u.group<=255&&u.num>=0&&u.num<=255&&u.fx>=0&&u.fx<=MAX_FINE&&u.fy>=0&&u.fy<=MAX_FINE&&
         u.facing>=1&&u.facing<=4&&u.mode>=0&&u.mode<=4&&u.step>=0&&u.step<=255&&u.look>=0&&u.look<=8;
}
void encode(const Update& u,uint8_t* b){
  std::memset(b,0,SIZE);
  b[0]=1;b[1]=uint8_t((u.valid?1:0)|(u.female?2:0));b[2]=uint8_t(u.group);b[3]=uint8_t(u.num);
  b[4]=uint8_t(u.fx);b[5]=uint8_t(u.fx>>8);b[6]=uint8_t(u.fy);b[7]=uint8_t(u.fy>>8);
  b[8]=uint8_t(u.facing);b[9]=uint8_t(u.mode);b[10]=uint8_t(u.step);b[11]=uint8_t(u.look);
  b[12]=uint8_t(u.t);b[13]=uint8_t(u.t>>8);b[14]=uint8_t(u.t>>16);b[15]=uint8_t(u.t>>24);
}
bool decode(const uint8_t* b,size_t n,Update& u){
  if(n!=SIZE||b[0]!=1||(b[1]&~3u)||(b[16]|b[17]|b[18]|b[19]))return false;
  u.valid=b[1]&1;u.female=(b[1]&2)!=0;u.group=b[2];u.num=b[3];u.fx=b[4]|b[5]<<8;u.fy=b[6]|b[7]<<8;
  u.facing=b[8];u.mode=b[9];u.step=b[10];u.look=b[11];
  u.t=uint32_t(b[12])|uint32_t(b[13])<<8|uint32_t(b[14])<<16|uint32_t(b[15])<<24;
  return in_range(u);
}
// The smoother: PresenceSmoother.kt's (and pd_coop.inc's), line for line.
struct Entry { Update u; uint32_t arrived=0; };
struct Place { int fx=0,fy=0,facing=1,step=0; bool moving=false,female=false; };
struct Smoother {
  Entry buf[RING]; int n=0;
  int32_t offsets[OFFSETS]={}; int offCount=0,offNext=0;
  uint32_t lastT=0,lastNow=0; bool hasLastT=false;
  void reset(){n=0;offCount=offNext=0;hasLastT=false;}
  void drop_front(int k){if(k<=0)return;std::memmove(buf,buf+k,sizeof(buf[0])*size_t(n-k));n-=k;}
  void push(const Update& u,uint32_t arrived){
    if(n&&diff(arrived,buf[n-1].arrived)>int32_t(STALE_MS))reset();
    offsets[offNext]=diff(arrived,u.t);offNext=(offNext+1)%OFFSETS;if(offCount<OFFSETS)++offCount;
    if(n&&diff(u.t,buf[n-1].u.t)<=0)return;
    if(n==RING)drop_front(1);
    buf[n].u=u;buf[n].arrived=arrived;++n;
  }
  bool last(uint32_t now,Update& u) const {
    if(!n||diff(now,buf[n-1].arrived)>int32_t(STALE_MS)||!buf[n-1].u.valid)return false;
    u=buf[n-1].u;return true;
  }
  bool at(uint32_t now,int group,int num,Place& out){
    if(!n)return false;
    const Entry& newest=buf[n-1];
    if(diff(now,newest.arrived)>int32_t(STALE_MS))return false;
    int32_t minOff=offsets[0];
    for(int i=1;i<offCount;++i)minOff=std::min(minOff,offsets[i]);
    const uint32_t target=now-uint32_t(minOff)-DELAY_MS;
    uint32_t t=target;
    if(hasLastT){
      int32_t dt=std::max<int32_t>(0,diff(now,lastNow));
      const int32_t ahead=diff(target,lastT);
      t=ahead>0?lastT+uint32_t(2*dt<ahead?2*dt:ahead):lastT;
    }
    if(diff(t,newest.u.t)>0)t=newest.u.t;
    lastT=t;lastNow=now;hasLastT=true;
    int bi=-1;
    for(int i=0;i<n;++i)if(diff(buf[i].u.t,t)>=0){bi=i;break;}
    Update shown;int dx=0,dy=0;
    if(bi<0)shown=newest.u;
    else if(bi==0)shown=buf[0].u;
    else{
      const Update a=buf[bi-1].u,b=buf[bi].u;
      const int sx=std::abs(b.fx-a.fx),sy=std::abs(b.fy-a.fy);
      if(a.valid!=b.valid||a.group!=b.group||a.num!=b.num||std::max(sx,sy)>MAX_LERP)shown=diff(b.t,t)==0?b:a;
      else{
        const int64_t span=diff(b.t,a.t),into=diff(t,a.t);
        dx=b.fx-a.fx;dy=b.fy-a.fy;shown=b;
        shown.fx=a.fx+int(dx*into/span);shown.fy=a.fy+int(dy*into/span);
      }
    }
    drop_front(bi<0?n-1:(bi-1>0?bi-1:0));
    if(!shown.valid||shown.group!=group||shown.num!=num)return false;
    out.fx=shown.fx;out.fy=shown.fy;out.facing=shown.facing;out.step=shown.step;out.female=shown.female;
    // The first half of a step shows the stride (pd_coop.inc's coop_first_half).
    const int x=shown.fx,y=shown.fy;
    out.moving=dx>0?(x%16>=1&&x%16<=8):dx<0?x%16>=8:dy>0?(y%16>=1&&y%16<=8):dy<0?y%16>=8:false;
    return true;
  }
};
Smoother sms[SLOTS];
struct Partner { bool shown=false; int follow=0; uint32_t followHeard=0; int tx=0,tz=0,ptx=0,ptz=0; bool trail=false; };
Partner partners[SLOTS];
int focus=0;
uint32_t nowMs=0;
// This player.
struct Self { bool ok=false; int fx=0,fz=0,facing=1,group=0,num=0,step=0,tile=-1; bool female=false; };
Self me;
int zone=-1, zoneAge=0, followKey=0;
bool lastSentOnce=false; uint32_t lastSend=0,lastFollow=0; int sentFollow=-1,sentGroup=-1,sentNum=-1;
// The art: the hero (0) and heroine (1), 16 frames each as the cart keeps them; followers by key.
int artState=0;   // 0 not tried, 1 built, -1 none
uint8_t hero[2][16*512], heroPal[2][32];
uint32_t heroRgb[2][16];
struct FollowArt { int key=-1; bool ok=false; uint8_t frames[3072]; uint32_t rgb[16]; };
FollowArt follows[SLOTS];
bool drawNow=false;  // this frame's field shows partners (set after the frame runs, read when it is presented)

uint32_t rgb555(uint16_t c){
  const uint32_t r=c&31,g=(c>>5)&31,b=(c>>10)&31;
  return (r<<3|r>>2)<<16|(g<<3|g>>2)<<8|(b<<3|b>>2);
}
bool johto(){return game&&companionGame==DsGame::Johto&&cart::johtoField;}
bool build_art(){
  if(artState)return artState>0;
  artState=-1;
  // The classic hero and heroine of the overworld models (HeartGold / SoulSilver: 0 and 1 in the player's table; Origin
  // HeartGold keeps its own costumes elsewhere and these at 69 / 70).
  static const int MODELS[2][2]={{69,70},{0,1}};
  for(const auto& m:MODELS){
    if(!dsw_hero(rom_path.c_str(),m[0],hero[0],heroPal[0])||!dsw_hero(rom_path.c_str(),m[1],hero[1],heroPal[1]))continue;
    for(int g=0;g<2;++g)for(int i=0;i<16;++i)heroRgb[g][i]=rgb555(uint16_t(heroPal[g][2*i]|heroPal[g][2*i+1]<<8));
    artState=1;break;
  }
  return artState>0;
}
bool available(){return johto()&&build_art();}
// A hero's frame: S stand 0 / steps 9, 12; N stand 13 / steps 14, 15; W stand 4 / steps 5, 6; E stand 7 / steps 1, 3.
int hero_frame(int facing,bool moving,int step){
  static const int F[4][3]={{0,9,12},{13,14,15},{4,5,6},{7,1,3}};
  const int d=std::clamp(facing,1,4)-1;
  return moving?F[d][1+(step&1)]:F[d][0];
}
void reset(){
  for(auto& s:sms)s.reset();
  for(auto& p:partners)p=Partner{};
  focus=0;drawNow=false;
}
// THE HERO ON SCREEN (DSperate's watch hook): the player's own billboard, the textured quad whose feet are at the
// screen's (128, 98). Its vertex colour is the scene's light on the overworld's sprites (night, a cave's dark), put on the
// partners too; its texture is its outline, the partners standing behind it drawn behind it.
struct HeroQuad { bool ok=false; float sx[4],sy[4],u[4],v[4],x0,y0,x1,y1; uint32_t texparam=0,texpal=0; float tint[3]={1,1,1}; float score=1e9f; };
HeroQuad heroBuild, heroSeen;
float light[3]={1,1,1};
void watch(const ds::gpu::Gpu3D&,const ds::gpu::Vertex* const* v,int n,uint32_t attr,uint32_t texparam,uint32_t texpal,void*){
  (void)attr;
  if(n!=4||!((texparam>>26)&7))return;
  HeroQuad q;
  q.x0=q.y0=1e9f;q.x1=q.y1=-1e9f;
  float col[3]={0,0,0};
  for(int i=0;i<4;++i){
    const float w=float(v[i]->pos[3]);
    if(w<=0)return;
    q.sx[i]=(float(v[i]->pos[0])/w+1.f)*128.f;q.sy[i]=(1.f-float(v[i]->pos[1])/w)*96.f;
    q.u[i]=v[i]->tex[0]/16.f;q.v[i]=v[i]->tex[1]/16.f;
    q.x0=std::min(q.x0,q.sx[i]);q.x1=std::max(q.x1,q.sx[i]);q.y0=std::min(q.y0,q.sy[i]);q.y1=std::max(q.y1,q.sy[i]);
    for(int c=0;c<3;++c)col[c]+=float(v[i]->col[c])/float(31<<12)/4.f;
  }
  const float w=q.x1-q.x0,h=q.y1-q.y0;
  if(w<12||w>56||h<12||h>56)return;
  q.score=std::fabs((q.x0+q.x1)/2-128.f)+std::fabs(q.y1-100.f);
  if(q.score>14||q.score>=heroBuild.score)return;
  for(int c=0;c<3;++c)q.tint[c]=std::clamp(col[c],0.f,1.f);
  q.texparam=texparam;q.texpal=texpal;q.ok=true;
  heroBuild=q;
}
// The hero's outline from its texture (VRAM as the frame left it): a bit a DS pixel over its quad's box.
constexpr int MASK=64;
struct HeroMask { bool ok=false; int x0=0,y0=0; uint8_t m[MASK*MASK]; } heroMask;
void build_mask(){
  heroMask.ok=false;
  const HeroQuad& q=heroSeen;
  if(!q.ok||!nds)return;
  const unsigned fmt=(q.texparam>>26)&7,S=8u<<((q.texparam>>20)&7),T=8u<<((q.texparam>>23)&7);
  if(fmt!=3&&fmt!=2&&fmt!=4)return;   // 16, 4 or 256 colours
  const uint32_t base=(q.texparam&0xFFFF)<<3;
  const auto& vm=nds->bus.vram_map();
  // The quad as a box: u across from its left side to its right, v down from its top to its bottom.
  float uL=0,uR=0,vT=0,vB=0;int nl=0,nr=0,nt=0,nb=0;
  const float mx=(q.x0+q.x1)/2,my=(q.y0+q.y1)/2;
  for(int i=0;i<4;++i){
    if(q.sx[i]<mx){uL+=q.u[i];++nl;}else{uR+=q.u[i];++nr;}
    if(q.sy[i]<my){vT+=q.v[i];++nt;}else{vB+=q.v[i];++nb;}
  }
  if(!nl||!nr||!nt||!nb)return;
  uL/=nl;uR/=nr;vT/=nt;vB/=nb;
  heroMask.x0=int(std::floor(q.x0));heroMask.y0=int(std::floor(q.y0));
  const float w=q.x1-q.x0,h=q.y1-q.y0;
  for(int y=0;y<MASK;++y)for(int x=0;x<MASK;++x){
    const float px=heroMask.x0+x+0.5f,py=heroMask.y0+y+0.5f;
    uint8_t on=0;
    if(px>=q.x0&&px<q.x1&&py>=q.y0&&py<q.y1){
      const int s=std::clamp(int(uL+(uR-uL)*(px-q.x0)/w),0,int(S)-1),t=std::clamp(int(vT+(vB-vT)*(py-q.y0)/h),0,int(T)-1);
      const uint32_t texel=uint32_t(t)*S+uint32_t(s);
      unsigned idx;
      if(fmt==3){const uint8_t b=vm.read8(vm.texture,base+texel/2);idx=texel&1?b>>4:b&15;}
      else if(fmt==2){const uint8_t b=vm.read8(vm.texture,base+texel/4);idx=(b>>(2*(texel&3)))&3;}
      else idx=vm.read8(vm.texture,base+texel);
      on=idx!=0;
    }
    heroMask.m[y*MASK+x]=on;
  }
  heroMask.ok=true;
}
bool hero_covers(int dx,int dy){   // a DS pixel of the top screen
  const int x=dx-heroMask.x0,y=dy-heroMask.y0;
  return heroMask.ok&&x>=0&&y>=0&&x<MASK&&y<MASK&&heroMask.m[y*MASK+x];
}
void watch_on(){
  if(!nds)return;
  auto& g=nds->gpu3d;
  if(g.wide.watch!=watch){g.wide.watch=watch;g.wide.watch_user=nullptr;}
}
// After each frame: where this player stands (the MapObject), the map, the follower (the party's lead, as Origin's).
void read_self(){
  me.ok=false;
  watch_on();
  // The overworld builds its 3D every other frame: a frame without a list keeps the last (a few frames at most).
  static int heroMissing=0;
  if(heroBuild.ok){heroSeen=heroBuild;heroMissing=0;for(int c=0;c<3;++c)light[c]+=(heroSeen.tint[c]-light[c])*0.25f;build_mask();}
  else if(++heroMissing>4){heroSeen=HeroQuad{};heroMask.ok=false;}
  heroBuild=HeroQuad{};

  if(!johto())return;
  const int bits=pk_nds_field_state(game,read32,nullptr,0);
  if(!(bits&PK_NDS_FIELD_SCREEN)||(bits&PK_NDS_FIELD_BATTLE))return;
  const uint32_t f=read32(cart::johtoField),a=f?read32(f+64):0,o=a?read32(a+48):0;
  if(!o||read32(o+8)!=0xFF)return;
  const int32_t x=int32_t(read32(o+0x70))>>12,z=int32_t(read32(o+0x78))>>12;
  if(x<0||z<0||x>MAX_FINE||z>MAX_FINE)return;
  if(zone<0||++zoneAge>=15){
    zoneAge=0;
    const auto c=ds_read_companion(nds->bus.main_ram.get(),nds->bus.main_ram_size(),companionGame);
    zone=c.valid?c.map:-1;me.female=c.playerGender==1;
    followKey=0;
    for(const auto& m:c.party)if(m.species>0&&!m.egg){
      if(m.species<=493)followKey=m.species|(m.gender==2?1<<12:0)|(m.shiny?1<<13:0);
      break;
    }
  }
  if(zone<0)return;
  if(sky::outdoors){me.group=0xFE;me.num=0;}else{me.group=(zone>>8)&0xFF;me.num=zone&0xFF;}
  const int tile=(x>>4)|(z>>4)<<16;
  if(me.tile>=0&&tile!=me.tile)me.step=(me.step+1)&0xFF;
  me.tile=tile;
  const unsigned facing=read32(o+0x28);
  me.facing=facing==0?2:facing==1?1:facing==2?3:4;
  me.fx=x;me.fz=z;me.ok=true;
}
int frame(uint32_t now,uint8_t* out){
  if(!available())return 0;
  nowMs=now;
  read_self();
  int sent=0;
  if(out&&(!lastSentOnce||uint32_t(now-lastSend)>=SEND_MS||(me.ok&&(me.group!=sentGroup||me.num!=sentNum)))){
    lastSentOnce=true;lastSend=now;
    if(followKey!=sentFollow||uint32_t(now-lastFollow)>=FOLLOW_SEND_MS){
      sentFollow=followKey;lastFollow=now;
      std::memset(out,0,SIZE);out[0]=2;out[2]=uint8_t(followKey);out[3]=uint8_t(followKey>>8);
      lastSend=now-SEND_MS;   // the presence goes on the next frame
      return 1;
    }
    Update u;u.t=now;u.female=me.female;
    if(me.ok){
      u.valid=true;u.group=me.group;u.num=me.num;u.fx=me.fx;u.fy=me.fz;u.facing=me.facing;u.step=me.step;
      sentGroup=me.group;sentNum=me.num;
    }
    encode(u,out);sent=1;
  }
  // The focus: the nearest partner heard on this map (battles and trades go with them).
  int best=-1,bestD=1<<30;
  for(int i=0;i<SLOTS;++i){
    Update u;
    if(!sms[i].last(now,u))continue;
    if(best<0)best=i;
    if(!me.ok||u.group!=me.group||u.num!=me.num)continue;
    const int d=std::abs(u.fx-me.fx)+std::abs(u.fy-me.fz);
    if(d<bestD){bestD=d;best=i;}
  }
  if(best>=0)focus=best;
  drawNow=me.ok;
  return sent;
}
void receive(int slot,const uint8_t* msg,size_t n,uint32_t now){
  if(slot<0||slot>=SLOTS||!msg||n!=size_t(SIZE))return;
  if(msg[0]==2&&msg[1]==0){partners[slot].follow=(msg[2]|msg[3]<<8)&0x3FFF;partners[slot].followHeard=now;return;}
  Update u;
  if(decode(msg,n,u))sms[slot].push(u,now);
}
// The field camera: a world offset from the player (dx across, dz down the screen) to DS pixels from the player's feet,
// and the scale there.
void project(float dx,float dz,float& sx,float& sy,float& s){
  s=std::clamp(1.f+0.0025f*dz,0.5f,1.6f);
  sx=dx*s;
  sy=dz*0.66f*(1.f+0.00125f*dz);
}
// A 32 x 32 4bpp frame (DS rows when [tiled] is false; the GBA's 8 x 8 tiles when true) onto the stage, its feet at
// (fx, fy), [k] stage pixels a texel.
void blit(uint32_t* stage,const DsRect& r,const uint8_t* px,bool tiled,const uint32_t* rgb0,float fx,float fy,float k,bool flip,
          bool behindHero=false){
  // The scene's light on the overworld's sprites (the hero's own), and the hero in front of a partner behind it.
  uint32_t rgb[16];
  for(int i=0;i<16;++i){
    const uint32_t c=rgb0[i];
    const uint32_t R=std::min(255u,uint32_t(float((c>>16)&255)*light[0]+.5f)),G=std::min(255u,uint32_t(float((c>>8)&255)*light[1]+.5f)),
                   B=std::min(255u,uint32_t(float(c&255)*light[2]+.5f));
    rgb[i]=R<<16|G<<8|B;
  }
  const float size=32*k;
  const int x0=int(std::floor(fx-size/2)),y0=int(std::floor(fy-size+2*k)),n=int(std::ceil(size));
  for(int y=0;y<n;++y){
    const int Y=y0+y;
    if(Y<r.y||Y>=r.y+r.h)continue;
    const int ty=std::min(31,int(y/k));
    uint32_t* row=stage+unsigned(Y)*512u;
    for(int x=0;x<n;++x){
      const int X=x0+x;
      if(X<r.x||X>=r.x+r.w)continue;
      int tx=std::min(31,int(x/k));
      if(flip)tx=31-tx;
      const uint8_t b=tiled?px[((ty>>3)*4+(tx>>3))*32+(ty&7)*4+((tx&7)>>1)]:px[ty*16+(tx>>1)];
      const int v=tx&1?b>>4:b&15;
      if(v&&!(behindHero&&hero_covers(int((X-r.x)/k*1.f),int((Y-r.y)/k))))row[X]=rgb[v];
    }
  }
}
bool follow_art(int slot,int key){
  FollowArt& a=follows[slot];
  if(a.key==key)return a.ok;
  a.key=key;a.ok=false;
  uint8_t pal[32];
  if(key&&dsw_follower(rom_path.c_str(),key&0xFFF,(key>>12)&1,(key>>13)&1,a.frames,pal)){
    for(int i=0;i<16;++i)a.rgb[i]=rgb555(uint16_t(pal[2*i]|pal[2*i+1]<<8));
    a.ok=true;
  }
  return a.ok;
}
// Over the top screen at [r] (a DS pixel r.w / 256 stage pixels): every partner on this map, nearest last.
void draw(uint32_t* stage,const DsRect& r){
  if(!drawNow||!me.ok||r.w<=0||artState<=0)return;
  const float k=r.w/256.f;
  struct Item { float z; int slot; Place p; };
  Item items[SLOTS];int count=0;
  for(int i=0;i<SLOTS;++i){
    Place p;
    if(!sms[i].at(nowMs,me.group,me.num,p)){partners[i].shown=false;partners[i].trail=false;continue;}
    items[count++]={float(p.fy),i,p};
  }
  std::sort(items,items+count,[](const Item& a,const Item& b){return a.z<b.z;});
  const float feetX=r.x+128*k,feetY=r.y+98*k;
  for(int c=0;c<count;++c){
    const Place& p=items[c].p;Partner& pt=partners[items[c].slot];
    // The follower walks into the tile its trainer leaves.
    const int tx=p.fx>>4,tz=p.fy>>4;
    if(!pt.shown){pt.tx=pt.ptx=tx;pt.tz=pt.ptz=tz;pt.trail=false;}
    else if(tx!=pt.tx||tz!=pt.tz){
      if(std::abs(tx-pt.tx)+std::abs(tz-pt.tz)==1){pt.ptx=pt.tx;pt.ptz=pt.tz;pt.trail=true;}else pt.trail=false;
      pt.tx=tx;pt.tz=tz;
    }
    pt.shown=true;
    const bool follower=pt.follow&&diff(nowMs,pt.followHeard)<=int32_t(FOLLOW_STALE_MS)&&pt.trail&&follow_art(items[c].slot,pt.follow);
    auto put_follower=[&]{
      if(!follower)return;
      const int dxT=pt.tx-pt.ptx,dzT=pt.tz-pt.ptz;
      const float fx=float(pt.ptx*16+8),fz=float(pt.ptz*16+8);
      float sx,sy,s;project(fx-me.fx,fz-me.fz,sx,sy,s);
      // Frames: south, south step, north, north step, west, west step (east: west flipped).
      const int dir=dzT>0?0:dzT<0?1:2;
      const int f=dir*2+(p.moving?1:0);
      blit(stage,r,follows[items[c].slot].frames+f*512,true,follows[items[c].slot].rgb,feetX+sx*k,feetY+sy*k,k*s,dxT>0,fz<=float(me.fz)+8);
    };
    const bool behind=pt.tz<pt.ptz;   // the follower is nearer the camera: drawn after
    if(!behind)put_follower();
    float sx,sy,s;project(float(p.fx-me.fx),float(p.fy-me.fz),sx,sy,s);
    const int g=p.female?1:0;
    blit(stage,r,hero[g]+hero_frame(p.facing,p.moving,p.step)*512,false,heroRgb[g],feetX+sx*k,feetY+sy*k,k*s,false,p.fy<=me.fz);
    if(behind)put_follower();
  }
}

// ---- TRADES: A in front of a partner on the free field opens a box (ÉCHANGER / ANNULER); each player gives one party
// monster for one of the other's. The records go whole (the 236 bytes as the game keeps them, still encrypted: their
// checksum and personality travel with them) over the link's battle channel, 0x0260-0x0264:
//   initiator                          partner
//   PICK  --- ASK (its monster) --->   OFFERED (picks one of its own, or says no)
//   CONFIRM <--- REPLY (its monster)   REPLIED
//   WAIT_DONE --- CONFIRM --->         writes the monster in: DONE
//   writes the monster in
// Each side checks its own slot still holds what it offered. The game is held (no keys) while the box is up. Written in
// the party in memory: the player's next save keeps it, as the assistant's gifts. GPL-3.0, see ../NOTICE.
constexpr int MON=236;
enum { T_ASK=0x0260,T_REPLY,T_CONFIRM,T_DONE,T_CANCEL };
enum Phase { T_IDLE, T_MENU, T_PICK, T_ASKED, T_OFFERED, T_REPLIED, T_CONFIRMING, T_WAIT_DONE, T_SAY };
constexpr uint32_t ANSWER_MS=60000;
struct Trade {
  Phase phase=T_IDLE; uint32_t id=0,at=0; int sel=0; bool host=false;
  int mySlot=-1; uint8_t mine[MON]={}; int theirSlot=-1; uint8_t theirs[MON]={};
  std::string theirName,say; int sayFrames=0;
} tr;
struct Msg { int type; std::vector<uint8_t> b; };
std::vector<Msg> outbox;
bool linked=false;
uint32_t idSeed=0x51ED270Bu;

bool modal(){return tr.phase==T_MENU||tr.phase==T_PICK||tr.phase==T_OFFERED||tr.phase==T_CONFIRMING||tr.phase==T_SAY||
                    tr.phase==T_ASKED||tr.phase==T_REPLIED||tr.phase==T_WAIT_DONE;}
void say(const std::string& text){tr.phase=T_SAY;tr.say=text;tr.sayFrames=150;}
// The follower walking behind is the game's own, set when the field comes back (after a menu that fills the screen):
// a new lead follows once the Pokédex or the bag has been opened and closed.
void done_say(const std::string& got,bool lead){
  say("Échange réussi : "+got+" !\n"+(lead?"Ouvre le Pokédex ou le Sac : il te suivra.\n":"")+"Pense à sauvegarder.");
  if(lead)tr.sayFrames=270;
}
void send(int type,const uint8_t* body,size_t n){
  Msg m{type,{}};
  m.b.resize(4+n);
  for(int i=0;i<4;++i)m.b[i]=uint8_t(tr.id>>(8*i));
  if(n)std::memcpy(m.b.data()+4,body,n);
  if(outbox.size()<16)outbox.push_back(std::move(m));
}
// The party in memory: its address, count, a record.
uint32_t party_addr(){return johto()?ds_johto_party(nds->bus.main_ram.get(),nds->bus.main_ram_size()):0;}
int party_count(){const uint32_t a=party_addr();return a?int(std::min<uint32_t>(read32(a+4),6)):0;}   // a, +4: word-aligned
bool party_mon(int slot,uint8_t out[MON]){
  const uint32_t a=party_addr();
  if(!a||slot<0||slot>=party_count())return false;
  const uint32_t at=a+8+uint32_t(slot)*MON-0x02000000u;
  if(at+MON>nds->bus.main_ram_size())return false;
  std::memcpy(out,nds->bus.main_ram.get()+at,MON);
  return true;
}
bool slot_holds(int slot,const uint8_t* mon){uint8_t m[MON];return party_mon(slot,m)&&!std::memcmp(m,mon,8);}
void write_mon(int slot,const uint8_t* mon){
  const uint32_t a=party_addr()+8+uint32_t(slot)*MON;
  for(int i=0;i<MON;++i)nds->bus.dma_write8(ds::Cpu::ARM9,a+uint32_t(i),mon[i]);
}
std::string mon_name(const uint8_t* raw){
  DsMon m;
  if(!ds_decode_mon(raw,MON,m,DsGame::Johto)||m.species<=0)return "?";
  if(m.egg)return "Œuf";
  const std::string n=m.nickname.empty()?(ds_species(m.species,DsGame::Johto)?ds_species(m.species,DsGame::Johto):"?"):m.nickname;
  return n+" N."+std::to_string(m.level);
}
bool mon_ok(const uint8_t* raw){DsMon m;return ds_decode_mon(raw,MON,m,DsGame::Johto)&&m.species>0;}
void cancel(const char* why,bool tell){
  if(tell&&tr.phase!=T_IDLE){uint8_t r=0;send(T_CANCEL,&r,1);}
  tr=Trade{};
  if(why)say(why);
}
// The partner standing on the tile this player faces.
int partner_in_front(){
  if(!me.ok||!linked)return -1;
  int tx=me.fx>>4,tz=me.fz>>4;
  if(me.facing==1)++tz;else if(me.facing==2)--tz;else if(me.facing==3)--tx;else ++tx;
  for(int i=0;i<SLOTS;++i){
    Update u;
    if(sms[i].last(nowMs,u)&&u.group==me.group&&u.num==me.num&&(u.fx>>4)==tx&&(u.fy>>4)==tz)return i;
  }
  return -1;
}
// A key pressed (its edge) while the field is free: true = co-op took it (the game gets no keys while a box is up).
bool keys(unsigned edge,bool fieldFree){
  constexpr unsigned A=1u<<RETRO_DEVICE_ID_JOYPAD_A,B=1u<<RETRO_DEVICE_ID_JOYPAD_B,
    U=1u<<RETRO_DEVICE_ID_JOYPAD_UP,D=1u<<RETRO_DEVICE_ID_JOYPAD_DOWN;
  if(!available())return false;
  if(tr.phase==T_IDLE){
    if((edge&A)&&fieldFree&&tr.phase==T_IDLE){
      const int p=partner_in_front();
      if(p>=0){focus=p;tr.phase=T_MENU;tr.sel=0;return true;}
    }
    return false;
  }
  const int n=party_count();
  switch(tr.phase){
  case T_MENU:
    if(edge&(U|D))tr.sel^=1;
    if(edge&B||((edge&A)&&tr.sel==1))tr=Trade{};
    else if(edge&A){
      if(n<1)say("Ton équipe est vide.");
      else{tr.phase=T_PICK;tr.sel=0;tr.host=true;}
    }
    break;
  case T_PICK:
    if(edge&U)tr.sel=(tr.sel+n)%(n+1);
    if(edge&D)tr.sel=(tr.sel+1)%(n+1);
    if((edge&B)||((edge&A)&&tr.sel==n)){
      if(tr.host)tr=Trade{};else cancel(nullptr,true);
    }else if((edge&A)&&party_mon(tr.sel,tr.mine)){
      tr.mySlot=tr.sel;
      uint8_t body[1+MON];body[0]=uint8_t(tr.mySlot);std::memcpy(body+1,tr.mine,MON);
      if(tr.host){
        idSeed=idSeed*1664525u+1013904223u+nowMs;tr.id=idSeed|1;
        send(T_ASK,body,sizeof body);tr.phase=T_ASKED;
      }else{send(T_REPLY,body,sizeof body);tr.phase=T_REPLIED;}
      tr.at=nowMs;
    }
    break;
  case T_OFFERED:   // the partner's offer: A to choose one of ours, B to say no
    if(edge&A){tr.phase=T_PICK;tr.sel=0;}
    else if(edge&B)cancel(nullptr,true);
    break;
  case T_CONFIRMING:
    if(edge&(U|D))tr.sel^=1;
    if((edge&B)||((edge&A)&&tr.sel==1))cancel("Échange annulé.",true);
    else if(edge&A){
      if(!slot_holds(tr.mySlot,tr.mine)){cancel("Échange annulé.",true);break;}
      send(T_CONFIRM,nullptr,0);tr.phase=T_WAIT_DONE;tr.at=nowMs;
    }
    break;
  case T_SAY:
    if(edge&(A|B))tr=Trade{};
    break;
  case T_ASKED: case T_REPLIED: case T_WAIT_DONE:
    if((edge&B)&&tr.phase!=T_WAIT_DONE)cancel("Échange annulé.",true);
    break;
  default:break;
  }
  return true;
}
// Once a frame: the timeouts, the message box's time.
void trade_tick(){
  if(tr.phase==T_SAY&&--tr.sayFrames<=0)tr=Trade{};
  if((tr.phase==T_ASKED||tr.phase==T_REPLIED||tr.phase==T_WAIT_DONE)&&diff(nowMs,tr.at)>int32_t(ANSWER_MS))
    cancel("Pas de réponse :\néchange annulé.",tr.phase!=T_WAIT_DONE);
}
void battle_in(int type,const uint8_t* p,size_t n){
  if(n<4||!available())return;
  const uint32_t id=uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;
  p+=4;n-=4;
  switch(type){
  case T_ASK:
    if(n!=1+MON||!mon_ok(p+1))return;
    if(tr.phase!=T_IDLE&&tr.phase!=T_SAY){const uint32_t keep=tr.id;tr.id=id;uint8_t r=1;send(T_CANCEL,&r,1);tr.id=keep;return;}
    tr=Trade{};tr.id=id;tr.host=false;tr.theirSlot=p[0];std::memcpy(tr.theirs,p+1,MON);
    tr.theirName=mon_name(tr.theirs);tr.phase=T_OFFERED;tr.at=nowMs;
    break;
  case T_REPLY:
    if(id!=tr.id||tr.phase!=T_ASKED||n!=1+MON||!mon_ok(p+1))return;
    tr.theirSlot=p[0];std::memcpy(tr.theirs,p+1,MON);tr.theirName=mon_name(tr.theirs);
    tr.phase=T_CONFIRMING;tr.sel=0;
    break;
  case T_CONFIRM:   // the partner said yes: ours goes, theirs comes
    if(id!=tr.id||tr.phase!=T_REPLIED)return;
    if(!slot_holds(tr.mySlot,tr.mine)){cancel("Échange annulé.",true);return;}
    write_mon(tr.mySlot,tr.theirs);
    send(T_DONE,nullptr,0);
    {const std::string got=tr.theirName;const bool lead=tr.mySlot==0;tr=Trade{};done_say(got,lead);}
    break;
  case T_DONE:
    if(id!=tr.id||tr.phase!=T_WAIT_DONE)return;
    if(slot_holds(tr.mySlot,tr.mine))write_mon(tr.mySlot,tr.theirs);
    {const std::string got=tr.theirName;const bool lead=tr.mySlot==0;tr=Trade{};done_say(got,lead);}
    break;
  case T_CANCEL:
    if(id==tr.id&&tr.phase!=T_IDLE&&tr.phase!=T_SAY)cancel(tr.phase==T_ASKED?"Ton ami a refusé l'échange.":"Échange annulé.",false);
    break;
  }
}
int battle_out(int* type,uint8_t* out,int cap){
  if(outbox.empty())return 0;
  Msg& m=outbox.front();
  if(int(m.b.size())>cap)return -1;
  *type=m.type;std::memcpy(out,m.b.data(),m.b.size());
  const int n=int(m.b.size());
  outbox.erase(outbox.begin());
  return n;
}
void battle_link(bool on){
  if(linked&&!on&&tr.phase!=T_IDLE&&tr.phase!=T_SAY)cancel("Connexion perdue :\néchange annulé.",false);
  linked=on;
}
// The box over the bottom of the top screen.
void draw_ui(uint32_t* stage,const DsRect& r){
  if(tr.phase==T_IDLE||r.w<=0)return;
  pd_canvas c;pd_canvas_init(&c,512,384,stage);
  const int k=r.w>=512?2:1;
  std::vector<std::string> lines;
  switch(tr.phase){
  case T_MENU:lines={"Ton ami est là !",std::string(tr.sel==0?"> ":"  ")+"ÉCHANGER",std::string(tr.sel==1?"> ":"  ")+"ANNULER"};break;
  case T_PICK:{
    lines.push_back(tr.host?"Quel Pokémon donner ?":"Contre "+tr.theirName+" :");
    const int n=party_count();
    for(int i=0;i<=n;++i){
      uint8_t m[MON];
      const std::string name=i==n?"ANNULER":party_mon(i,m)?mon_name(m):"?";
      lines.push_back(std::string(tr.sel==i?"> ":"  ")+name);
    }
    break;}
  case T_ASKED:lines={"En attente de ton ami...","(B : annuler)"};break;
  case T_OFFERED:lines={"Ton ami propose un échange :",tr.theirName,"A : choisir le tien","B : refuser"};break;
  case T_REPLIED:case T_WAIT_DONE:lines={"En attente de ton ami..."};break;
  case T_CONFIRMING:{
    uint8_t m[MON];
    lines={"Échanger "+(party_mon(tr.mySlot,m)?mon_name(m):std::string("?")),"contre "+tr.theirName+" ?",
           std::string(tr.sel==0?"> ":"  ")+"OUI",std::string(tr.sel==1?"> ":"  ")+"NON"};
    break;}
  case T_SAY:{
    size_t a=0;
    for(size_t b;(b=tr.say.find('\n',a))!=std::string::npos;a=b+1)lines.push_back(tr.say.substr(a,b-a));
    lines.push_back(tr.say.substr(a));
    break;}
  default:return;
  }
  const int lh=16*k,pad=6*k;
  int w=0;for(const auto& l:lines)w=std::max(w,pd_text_width_scaled(l.c_str(),k));
  w=std::min(r.w-8*k,w+2*pad+8*k);
  const int h=int(lines.size())*lh+2*pad,x=r.x+(r.w-w)/2,y=r.y+r.h-h-6*k;
  pd_round_rect(&c,x,y,w,h,4,0x182028);
  pd_round_rect(&c,x+2,y+2,w-4,h-4,3,0xf8f8f8);
  pd_round_rect(&c,x+4,y+4,w-8,h-8,2,0x283848);
  pd_clip(&c,x+6,y+4,w-12,h-8);
  for(size_t i=0;i<lines.size();++i)pd_text_scaled(&c,x+pad+4*k,y+pad+int(i)*lh-k,lines[i].c_str(),0xf8f8f8,0x101820,k);
  pd_unclip(&c);
}
}

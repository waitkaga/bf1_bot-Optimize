/* 5161504. Unlimited ammunition for the host's own player. The game rebuilds
   a firing context on every weapon update and copies two of its bits to the
   weapon. Add them after the native context is complete, so the stock reload,
   discharge and prediction code stays in charge. Clearing the setting lets
   the next native update drop both bits without restoring any memory. */
enum {
  A5_AMMO_SHOTS=0x10, /* a discharge does not use a round */
  A5_AMMO_MAGS=0x20,  /* a reload does not use the reserve */
  /* An empty weapon still needs a reload before it can fire, hence both. */
  A5_AMMO_FULL=A5_AMMO_SHOTS|A5_AMMO_MAGS
};
static bool a5_ammo_ready;
static BYTE a5_ammo_mode;                 /* config.txt */
static BYTE a5_ammo_bits,a5_ammo_client;  /* active on the simulation and the local view */
static struct { Addr player,id; } a5_ammo_host;

static void a5_ammo_publish(Addr player,Addr id,BYTE bits) {
  if (!player || !id) bits=0;
  if (player!=a5_ammo_host.player || id!=a5_ammo_host.id) {
    __atomic_store_n(&a5_ammo_bits,0,__ATOMIC_RELEASE);
    a5_ammo_host.player=player;
    a5_ammo_host.id=id;
  }
  __atomic_store_n(&a5_ammo_bits,bits,__ATOMIC_RELEASE);
}

/* The caller's native code has just used this player. The identity check
   covers a bot that reuses the host's freed slot before the next roster. */
static BYTE a5_ammo_server(Addr player) {
  BYTE bits=__atomic_load_n(&a5_ammo_bits,__ATOMIC_ACQUIRE);
  return bits && player && player==a5_ammo_host.player &&
         *(const Addr *)(player+0x38)==a5_ammo_host.id ? bits : 0;
}
/* b77af0 sets this bit when the client assigns its local player. */
static BYTE a5_ammo_local(Addr player) {
  BYTE bits=__atomic_load_n(&a5_ammo_client,__ATOMIC_ACQUIRE);
  return bits && player && *(const BYTE *)(player+0x1dd1)&4 ? bits : 0;
}

/* Holstered weapons are not updated while idle. Selection asks the weapon
   itself whether any ammunition is left, so an empty grenade or gadget must
   carry the same bits before it can be drawn again. */
static void a5_ammo_mark(Addr list,unsigned firing,BYTE bits) {
  const Addr *at=*(const Addr **)list,*end=*(const Addr **)(list+8);
  for (;at<end;at++) {
    BYTE *state=*at ? *(BYTE **)(*at+firing) : NULL;
    if (!state) continue;
    state[0x2a0]|=(BYTE)((bits&A5_AMMO_MAGS)<<1);
    state[0x2a1]|=(BYTE)((bits&A5_AMMO_SHOTS)>>2);
  }
}

/* Used for both the held weapon and weapons finishing work in the background. */
static void a5_ammo_soldier(Addr weapons,BYTE *flags) {
  Addr soldier=*(const Addr *)(weapons+0x8d8);
  BYTE bits=soldier ? a5_ammo_server(*(const Addr *)(soldier+0x288)) : 0;
  if (!bits) return;
  *flags|=bits;
  a5_ammo_mark(weapons+0x7c0,0x290,bits);
}
/* Mortars, emplacements and vehicle guns belong to a seat. Check who is in it. */
static void a5_ammo_entity(Addr weapon,BYTE *flags) {
  Addr seat=*(const Addr *)(weapon+0x20);
  if (seat) *flags|=a5_ammo_server(*(const Addr *)(seat+0xa8));
}
static void a5_ammo_client_soldier(Addr weapons,BYTE *flags) {
  Addr soldier=*(const Addr *)(weapons+0x20);
  BYTE bits=soldier ? a5_ammo_local(*(const Addr *)(soldier+0x190)) : 0;
  if (!bits) return;
  *flags|=bits;
  a5_ammo_mark(weapons+0x8a8,0x4a48,bits); /* prediction */
  a5_ammo_mark(weapons+0x8a8,0x4a50,bits); /* last server snapshot */
}
static void a5_ammo_client_entity(Addr player,BYTE *flags) {
  *flags|=a5_ammo_local(player);
}

R2_DECL(a5_ammo_held); R2_DECL(a5_ammo_holstered); R2_DECL(a5_ammo_seat);
R2_DECL(a5_ammo_client_held); R2_DECL(a5_ammo_client_holstered); R2_DECL(a5_ammo_client_seat);
static bool a5_ammo_start(Addr host,bool simulation,bool client) {
  enum { SIMULATION=1, CLIENT=2 };
  GameplayHook hooks[]={
    {0x1397206,9,SIMULATION,"\x41\x80\xbc\x24\x49\x03\x00\x00\x00",R2_VENEER(a5_ammo_held),(Addr)a5_ammo_soldier,{0x139720f},{0}},
    {0x1397485,11,SIMULATION,"\x80\x65\xf2\xfd\x48\x8b\x8b\x88\x02\x00\x00",R2_VENEER(a5_ammo_holstered),(Addr)a5_ammo_soldier,{0x1397490},{0}},
    {0x1ae5141,7,SIMULATION,"\x49\x8d\x8e\x80\x01\x00\x00",R2_VENEER(a5_ammo_seat),(Addr)a5_ammo_entity,{0x1ae5148},{0}},
    {0x13f1889,7,CLIENT,"\x49\x8b\x8e\x08\x09\x00\x00",R2_VENEER(a5_ammo_client_held),(Addr)a5_ammo_client_soldier,{0x13f1890},{0}},
    {0x13f1c65,11,CLIENT,"\x80\x65\x52\xfd\x49\x8b\x8e\xf0\x08\x00\x00",R2_VENEER(a5_ammo_client_holstered),(Addr)a5_ammo_client_soldier,{0x13f1c70},{0}},
    {0x1b08dca,7,CLIENT,"\x48\x8d\x8f\xb8\x01\x00\x00",R2_VENEER(a5_ammo_client_seat),(Addr)a5_ammo_client_entity,{0x1b08dd1},{0}}
  };
  unsigned mask=(simulation ? SIMULATION : 0)|(client ? CLIENT : 0);
  /* Context bits to weapon bits, then each owner lookup and context store. */
  if (!spot_bytes(host+0x1aeb038,"\x0f\xb6\x47\x62\xf3\x0f\x10\x8b\x00\x02\x00\x00\xc0\xe8\x02\x32\x83\xa1\x02\x00\x00\x24\x04\x30\x83\xa1\x02\x00\x00",29) ||
      !spot_bytes(host+0x1aeb055,"\x0f\xb6\x47\x62\x02\xc0\x32\x83\xa0\x02\x00\x00\x24\x40\x30\x83\xa0\x02\x00\x00",20)) return false;
  if (simulation &&
      (!spot_bytes(host+0x1396c4f,"\x48\x8b\x86\xd8\x08\x00\x00\x48\x8b\x98\x80\x00\x00\x00\x48\x89\x9d\xe8\x00\x00\x00\x48\x85\xc0\x74\x09\x48\x8b\x88\x88\x02\x00",32) ||
       !spot_bytes(host+0x1397202,"\x80\x4d\x82\x10",4) ||
       !spot_bytes(host+0x1397383,"\x48\x8b\x86\xc0\x07\x00\x00\x48\x8b\x1c\xc8",11) ||
       !spot_bytes(host+0x13973a0,"\x48\x8b\xbb\x90\x02\x00\x00",7) ||
       !spot_bytes(host+0x7b0540,"\x48\x8b\x41\x20\xc3",5) ||
       !spot_bytes(host+0x1ae4e40,"\x49\x8b\xce\xe8\xf8\xb6\xcc\xfe\x48\x8b\x98\xa8\x00\x00\x00",15) ||
       !spot_bytes(host+0x1ae513e,"\x88\x45\x02",3))) return false;
  if (client &&
      (!spot_bytes(host+0xb77cc4,"\x80\x88\xd1\x1d\x00\x00\x04",7) ||
       !spot_bytes(host+0x13f0a35,"\x49\x8b\x46\x20\x48\x85\xc0\x74\x09\x48\x8b\x80\x90\x01\x00\x00",16) ||
       !spot_bytes(host+0x13f1886,"\x88\x4d\xe2",3) ||
       !spot_bytes(host+0x13f1b72,"\x49\x8b\x86\xa8\x08\x00\x00\x48\x8b\x1c\xc8",11) ||
       !spot_bytes(host+0x13f1b8f,"\x48\x8b\xbb\x48\x4a\x00\x00",7) ||
       !spot_bytes(host+0x1b08c52,"\x49\x8b\xf0",3) ||
       !spot_bytes(host+0x1b08f10,"\xf6\x86\xd1\x1d\x00\x00\x04",7) ||
       !spot_bytes(host+0x1b08dc7,"\x88\x45\xa2",3))) return false;
  Addr previous=repair_mod;
  a5_ammo_ready=gameplay_install(host,mask,hooks,ARRAYSIZE(hooks),"alpha5 host ammo");
  repair_mod=previous;
  if (a5_ammo_ready) plog("alpha5 host_ammo stage=ready simulation=%u client=%u",simulation,client);
  return a5_ammo_ready;
}

/* Host ammunition. The first two tests need no research input. The last one
   maps the 5161504 host as data and runs its own weapon routines. */
#define AMMO_STATE 0x2d0
static BYTE ammo_player[3][0x1de0],ammo_soldier[0x300],ammo_seat[0x200],ammo_weapons[0x1400];
static BYTE ammo_gun[2][0x4a60],ammo_state[2][2][AMMO_STATE],ammo_frame[0x400];
static Addr ammo_list[3];
BYTE ammo_equal;
extern void ammo_flags(void);
__asm__(".text\nammo_flags:\n sete ammo_equal(%rip)\n jmp frame_yes\n");

static const struct AmmoSite {
  const BYTE *code,*end,*slots;
  Addr fn;
  unsigned rva,next,owner;
  int flags;
  bool client,seat;
} ammo_sites[]={
  {R2_VENEER(a5_ammo_held),(Addr)a5_ammo_soldier,0x1397206,0x139720f,SI,-0x7e,false,false},
  {R2_VENEER(a5_ammo_holstered),(Addr)a5_ammo_soldier,0x1397485,0x1397490,SI,-0x0e,false,false},
  {R2_VENEER(a5_ammo_seat),(Addr)a5_ammo_entity,0x1ae5141,0x1ae5148,R14,0x02,false,true},
  {R2_VENEER(a5_ammo_client_held),(Addr)a5_ammo_client_soldier,0x13f1889,0x13f1890,R14,-0x1e,true,false},
  {R2_VENEER(a5_ammo_client_holstered),(Addr)a5_ammo_client_soldier,0x13f1c65,0x13f1c70,R14,0x52,true,false},
  {R2_VENEER(a5_ammo_client_seat),(Addr)a5_ammo_client_entity,0x1b08dca,0x1b08dd1,SI,-0x5e,true,true}
};

/* One weapon is held, one is holstered and the middle slot is empty. */
static void ammo_owner(const struct AmmoSite *site,unsigned who) {
  Addr player=(Addr)ammo_player[who];
  memset(ammo_state,0,sizeof ammo_state);
  memset(ammo_weapons,0,sizeof ammo_weapons);
  for (unsigned i=0;i<2;i++) {
    AT(Addr,ammo_gun[i],0x290)=AT(Addr,ammo_gun[i],0x4a48)=(Addr)ammo_state[i][0];
    AT(Addr,ammo_gun[i],0x4a50)=i ? (Addr)ammo_state[i][1] : 0;
  }
  ammo_list[0]=(Addr)ammo_gun[0]; ammo_list[1]=0; ammo_list[2]=(Addr)ammo_gun[1];
  Addr list=(Addr)ammo_weapons+(site->client ? 0x8a8 : 0x7c0);
  AT(Addr,list,0)=(Addr)ammo_list;
  AT(Addr,list,8)=(Addr)(ammo_list+3);
  AT(Addr,ammo_soldier,0x190)=AT(Addr,ammo_soldier,0x288)=player;
  AT(Addr,ammo_seat,0xa8)=player;
  AT(Addr,ammo_weapons,0x20)=(Addr)(site->seat ? ammo_seat : ammo_soldier);
  AT(Addr,ammo_weapons,0x8d8)=(Addr)ammo_soldier;
}

static void ammo_run(const struct AmmoSite *site,Addr entry) {
  for (unsigned i=0;i<15;i++) frame_gpr[i]=(Addr)ammo_frame;
  for (unsigned i=0;i<16;i++) frame_xmm[i]=i+1;
  frame_gpr[BP]=(Addr)(ammo_frame+0x100);
  frame_gpr[site->owner]=site->client && site->seat ? AT(Addr,ammo_seat,0xa8) : (Addr)ammo_weapons;
  Addr before[15];
  memcpy(before,frame_gpr,sizeof before);
  if (entry) { frame_entry=entry; run_game_frame(); }
  else run(site->code,site->end,site->slots,site->fn,(Addr)ammo_flags,0,0);
  assert(frame_branch);
  /* Only the displaced instruction may change a register. */
  Addr cx=site->next==0x139720f ? before[CX] : site->next==0x1ae5148 ? before[R14]+0x180 :
    site->next==0x1b08dd1 ? before[DI]+0x1b8 :
    AT(Addr,before[site->next==0x1397490 ? BX : R14],site->next==0x1397490 ? 0x288 : site->next==0x13f1890 ? 0x908 : 0x8f0);
  for (unsigned i=0;i<15;i++) assert(frame_gpr[i]==(i==CX ? cx : before[i]));
  for (unsigned i=0;i<16;i++) assert(frame_xmm[i]==i+1);
}

static void ammo_sites_pass(Addr host) {
  memset(ammo_player,0,sizeof ammo_player);
  for (unsigned i=0;i<3;i++) AT(Addr,ammo_player[i],0x38)=81+i;
  ammo_player[0][0x1dd1]=4;
  const BYTE modes[]={0,A5_AMMO_MAGS,A5_AMMO_FULL};
  for (unsigned s=0;s<ARRAYSIZE(ammo_sites);s++) for (unsigned m=0;m<3;m++) for (unsigned who=0;who<3;who++) {
    const struct AmmoSite *site=ammo_sites+s;
    ammo_owner(site,who);
    BYTE bits=modes[m],want=who ? 0 : bits;
    a5_ammo_publish((Addr)ammo_player[0],81,site->client ? 0 : bits);
    a5_ammo_client=site->client ? bits : 0;
    BYTE *flags=ammo_frame+0x100+site->flags;
    bool clears=site->next==0x1397490 || site->next==0x13f1c70;
    memset(ammo_frame,0,sizeof ammo_frame);
    *flags=0x0b;
    ammo_run(site,host ? host+site->rva : 0);
    assert(*flags==((clears ? 0x09 : 0x0b)|want));
    for (unsigned i=0;i<2;i++) for (unsigned j=0;j<2;j++) {
      bool marked=want && !site->seat && (!j || (site->client && i));
      assert(ammo_state[i][j][0x2a0]==(marked && want&A5_AMMO_MAGS ? 0x40 : 0));
      assert(ammo_state[i][j][0x2a1]==(marked && want&A5_AMMO_SHOTS ? 4 : 0));
    }
  }
  /* A bot that takes over the same memory has another identity. */
  ammo_owner(ammo_sites,0);
  a5_ammo_publish((Addr)ammo_player[0],81,A5_AMMO_FULL);
  AT(Addr,ammo_player[0],0x38)=T5_BOT_BASE+1;
  assert(!a5_ammo_server((Addr)ammo_player[0]) && !a5_ammo_server(0));
  a5_ammo_publish(0,0,A5_AMMO_FULL);
  assert(!a5_ammo_bits);
  a5_ammo_client=0;
}

static void ammo_frames(void) {
  static BYTE gun[0x400];
  ammo_sites_pass(0);
  /* The held site falls through to a conditional jump on its own compare. */
  for (unsigned empty=0;empty<2;empty++) {
    ammo_owner(ammo_sites,0);
    gun[0x349]=!empty;
    frame_gpr[SI]=(Addr)ammo_weapons;
    frame_gpr[BP]=(Addr)(ammo_frame+0x100);
    frame_gpr[R12]=(Addr)gun;
    run(R2_VENEER(a5_ammo_held),(Addr)a5_ammo_soldier,(Addr)ammo_flags,0,0);
    assert(ammo_equal==empty);
  }
  puts("v0.5 host ammo: held, holstered, seat, prediction, other players, reused slot and displaced code passed");
}

/* Ownership rules, hot reload and the mapping shared with the host's client. */
static void ammo_host(void) {
  static T5Panel shared;
  static T5Guests guests;
  Addr slots[3];
  T5Panel *old_panel=t5_panel;
  bool server=alpha_server;
  Addr human=t5_human;
  for (unsigned i=0;i<3;i++) {
    slots[i]=(Addr)ammo_player[i];
    AT(Addr,ammo_player[i],0x38)=81+i;
  }
  t5_panel=&shared;
  a5_ammo_mode=A5_AMMO_MAGS;
  alpha_server=false;
  t5_human=slots[0];
  a5_ammo_refresh(5000);
  assert(a5_ammo_server(slots[0])==A5_AMMO_MAGS && a5_ammo_client==A5_AMMO_MAGS && !a5_ammo_server(slots[1]));
  t5_human=0;
  a5_ammo_refresh(5001);
  assert(!a5_ammo_bits && !a5_ammo_client);

  alpha_server=true;
  a5_ammo_client=0;
  a5_ammo_mode=A5_AMMO_FULL;
  guests=(T5Guests){.slots=(Addr)slots,.count=1};
  guests.players[0]=(T5Guest){.player=slots[1],.id=82,.slot=1,.team=1};
  t5_publish_guests(&guests);
  memset(t5_remote,0,sizeof t5_remote);
  a5_ammo_refresh(5000);
  assert(!a5_ammo_bits && !shared.host_ammo); /* a friend alone on the server */
  shared.host_client=5010;                    /* written just after our timestamp */
  a5_ammo_refresh(5000);
  assert(a5_ammo_server(slots[1])==A5_AMMO_FULL && shared.host_ammo==A5_AMMO_FULL && !a5_ammo_client);
  a5_ammo_refresh(5010+2501);
  assert(!a5_ammo_bits && !shared.host_ammo);
  guests.count=2;
  guests.players[1]=(T5Guest){.player=slots[0],.id=81,.slot=0,.team=2};
  t5_publish_guests(&guests);
  a5_ammo_refresh(5010);
  assert(!a5_ammo_bits);                      /* ambiguous until the host is bound */
  t5_remote[0].controls=true;
  a5_ammo_refresh(5010);
  assert(a5_ammo_server(slots[0])==A5_AMMO_FULL && !a5_ammo_server(slots[1]));
  a5_ammo_mode=0;
  a5_ammo_refresh(5020);
  assert(!a5_ammo_bits && !shared.host_ammo);

  /* The host may need to bind even when seats and team changes are disabled. */
  unsigned priority=t5_priority;
  bool yield=t5_fixed_yield;
  t5_priority=0;
  t5_fixed_yield=false;
  memset(t5_remote,0,sizeof t5_remote);
  for (unsigned on=0;on<2;on++) {
    a5_ammo_mode=on ? A5_AMMO_MAGS : 0;
    t5_remote[0]=(__typeof__(t5_remote[0])){.id=81,.player=slots[0],.ticket=7,.team=2};
    AT(unsigned,slots[0],0x1c34)=2;
    AT(unsigned,slots[0],0x1d08)=0;
    shared.request=((LONG64)6000<<32)|(7<<12)|13;
    t5_server_input((Addr)slots,3,6001);
    assert(t5_remote[0].controls==on);
    t5_server_roster(&guests,6002);
    assert(!!(shared.flags&32)==on);
  }

  WCHAR folder[MAX_PATH],file[MAX_PATH];
  assert(GetTempPathW(MAX_PATH,folder) && GetTempFileNameW(folder,L"amm",0,file));
  const struct { const WCHAR *text; BYTE mode; } values[]={{L"reserve",A5_AMMO_MAGS},{L"Magazine",A5_AMMO_FULL},
    {L"off",0},{L"magazine",A5_AMMO_FULL},{L"999",0},{NULL,0}};
  bool rules=a5_rules_ready;
  a5_rules_ready=a5_ammo_ready=true;
  for (unsigned i=0;i<ARRAYSIZE(values);i++) {
    assert(WritePrivateProfileStringW(L"OfflineAI",L"HostAmmo",values[i].text,file));
    a5_read_rules(file);
    assert(a5_ammo_mode==values[i].mode);
  }
  assert(WritePrivateProfileStringW(L"OfflineAI",L"HostAmmo",L"magazine",file));
  a5_ammo_ready=false; /* failed installation */
  a5_read_rules(file);
  assert(!a5_ammo_mode);
  assert(DeleteFileW(file));
  a5_rules_ready=rules;
  a5_ammo_refresh(6010);
  t5_server_reset();
  t5_priority=priority;
  t5_fixed_yield=yield;
  t5_panel=old_panel;
  alpha_server=server;
  t5_human=human;
  puts("v0.5 host ammo: solo, sole guest, bound host, friends, stale client, hot reload and binding passed");
}

static void ammo_exit(BYTE *at) {
  const BYTE code[]={0xff,0x25,0,0,0,0};
  DWORD old;
  Addr target=(Addr)ammo_flags;
  assert(VirtualProtect(at,14,PAGE_EXECUTE_READWRITE,&old));
  memcpy(at,code,sizeof code);
  memcpy(at+sizeof code,&target,sizeof target);
  assert(VirtualProtect(at,14,PAGE_EXECUTE_READ,&old) && FlushInstructionCache(GetCurrentProcess(),at,14));
}

/* Pass the 5161504 host executable. Never run its entry point. Hook the real
   sites, then feed the result to its own context copy, discharge and reload. */
static void ammo_engine(const char *exe) {
  BYTE *host=map_engine(exe);
  DWORD old;
  Addr marker=repair_mod;
  assert(a5_ammo_start((Addr)host,true,true) && repair_mod==marker);
  for (unsigned i=0;i<ARRAYSIZE(ammo_sites);i++) {
    assert(host[ammo_sites[i].rva]==0xe9);
    ammo_exit(host+ammo_sites[i].next);
  }
  ammo_sites_pass((Addr)host);
  ammo_exit(host+0x1aeb069);

  static BYTE synced[0x60],weapon[0x60],reload_type[0x10],context[0x80],gun[AMMO_STATE];
  unsigned limits[3]={8,3,8};
  Addr *settings=(Addr *)(host+0x37a5e60);
  assert(VirtualProtect(settings,sizeof *settings,PAGE_WRITECOPY,&old));
  *settings=(Addr)synced;
  AT(unsigned,reload_type,8)=1;
  BYTE (*has_ammo)(Addr)=(BYTE (*)(Addr))(host+0x1ae6ae0);
  void (*reload)(Addr)=(void (*)(Addr))(host+0x1ae85d0);
  void (*discharge)(Addr)=(void (*)(Addr))(host+0x1adbf50);
  const struct { BYTE bits; unsigned magazine,reserve,fired,loaded,left,dry; } cases[]={
    {0,5,3,4,7,0,false},
    {A5_AMMO_MAGS,5,0,4,8,0,true},
    {A5_AMMO_FULL,5,0,5,8,0,true},
    {A5_AMMO_FULL,5,3,5,8,3,true},
  };
  for (unsigned i=0;i<ARRAYSIZE(cases);i++) {
    memset(gun,0,sizeof gun);
    AT(Addr,gun,0x130)=(Addr)weapon;
    AT(Addr,gun,0x138)=(Addr)limits;
    AT(Addr,gun,0x288)=(Addr)reload_type;
    AT(int,gun,0x248)=-1;
    AT(unsigned,gun,0x220)=cases[i].magazine;
    AT(unsigned,gun,0x224)=cases[i].reserve;
    context[0x62]=cases[i].bits;
    frame_gpr[BX]=(Addr)gun;
    frame_gpr[DI]=(Addr)context;
    frame_entry=(Addr)host+0x1aeb038;
    run_game_frame();
    discharge((Addr)gun+0x120);
    assert(AT(unsigned,gun,0x220)==cases[i].fired);
    reload((Addr)gun);
    assert(AT(unsigned,gun,0x220)==cases[i].loaded && AT(unsigned,gun,0x224)==cases[i].left);
    AT(unsigned,gun,0x220)=AT(unsigned,gun,0x224)=0;
    assert(has_ammo((Addr)gun)==cases[i].dry);
    reload((Addr)gun);
    assert(AT(unsigned,gun,0x220)==(cases[i].bits ? 8 : 0));
    /* Turning the setting off takes effect at the next context copy. */
    context[0x62]=0;
    AT(unsigned,gun,0x220)=AT(unsigned,gun,0x224)=0;
    frame_gpr[BX]=(Addr)gun;
    frame_gpr[DI]=(Addr)context;
    run_game_frame();
    assert(!has_ammo((Addr)gun));
  }
  puts("5161504 host ammo: 6 installed sites, native context copy, discharge, reload, empty weapon and disable passed");
}

/* Damage to the vehicle a human is driving. The first two tests need no
   research input. The last one maps the 5161504 host as data and runs its own
   damage routines with only their leaf calls replaced. */
static _Alignas(16) BYTE ride_player[3][0x1de0],ride_hull[2][0x800],ride_health[0x400],ride_hit[0xd0];
static Addr ride_entry[2],ride_giver[2],ride_link,ride_slots[3];

static void ride_reset(unsigned hull,unsigned attacker,float amount) {
  ride_entry[0]=(Addr)ride_hull[hull];
  AT(Addr,ride_health,8)=(Addr)ride_entry;
  memset(ride_hit,0,sizeof ride_hit);
  AT(float,ride_hit,0x88)=amount;
  /* The hit keeps a weak reference whose target points eight bytes in. */
  ride_link=attacker<3 ? (Addr)ride_player[attacker]+8 : 0;
  ride_giver[1]=(Addr)&ride_link;
  AT(Addr,ride_hit,0xb0)=(Addr)ride_giver;
}
static void ride_seat(unsigned who,Addr hull,unsigned seat) {
  AT(Addr,ride_player[who],0x1d38)=hull;
  AT(unsigned,ride_player[who],0x1d30)=seat;
}
static float ride_scale(unsigned hull,unsigned attacker,float amount) {
  ride_reset(hull,attacker,amount);
  return a5_vehicle_scale((Addr)ride_health,(Addr)ride_hit);
}
/* Players 0 and 2 are human. Player 1 is the bot in slot 0. */
static void ride_people(bool server) {
  static T5Guests guests;
  for (unsigned i=0;i<3;i++) {
    ride_slots[i]=(Addr)ride_player[i];
    AT(Addr,ride_player[i],0x38)=81+i;
    AT(unsigned,ride_player[i],0x1d08)=i;
    ride_seat(i,0,UINT32_MAX);
  }
  AT(Addr,ride_player[1],0x38)=T5_BOT_BASE+1;
  AT(Addr,repair_mod,0x75bfb00)=ride_slots[1];
  AT(unsigned,repair_mod,0x75b66dc)=1;
  AT(Addr,repair_mod,0x7c196d8)=81;
  alpha_server=server;
  t5_human=server ? 0 : ride_slots[0];
  guests=(T5Guests){.slots=(Addr)ride_slots,.count=2};
  guests.players[0]=(T5Guest){.player=ride_slots[0],.id=81,.slot=0,.team=1};
  guests.players[1]=(T5Guest){.player=ride_slots[2],.id=83,.slot=2,.team=2};
  t5_publish_guests(server ? &guests : NULL);
}

static void vehicle_rules(void) {
  Addr marker=repair_mod;
  bool server=alpha_server;
  repair_mod=(Addr)calloc(1,0x7d20000);
  assert(repair_mod);
  Addr human=t5_human,tank=(Addr)ride_hull[0];
  for (unsigned mode=0;mode<2;mode++) {
    ride_people(mode);
    t5_vehicle_percent=1;
    ride_seat(0,tank,0);
    assert(ride_scale(0,1,400)==0.01f);          /* the driven vehicle, hit by a bot */
    assert(ride_scale(1,1,400)==1);              /* another vehicle */
    assert(ride_scale(0,1,-25)==1 && ride_scale(0,1,0)==1 && ride_scale(0,1,NAN)==1); /* repair */
    assert(ride_scale(0,2,400)==(mode ? 1 : 0.01f)); /* PvP stays native on a server */
    assert(ride_scale(0,3,400)==(mode ? 1 : 0.01f)); /* collision without an attacker */
    ride_seat(0,tank,1);
    assert(ride_scale(0,1,400)==1);              /* gunner, a bot drives */
    ride_seat(0,tank,0);
    AT(Addr,ride_player[0],0x38)=T5_BOT_BASE+7;  /* reused player memory */
    assert(ride_scale(0,1,400)==1);
    AT(Addr,ride_player[0],0x38)=81;
    ride_seat(0,0,0);
    ride_seat(1,tank,0);
    assert(ride_scale(0,1,400)==1);              /* driven by a bot */
    ride_seat(1,0,0);
    ride_seat(2,tank,0);
    assert(ride_scale(0,1,400)==(mode ? 0.01f : 1)); /* every human on a server */
    ride_seat(2,0,0);
    ride_seat(0,tank,0);
    t5_vehicle_percent=100;
    assert(ride_scale(0,1,400)==1);
    t5_vehicle_percent=300;
    assert(ride_scale(0,1,400)==3);
    if (mode) t5_publish_guests(NULL);
    else t5_human=0;
    assert(ride_scale(0,1,400)==1);              /* no live match */
  }

  /* The global rate is for soldiers and must not reach the vehicle. */
  WCHAR folder[MAX_PATH],file[MAX_PATH];
  assert(GetTempPathW(MAX_PATH,folder) && GetTempFileNameW(folder,L"veh",0,file));
  const struct { const WCHAR *taken; unsigned percent; } values[]={{L"1",1},{L"0",100},{L"300",300},{L"301",100},{NULL,100}};
  assert(WritePrivateProfileStringW(L"OfflineAI",L"soldier_damage_percent",L"200",file));
  for (unsigned i=0;i<ARRAYSIZE(values);i++) {
    assert(WritePrivateProfileStringW(L"OfflineAI",L"player_damage_taken_percent",values[i].taken,file));
    t5_read_combat(file);
    assert(t5_vehicle_percent==values[i].percent);
  }
  assert(DeleteFileW(file));

  /* Only the hull and horse callbacks count a hit. A reload starts over. */
  ride_people(false);
  ride_seat(0,tank,0);
  t5_vehicle_percent=1;
  ride_reset(0,1,400);
  assert(!a5_vehicle_hits);
  a5_vehicle_scale((Addr)ride_health,(Addr)ride_hit);
  assert(!a5_vehicle_hits && a5_vehicle_hit((Addr)ride_health,(Addr)ride_hit)==0.01f && a5_vehicle_hits==1);
  float pair[2];
  memcpy(pair,(const void *)&a5_vehicle_last,sizeof pair);
  assert(pair[0]==400 && fabsf(pair[1]-4)<1e-5f && AT(float,ride_hit,0x88)==400);
  t5_reset_combat();
  assert(!a5_vehicle_hits && !a5_vehicle_last);
  t5_vehicle_percent=100;
  free((void *)repair_mod);
  repair_mod=marker;
  alpha_server=server;
  t5_human=human;
  puts("v0.5 vehicle damage: driver, gunner, bot, repair, PvP, reused player, settings and counters passed");
}

static Addr ride_seen[2];
static float ride_quarter(Addr health,Addr hit) {
  ride_seen[0]=health;
  ride_seen[1]=hit;
  return 0.25f;
}
/* Every live register survives and only the loaded amount changes. */
static void vehicle_frames(void) {
  const struct { const BYTE *code,*end,*slots; unsigned health,hit,amount; float want; } sites[]={
    {R2_VENEER(a5_vehicle_hull),R14,R13,6,100},
    {R2_VENEER(a5_vehicle_parts),SI,R13,6,300},  /* keeps its modifier, 3 here */
    {R2_VENEER(a5_vehicle_horse),SI,DI,1,100}
  };
  ride_reset(0,1,400);
  for (unsigned s=0;s<ARRAYSIZE(sites);s++) {
    for (unsigned i=0;i<15;i++) frame_gpr[i]=1000+i;
    for (unsigned i=0;i<16;i++) frame_xmm[i]=i+1;
    if (s==1) frame_xmm[6]=3;
    frame_gpr[sites[s].health]=(Addr)ride_health;
    frame_gpr[sites[s].hit]=(Addr)ride_hit;
    Addr before[15];
    memcpy(before,frame_gpr,sizeof before);
    run(sites[s].code,sites[s].end,sites[s].slots,(Addr)ride_quarter,(Addr)frame_yes,0,0);
    assert(frame_branch && ride_seen[0]==(Addr)ride_health && ride_seen[1]==(Addr)ride_hit);
    assert(!memcmp(before,frame_gpr,sizeof before));
    for (unsigned i=0;i<16;i++) assert(frame_xmm[i]==(i==sites[s].amount ? sites[s].want : i+1));
  }
  puts("v0.5 vehicle damage: hull, parts and horse registers passed");
}

static float ride_sent[3];
static unsigned ride_calls[3];
/* Leaf replacements. The health pool refuses the damage after recording it,
   which takes the stock routine straight to its common exit. */
static int ride_pool(Addr pool,float amount) {
  assert(pool==(Addr)ride_hull[1]);
  ride_sent[0]=amount;
  ++ride_calls[0];
  return -1;
}
static void ride_part(Addr part,float amount) {
  assert(part==(Addr)ride_player[2]);
  ride_sent[1]=amount;
  ++ride_calls[1];
}
static void ride_zone(Addr health,Addr hit,float amount) {
  assert(health==(Addr)ride_health && hit==(Addr)ride_hit);
  ride_sent[2]=amount;
  ++ride_calls[2];
}
static float ride_hundred(void) { return 100; }
static float ride_one(void) { return 1; }
static Addr ride_same(Addr first) { return first; }
static void ride_modifier(float *out) { out[0]=1; out[2]=0; }

/* Pass the 5161504 host executable. Never run its entry point. */
static void vehicle_engine(const char *exe) {
  BYTE *host=map_engine(exe);
  Addr marker=repair_mod;
  const unsigned sites[]={0xd37522,0x15f45e5,0x15f4c10};
  /* One changed dependency must leave every site alone. */
  BYTE odd=host[0xd31750]^1;
  view_write(host+0xd31750,&odd,1);
  assert(!a5_vehicle_start((Addr)host));
  for (unsigned i=0;i<3;i++) assert(host[sites[i]]==0xf3);
  odd^=1;
  view_write(host+0xd31750,&odd,1);
  assert(a5_vehicle_start((Addr)host) && repair_mod==marker);
  for (unsigned i=0;i<3;i++) assert(host[sites[i]]==0xe9);

  const BYTE nothing[]={0x31,0xc0,0xc3};
  const unsigned empty[]={0xd33cc0,0xd339e0,0x15f2a90,0xe70e10,0xcdc7d0,0x2807b60,0xd834a0,0x2f9360,
    0x8e0d90,0xafeef0,0x1ad68e0,0x27eb230,0x6f20b0,0x150d530};
  for (unsigned i=0;i<ARRAYSIZE(empty);i++) view_write(host+empty[i],nothing,sizeof nothing);
  view_jump(host+0xcf5740,(Addr)ride_hundred);
  view_jump(host+0xcf5b40,(Addr)ride_hundred);
  view_jump(host+0xd36b10,(Addr)ride_pool);
  view_jump(host+0x155fa20,(Addr)ride_part);
  view_jump(host+0xd2d2b0,(Addr)ride_one);
  view_jump(host+0x1561e50,(Addr)ride_one);
  view_jump(host+0x4f6b50,(Addr)ride_same);
  view_jump(host+0xce2af0,(Addr)ride_modifier);

  repair_mod=(Addr)calloc(1,0x7d20000);
  assert(repair_mod);
  alpha_ai=alpha5=true;
  ride_people(false);
  static _Alignas(16) BYTE node[0x60],transform[0x200],context[0x100];
  static Addr table[0x50],parts[1];
  DWORD old;
  Addr *world=(Addr *)(host+0x39c62e0);
  assert(VirtualProtect(world,sizeof *world,PAGE_WRITECOPY,&old));
  *world=(Addr)context;
  transform[0xb]=0x6c;
  AT(Addr,node,8)=(Addr)transform;
  parts[0]=(Addr)ride_player[2];
  table[0x140/8]=(Addr)ride_zone;

  typedef Addr (*Apply)(Addr,Addr,Addr);
  Apply vehicle=(Apply)(host+0x15f4520),horse=(Apply)(host+0x15f4af0);
  Addr result[8];
  /* Flag 8 skips the class modifiers, 4 is an explosion, 40 is a part-only hit. */
  const struct { BYTE flags; float amount; bool hull,part,zone; } cases[]={
    {0x08,400,true,false,false},
    {0x0c,400,true,true,false},
    {0x48,400,false,false,true},
    {0x08,-25,true,false,false},
  };
  for (unsigned driving=0;driving<2;driving++) for (unsigned i=0;i<ARRAYSIZE(cases);i++) {
    float rate=driving && cases[i].amount>0 ? 0.01f : 1;
    memset(ride_health,0,sizeof ride_health);
    ride_reset(0,1,cases[i].amount);
    ride_hit[0xa4]=cases[i].flags;
    AT(Addr,ride_hull[0],0x30)=(Addr)ride_hull[1]+0x100;
    AT(Addr,ride_health,0)=(Addr)table;
    AT(Addr,ride_health,0x10)=(Addr)context;
    AT(Addr,ride_health,0x78)=(Addr)ride_hull[1];
    AT(Addr,ride_health,0x160)=(Addr)parts;
    AT(Addr,ride_health,0x168)=(Addr)(parts+1);
    AT(Addr,ride_health,0x180)=(Addr)node;
    ride_seat(0,driving ? (Addr)ride_hull[0] : 0,0);
    t5_vehicle_percent=1;
    memset(ride_sent,0,sizeof ride_sent);
    memset(ride_calls,0,sizeof ride_calls);
    assert(vehicle((Addr)ride_health,(Addr)result,(Addr)ride_hit)==(Addr)result);
    assert(ride_calls[0]==cases[i].hull && ride_calls[1]==cases[i].part && ride_calls[2]==cases[i].zone);
    for (unsigned j=0;j<3;j++)
      assert(fabsf(ride_sent[j]-(ride_calls[j] ? cases[i].amount*rate : 0))<1e-4f);
    assert(AT(float,ride_hit,0x88)==cases[i].amount);

    if (cases[i].flags!=0x08) continue;
    memset(ride_health,0,sizeof ride_health);
    ride_reset(0,1,cases[i].amount/8);
    ride_hit[0xa4]=8;
    AT(float,ride_health,0x20)=90;
    AT(float,ride_health,0x24)=100;
    assert(horse((Addr)ride_health,(Addr)result,(Addr)ride_hit)==(Addr)result);
    assert(fabsf(AT(float,ride_health,0x20)-(90-cases[i].amount/8*rate))<1e-4f);
  }
  t5_vehicle_percent=100;
  free((void *)repair_mod);
  repair_mod=marker;
  puts("5161504 vehicle damage: 3 installed sites, native hull, explosion parts, part-only hit, repair and horse passed");
}

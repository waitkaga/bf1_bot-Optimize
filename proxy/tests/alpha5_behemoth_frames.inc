/* Summon a behemoth and take its driver seat. The game functions are stubs.
   The message fields are compared with the ones MSK sends itself. */
static Addr call_player[4][2048],call_chair[3][32],call_tables[3],call_hull[2][80],call_model[2][64],call_health[2][16];
static Addr call_system[8],call_node[8],call_bucket[7],call_world[8],call_listener[2];
static unsigned call_sent,call_team;
static bool call_arrives,call_live=true,call_reject;
static BYTE round_live(void) { return call_live; }
static Addr game_type(unsigned hash) { return hash; }
static void send_message(Addr system,const A5Message *m) {
  assert(system==(Addr)call_system && !memcmp(m,"\xef\x32\xdc\x72\xfa\x2b\xdd\x4d\x96\xd6\x7c\x44\xe3\x63\x24\xc3",16) && !m->sender && !m->unused[0]);
  assert(m->end-m->begin==3 && m->limit==m->end);
  const A5Property *p=m->begin;
  assert(p[0].type==0xcc97257 && p[0].name==0x7c885558 && !p[0].unused);
  assert(p[1].type==0x9638b221 && p[1].name==0xde585be1 && !p[1].unused);
  assert(p[2].type==0x9638b221 && p[2].name==0xeeb8fdb0 && !p[2].unused);
  call_team=*(const unsigned *)p[0].value;
  assert(*(const BYTE *)p[1].value==(call_team==1) && *(const BYTE *)p[2].value==(call_team==2));
  ++call_sent;
  /* The map removes whatever is alive, then the new one appears. */
  AT(float,call_health[1],0x40)=0;
  if (call_arrives) AT(float,call_health[0],0x40)=14500;
}
static BYTE leave_call(Addr p,BYTE force,BYTE notify) {
  assert(!force && notify);
  unsigned at=spot_int(p+0x1d30);
  assert(call_chair[at][21]==p);
  call_chair[at][21]=0;
  AT(Addr,p,0x1d38)=AT(Addr,p,0x1d58)=spot_ptr(p+0x1d18);
  return 1;
}
static BYTE enter_call(Addr p,Addr entity,unsigned seat) {
  assert(entity==(Addr)call_hull[0] && seat<3 && !call_chair[seat][21]);
  if (call_reject && p==(Addr)call_player[0]) return 0;
  AT(Addr,p,0x1d38)=AT(Addr,p,0x1d58)=entity;
  AT(unsigned,p,0x1d30)=AT(unsigned,p,0x1d50)=seat;
  call_chair[seat][21]=p;
  return 1;
}
static void call_reset(void) {
  for (unsigned i=0;i<3;i++) call_chair[i][21]=0;
  for (unsigned i=0;i<4;i++) AT(Addr,call_player[i],0x1d38)=AT(Addr,call_player[i],0x1d58)=0;
  for (unsigned i=0;i<2;i++) AT(float,call_health[i],0x40)=0;
  a5_summon.player=0;
  call_sent=call_team=0;
  call_arrives=call_live=true;
  call_reject=false;
}
static T5BotView call_view(void) {
  T5BotView live;
  assert(t5_player_view((Addr)call_player[0],&live));
  return live;
}

static void behemoth_summon(void) {
  static T5Panel shared;
  T5Panel *old_panel=t5_panel;
  Addr old_host=t5_host,old_mod=repair_mod,human=t5_human,slots[4];
  __typeof__(t5_enter) old_enter=t5_enter;
  __typeof__(a5_dismount) old_dismount=a5_dismount;
  bool server=alpha_server,yield=t5_fixed_yield;
  unsigned priority=t5_priority;
  BYTE ammo=a5_ammo_mode;
  t5_host=(Addr)calloc(1,0x3a06d00);
  repair_mod=(Addr)calloc(1,0x7d20000);
  assert(t5_host && repair_mod);
  a5_round_live=round_live;
  a5_type=game_type;
  a5_send=send_message;
  t5_enter=enter_call;
  a5_dismount=leave_call;
  AT(Addr,t5_host,0x3a02c98)=(Addr)call_system;
  AT(Addr,t5_host,0x39c62e8)=(Addr)call_world;
  AT(unsigned,call_world,0x28)=1;
  call_system[2]=(Addr)call_bucket;
  call_system[3]=7;
  call_bucket[0x72dcacc6u%7]=(Addr)call_node;
  memcpy(call_node,a5_arrival,16);
  call_node[2]=(Addr)call_listener;
  call_node[3]=(Addr)(call_listener+2);
  AT(unsigned,repair_mod,0x7c25dd0)=2;
  for (unsigned i=0;i<2;i++) {
    call_model[i][0x1d8/8]=(Addr)"Gameplay/Vehicles/RUS_ArmoredTrain/RUS_ArmoredTrain";
    AT(Addr,call_hull[i],0x30)=(Addr)call_model[i];
    AT(Addr,call_hull[i],0x210)=(Addr)call_health[i];
    AT(Addr,call_hull[i],0x1c0)=(Addr)call_tables;
    AT(Addr,call_hull[i],0x1c8)=(Addr)(call_tables+3);
    AT(unsigned,call_hull[i],0x154)=i+1;
    CrewSnapshot *row=(CrewSnapshot *)(repair_mod+0x78f50c0+i*sizeof *row);
    *row=(CrewSnapshot){.team=i+1,.count=3,.entity=(Addr)call_hull[i],.seats=(Addr)call_tables};
  }
  for (unsigned i=0;i<3;i++) call_tables[i]=(Addr)call_chair[i];
  for (unsigned i=0;i<4;i++) {
    Addr p=slots[i]=(Addr)call_player[i];
    AT(Addr,p,0x38)=i==1 || i==2 ? T5_BOT_BASE+i : 81+i;
    AT(unsigned,p,0x1d08)=i;
    AT(unsigned,p,0x1c34)=1;
    AT(Addr,p,0x1d18)=(Addr)soldiers[i%3];
    if (i==1 || i==2) AT(Addr,repair_mod,0x75bfb00+8*(i-1))=p;
  }
  AT(unsigned,repair_mod,0x75b66dc)=2;
  AT(unsigned,call_player[3],0x1c34)=2;
  Addr me=slots[0],all=(Addr)slots;
  alpha_server=false;
  t5_human=me;
  a5_summon_on=true;
  T5BotView live;

  /* The train arrives later, and the player drives it. */
  call_reset();
  call_arrives=false;
  live=call_view();
  a5_summon_request(&live,1000);
  assert(call_sent==1 && call_team==1 && a5_summon.player==me);
  a5_summon_request(&live,1100);
  assert(call_sent==1); /* one request at a time */
  a5_summon_tick(all,4,1200);
  assert(a5_summon.player && !t5_mounted(me));
  AT(float,call_health[0],0x40)=14500;
  a5_summon_tick(all,4,1300); /* before the next look */
  assert(!t5_mounted(me));
  a5_summon_tick(all,4,1400);
  assert(call_chair[0][21]==me && !spot_int(me+0x1d30) && !a5_summon.player);
  live=call_view();
  a5_summon_request(&live,1500);
  assert(call_sent==1 && !a5_summon.player); /* already aboard */

  /* A living friendly behemoth is boarded, never replaced. Its bot driver
     moves to a free seat, or stays on foot when there is none. */
  for (unsigned full=0;full<2;full++) {
    call_reset();
    AT(float,call_health[0],0x40)=9000;
    enter_call(slots[1],(Addr)call_hull[0],0);
    enter_call(slots[2],(Addr)call_hull[0],1);
    if (full) call_chair[2][21]=slots[2];
    live=call_view();
    a5_summon_request(&live,2000);
    a5_summon_tick(all,4,2000);
    assert(!call_sent && call_chair[0][21]==me && !a5_summon.player);
    assert(t5_mounted(slots[1])==!full && call_chair[2][21]==slots[full ? 2 : 1]);
  }
  /* The entry fails on the tick of the dismount. Only the entry is repeated. */
  call_reset();
  AT(float,call_health[0],0x40)=9000;
  enter_call(slots[1],(Addr)call_hull[0],0);
  call_reject=true;
  live=call_view();
  a5_summon_request(&live,3000);
  a5_summon_tick(all,4,3000);
  assert(!call_chair[0][21] && a5_summon.evicted && a5_summon.next==3000);
  call_reject=false;
  a5_summon_tick(all,4,3033);
  assert(call_chair[0][21]==me);
  /* A bot that took the seat back keeps it. */
  call_reset();
  AT(float,call_health[0],0x40)=9000;
  enter_call(slots[1],(Addr)call_hull[0],0);
  live=call_view();
  a5_summon_request(&live,3000);
  a5_summon.evicted=true;
  a5_summon_tick(all,4,3000);
  a5_summon_tick(all,4,13000);
  assert(call_chair[0][21]==slots[1] && !t5_mounted(me) && !a5_summon.player);

  /* A wreck does not count. A human in the enemy's behemoth is not removed. */
  call_reset();
  live=call_view();
  AT(float,call_health[1],0x40)=5000;
  call_chair[1][21]=slots[2];
  a5_summon_request(&live,4000);
  assert(call_sent==1 && a5_summon.player==me);
  call_reset();
  AT(float,call_health[1],0x40)=5000;
  alpha_server=true;
  T5Guests guests={.slots=all,.count=2,.teams=6};
  guests.players[0]=(T5Guest){.player=me,.id=81,.slot=0,.team=1,.body=live.body};
  guests.players[1]=(T5Guest){.player=slots[3],.id=84,.slot=3,.team=2};
  t5_publish_guests(&guests);
  call_chair[1][21]=slots[3];
  a5_summon_request(&live,4000);
  assert(!call_sent && !a5_summon.player);

  /* Nothing is sent on an unsupported map or outside a round. */
  for (unsigned i=0;i<6;i++) {
    call_reset();
    call_live=i!=0;
    AT(unsigned,call_world,0x28)=i==1 ? 2 : 1;
    AT(unsigned,repair_mod,0x78ecfbc)=i==2;
    call_node[3]=i==3 ? call_node[2] : (Addr)(call_listener+2);
    AT(BYTE,call_node,0)=i==4 ? 0 : 0xef;
    call_system[3]=i==5 ? 0 : 7;
    a5_summon_request(&live,5000);
    assert(!call_sent && !a5_summon.player);
  }
  AT(BYTE,call_node,0)=0xef;
  call_system[3]=7;
  for (unsigned i=0;i<4;i++) { /* off, dead, mounted, no team */
    call_reset();
    T5BotView view=live;
    a5_summon_on=i!=0;
    if (i==1) view.body=0;
    if (i==2) AT(Addr,me,0x1d38)=(Addr)call_hull[1];
    if (i==3) view.team=0;
    a5_summon_request(&view,5000);
    assert(!call_sent && !a5_summon.player);
  }
  a5_summon_on=true;

  /* No arrival, a changed team, another player in the slot or a vehicle. */
  for (unsigned i=0;i<4;i++) {
    call_reset();
    call_arrives=false;
    a5_summon_request(&live,6000);
    assert(a5_summon.player==me);
    if (i==1) AT(unsigned,me,0x1c34)=2;
    if (i==2) AT(Addr,me,0x38)=99;
    if (i==3) AT(Addr,me,0x1d38)=(Addr)call_hull[1];
    a5_summon_tick(all,4,i ? 6200 : 15900);
    assert(!a5_summon.player==(i!=0));
    a5_summon_tick(all,4,16100);
    assert(!a5_summon.player && !t5_mounted(slots[1]));
    AT(unsigned,me,0x1c34)=1;
    AT(Addr,me,0x38)=81;
  }

  /* F11 from the client on this PC, with seat and team requests disabled. */
  t5_panel=&shared;
  shared.signature=0x354b534d;
  t5_priority=0;
  t5_fixed_yield=false;
  a5_ammo_mode=0;
  for (unsigned on=0;on<2;on++) {
    call_reset();
    a5_summon_on=on;
    memset(t5_remote,0,sizeof t5_remote);
    t5_server_roster(&guests,7000);
    assert(!!(shared.flags&64)==on);
    assert(!a5_shortcut(&shared,11,7001)); /* two humans, nobody bound */
    shared.request=((LONG64)7001<<32)|((LONG64)shared.slots[0].ticket<<12)|13;
    t5_server_input(all,4,7002);
    assert(t5_remote[0].controls==on);
    t5_server_roster(&guests,7010);
    assert(a5_shortcut(&shared,11,7011)==on);
    t5_server_input(all,4,7012);
    assert(call_sent==on && !!a5_summon.player==on);
  }
  a5_summon_tick(all,4,7100);
  assert(call_chair[0][21]==me);
  guests.players[0].vehicle=(Addr)call_hull[0];
  t5_server_roster(&guests,7200);
  assert(!a5_shortcut(&shared,11,7201)); /* already mounted */
  a5_summon.player=me;
  t5_server_reset();
  assert(!a5_summon.player);

  WCHAR folder[MAX_PATH],file[MAX_PATH];
  assert(GetTempPathW(MAX_PATH,folder) && GetTempFileNameW(folder,L"bhm",0,file));
  bool rules=a5_rules_ready;
  a5_rules_ready=true;
  for (unsigned i=0;i<4;i++) { /* missing, 0, 1, failed layout check */
    assert(WritePrivateProfileStringW(L"OfflineAI",L"SummonBehemoth",!i ? NULL : i==1 ? L"0" : L"1",file));
    a5_summon_ready=i<3;
    a5_read_rules(file);
    assert(a5_summon_on==(i==2));
  }
  assert(DeleteFileW(file));
  a5_rules_ready=rules;
  a5_summon_ready=a5_summon_on=false;

  free((void *)repair_mod); free((void *)t5_host);
  t5_host=old_host; repair_mod=old_mod;
  t5_human=human; t5_panel=old_panel;
  t5_enter=old_enter; a5_dismount=old_dismount;
  alpha_server=server; t5_priority=priority; t5_fixed_yield=yield; a5_ammo_mode=ammo;
  puts("v0.5 behemoth: message, arrival, driver seat, bot driver, wreck, enemy player, F11, cancel and timeout passed");
}

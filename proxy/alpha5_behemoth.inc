/* 5161504. Call in a behemoth through the map's own arrival logic, then give
   the requesting player the driver seat. The map decides the type and place.
   Its logic first removes any behemoth that is still alive, whichever team
   owns it. Never send the message while the player's team has one, or while a
   human rides the enemy's. */
typedef struct {
  Addr type;
  uint64_t name;
  const void *value;
  Addr unused;
} A5Property;
typedef struct {
  BYTE id[16];
  Addr sender;
  const A5Property *begin,*end,*limit;
  Addr unused[2];
} A5Message;
_Static_assert(sizeof(A5Property)==0x20 && offsetof(A5Message,begin)==0x18 && sizeof(A5Message)==0x40,"game message layout");

static const BYTE a5_arrival[16]={0xef,0x32,0xdc,0x72,0xfa,0x2b,0xdd,0x4d,0x96,0xd6,0x7c,0x44,0xe3,0x63,0x24,0xc3};
enum { A5_ARRIVAL_HASH=0x72dcacc6 };
static bool a5_summon_ready,a5_summon_on;
static BYTE (*a5_round_live)(void);              /* MSK: an active capture point exists */
static Addr (*a5_type)(unsigned);
static void (*a5_send)(Addr,const A5Message *);
static struct {
  Addr player,id;
  unsigned slot,team;
  ULONGLONG next,expires;
  bool evicted;
} a5_summon;

static bool a5_summon_start(Addr mod,Addr host) {
  /* The last four are MSK's own sender for the same message. */
  a5_summon_ready=a5_dismount &&
    spot_bytes(host+0x14b80b0,"\x48\x8b\xc4\x55\x48\x8d\x68\xa1\x48\x81\xec\x90\x00\x00\x00",15) &&
    spot_bytes(host+0x366dc0,"\x48\x83\xec\x18\x44\x8b\x05\x45\xd7\x3f\x03\x33\xd2\x8b\xc1\x41",16) &&
    spot_bytes(mod+0xe1e10,"\x48\x89\x5c\x24\x18\x48\x89\x74\x24\x20\x57\x48\x83\xec\x50\x48\x8b\x05\x1a\x52\x2d\x00",22) &&
    spot_bytes(mod+0xf0fa2,"\xb8\xc6\xac\xdc\x72",5) && spot_bytes(mod+0xf10db,"\xb9\x57\x72\xc9\x0c",5) &&
    spot_bytes(mod+0xf10ef,"\xb9\x21\xb2\x38\x96",5) && spot_bytes(mod+0x322920,(const char *)a5_arrival,16);
  a5_round_live=(BYTE (*)(void))(mod+0xe1e10);
  a5_type=(Addr (*)(unsigned))(host+0x366dc0);
  a5_send=(void (*)(Addr,const A5Message *))(host+0x14b80b0);
  plog("alpha5 behemoth summon stage=%s",a5_summon_ready ? "ready" : "unavailable");
  return a5_summon_ready;
}

/* A wreck can stay in MSK's list, so read the live health as well. */
static Addr a5_find_giant(unsigned team,CrewSnapshot *v) {
  unsigned n=spot_int(repair_mod+0x7c25dd0);
  for (unsigned i=0;i<n && n<=512;i++) {
    Addr entity=spot_ptr(repair_mod+0x78f50c0+i*sizeof *v);
    float health;
    if (a5_giant(entity,team) && spot_read(spot_ptr(entity+0x210)+0x40,&health,sizeof health) &&
        health>0 && t5_vehicle(entity,v)) return entity;
  }
  return 0;
}

/* Maps without a behemoth have nobody listening for the message. */
static bool a5_arrival_known(Addr system) {
  Addr buckets=spot_ptr(system+0x10);
  unsigned n=spot_int(system+0x18);
  if (!buckets || !n || n>0x10000) return false;
  Addr node=spot_ptr(buckets+8*(A5_ARRIVAL_HASH%n));
  for (unsigned i=0;i<128 && node;i++) {
    Addr row[7];
    if (!spot_read(node,row,sizeof row)) return false;
    if (!memcmp(row,a5_arrival,sizeof a5_arrival)) return row[2] && row[3]>row[2];
    node=row[6];
  }
  return false;
}

static bool a5_send_arrival(Addr system,unsigned team) {
  Addr number=a5_type(0xcc97257),boolean=a5_type(0x9638b221);
  if (!number || !boolean) return false;
  BYTE first=team==1,second=team==2;
  A5Property props[]={
    {number,0x7c885558,&team,0},
    {boolean,0xde585be1,&first,0},
    {boolean,0xeeb8fdb0,&second,0}
  };
  A5Message msg={.begin=props,.end=props+ARRAYSIZE(props),.limit=props+ARRAYSIZE(props)};
  memcpy(msg.id,a5_arrival,sizeof msg.id);
  a5_send(system,&msg);
  return true;
}

static void a5_summon_request(const T5BotView *live,ULONGLONG now) {
  if (!a5_summon_on || a5_summon.player || !playing_team(live->team) || !live->body ||
      t5_mounted(live->player)) return;
  CrewSnapshot v={0};
  Addr system=spot_ptr(t5_host+0x3a02c98),world=spot_ptr(t5_host+0x39c62e8);
  const char *stage="requested";
  if (a5_find_giant(live->team,&v)) stage="boarding";
  else if (!a5_arrival_known(system)) stage="unsupported";
  else if (spot_int(world+0x28)!=1 || spot_int(repair_mod+0x78ecfbc) || !a5_round_live()) stage="not_started";
  else {
    bool human=false;
    if (a5_find_giant(3-live->team,&v))
      for (unsigned i=0;i<v.count && !human;i++) human=t5_is_human(seat_occupant(&v,i),0);
    if (human) stage="enemy_player";
    else if (!a5_send_arrival(system,live->team)) stage="unavailable";
  }
  plog("alpha5 behemoth summon stage=%s team=%u",stage,live->team);
  if (strcmp(stage,"requested") && strcmp(stage,"boarding")) return;
  /* A train took 0.2 s in a real match. The map also has a delayed retry. */
  a5_summon.player=live->player;
  a5_summon.id=spot_ptr(live->player+0x38);
  a5_summon.slot=live->slot;
  a5_summon.team=live->team;
  a5_summon.next=now;
  a5_summon.expires=now+10000;
  a5_summon.evicted=false;
}

/* Dismount a bot driver once. If the seat cannot be taken on the same tick,
   later ticks only repeat the player's own entry. */
static bool a5_take_wheel(Addr player,unsigned team,Addr vehicle,const CrewSnapshot *v,ULONGLONG now) {
  Addr bot=seat_occupant(v,0);
  if (bot) {
    if (t5_owned(bot)<0) return a5_board(player,team); /* a friend drives */
    if (a5_summon.evicted || spot_int(bot+0x1c34)!=team) return false;
    a5_summon.evicted=true;
    if (!a5_exit(bot,vehicle,0,v)) return false;
  }
  t5_enter(player,vehicle,0);
  if (seat_occupant(v,0)!=player || spot_ptr(player+0x1d38)!=vehicle) {
    if (a5_summon.evicted) a5_summon.next=now;
    return false;
  }
  for (unsigned i=1;bot && i<v->count;i++) if (!seat_occupant(v,i)) {
    t5_enter(bot,vehicle,i);
    break;
  }
  return true;
}

static void a5_summon_tick(Addr slots,unsigned count,ULONGLONG now) {
  Addr p=a5_summon.player;
  if (!p || now<a5_summon.next) return;
  a5_summon.next=now+200;
  T5BotView live;
  CrewSnapshot v={0};
  Addr giant=0;
  const char *stage=NULL;
  if (a5_summon.slot>=count || spot_ptr(slots+8*a5_summon.slot)!=p || spot_ptr(p+0x38)!=a5_summon.id ||
      !t5_player_view(p,&live) || live.team!=a5_summon.team || t5_mounted(p)) stage="cancelled";
  else {
    giant=a5_find_giant(live.team,&v);
    if (giant && live.body && a5_take_wheel(p,live.team,giant,&v,now))
      stage=spot_int(p+0x1d30) ? "passenger" : "driving";
    else if (now>=a5_summon.expires) stage=giant ? "seat_unavailable" : "no_arrival";
  }
  if (!stage) return;
  plog("alpha5 behemoth summon stage=%s team=%u",stage,a5_summon.team);
  a5_summon.player=0;
}

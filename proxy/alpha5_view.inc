/* 5161504. Extra sight for the player on this computer: outlines through
   walls, and unspotted enemies on the minimap while using a mortar. Both reuse
   the stock client's display state. No spotting mark changes and nothing is
   sent to the server, so bots and other players are unaffected. */
enum {
  A5_VIEW_ENEMIES=1, /* outline the other team */
  A5_VIEW_BOTH=2,    /* outline both teams */
  A5_VIEW_MORTAR=4,  /* minimap while using a mortar */
  A5_VIEW_MASK=7
};
/* The renderer draws each value in its own colour: green for the own side and
   red for the enemy. */
enum { A5_OUTLINE_OWN=0xf0, A5_OUTLINE_ENEMY=0xf1 };
enum { A5_MAY_CULL=0x80000 }; /* unit+0x18, clear while outlined behind a wall */
#define A5_OUTLINES 256

typedef struct { Addr world,type,at,key,plain; BYTE advanced; } A5Units;
_Static_assert(offsetof(A5Units,advanced)==0x28 && sizeof(A5Units)==0x30,"client unit iterator layout");
typedef struct { unsigned count; Addr unit[A5_OUTLINES]; } A5Outlined;
/* Arguments of the stock full-screen outline pass. */
typedef struct { Addr stencil,unused; float colour[4]; BYTE value,rest[15]; } A5OutlinePass;
_Static_assert(offsetof(A5OutlinePass,colour)==0x10 && offsetof(A5OutlinePass,value)==0x20,"outline pass layout");

static bool a5_view_ready;
static BYTE a5_view_mode;   /* config.txt */
static BYTE a5_view_local;  /* active in this process */
static BYTE a5_view_mortar; /* the local player is using a mortar now */
static Addr a5_view_host;
/* Units drawn by the previous pass. The pointers are only compared with live
   units and never followed, so a destroyed unit needs no cleanup. */
static A5Outlined a5_outline_sets[2],*a5_outlined=a5_outline_sets;

static BYTE (*a5_client_guard)(BYTE);
static Addr (*a5_client_player)(Addr,int);
static const Addr *(*a5_unit_list)(Addr,Addr);
static Addr (*a5_next_vehicle)(A5Units *);
static Addr (*a5_next_soldier)(A5Units *);
static void (*a5_outline_parts)(Addr,unsigned,int);
static unsigned (*a5_vehicle_mark)(Addr,Addr,Addr);
static Addr (*a5_view_soldier_native)(BYTE);
static void (*a5_shade_native)(Addr,unsigned,const A5OutlinePass *);

static bool a5_is_outlined(Addr unit) {
  const A5Outlined *set=__atomic_load_n(&a5_outlined,__ATOMIC_ACQUIRE);
  for (unsigned i=0,n=set->count;i<n;i++) if (set->unit[i]==unit) return true;
  return false;
}

/* The game outlines nearby squad mates itself. Clear only what we drew. */
static void a5_outline(A5Outlined *next,Addr unit,unsigned at,BYTE value,bool soldier) {
  if (value && next->count<A5_OUTLINES) next->unit[next->count++]=unit;
  else if (a5_is_outlined(unit)) value=0;
  else return;
  *(volatile BYTE *)(unit+at)=value;
  unsigned *flags=(unsigned *)(unit+0x18);
  if (value) __atomic_fetch_and(flags,~(unsigned)A5_MAY_CULL,__ATOMIC_RELAXED);
  else __atomic_fetch_or(flags,(unsigned)A5_MAY_CULL,__ATOMIC_RELAXED);
  if (soldier) a5_outline_parts(unit,value,0); /* weapons and equipment */
}

static BYTE a5_outline_value(unsigned team,unsigned own,BYTE mode) {
  if (!playing_team(team) || !playing_team(own)) return 0;
  if (team!=own) return mode&(A5_VIEW_ENEMIES|A5_VIEW_BOTH) ? A5_OUTLINE_ENEMY : 0;
  return mode&A5_VIEW_BOTH ? A5_OUTLINE_OWN : 0;
}

/* The stock outline code asks the same question before drawing a soldier. */
static bool a5_soldier_gone(Addr soldier) {
  Addr state=soldier+0x210;
  return ((BYTE (*)(Addr))(*(const Addr *)(*(const Addr *)state+8)))(state)!=0;
}

static bool a5_units_open(A5Units *units,Addr type) {
  Addr world=*(const Addr *)(a5_view_host+0x37f4740);
  if (!world) return false;
  const Addr *head=a5_unit_list(type,world);
  *units=(A5Units){.world=world,.type=type,.at=head[0],.key=head[1]};
  return true;
}

static void a5_outline_pass(Addr player,Addr vehicle,BYTE mode) {
  unsigned own=player ? *(const unsigned *)(player+0x1c34) : 0;
  A5Outlined *next=a5_outlined==a5_outline_sets ? a5_outline_sets+1 : a5_outline_sets;
  A5Units units;
  next->count=0;
  if (a5_units_open(&units,a5_view_host+0x3e86240))
    for (Addr soldier;(soldier=a5_next_soldier(&units));) {
      Addr owner=*(const Addr *)(soldier+0x278);
      BYTE value=owner && owner!=player ? a5_outline_value(*(const unsigned *)(owner+0x1c34),own,mode) : 0;
      if (value && a5_soldier_gone(soldier)) value=0;
      a5_outline(next,soldier,0x324,value,true);
    }
  if (a5_units_open(&units,a5_view_host+0x3e20330))
    for (Addr unit;(unit=a5_next_vehicle(&units));)
      a5_outline(next,unit,0x50d,unit==vehicle ? 0 : a5_outline_value(*(const unsigned *)(unit+0x124),own,mode),false);
  __atomic_store_n(&a5_outlined,next,__ATOMIC_RELEASE);
}

static Addr a5_view_player(void) {
  Addr context=*(const Addr *)(a5_view_host+0x37f4758);
  Addr players=context ? *(const Addr *)(context+0x68) : 0;
  if (!players) return 0;
  BYTE entered=a5_client_guard(1);
  Addr player=a5_client_player(players,0);
  if (entered) a5_client_guard(0);
  return player;
}

static bool a5_is_mortar(Addr vehicle) {
  Addr data=*(const Addr *)(vehicle+0x30);
  const char *name=data ? *(const char *const *)(data+0x130) : NULL;
  return name && !strcmp(name,"vehicles.mortar");
}

/* The HUD calls this once per frame, before it starts the jobs that place the
   icons. They read the same unit lists and the mortar state set here. */
static Addr a5_view_frame(BYTE watching) {
  BYTE mode=__atomic_load_n(&a5_view_local,__ATOMIC_ACQUIRE);
  Addr player=mode ? a5_view_player() : 0;
  Addr vehicle=player && *(const BYTE *)(player+0x1dd1)&0x80 ? *(const Addr *)(player+0x1d38) : 0;
  __atomic_store_n(&a5_view_mortar,(BYTE)((mode&A5_VIEW_MORTAR) && vehicle && a5_is_mortar(vehicle)),__ATOMIC_RELEASE);
  if ((mode&(A5_VIEW_ENEMIES|A5_VIEW_BOTH)) || a5_outlined->count) a5_outline_pass(player,vehicle,mode);
  return a5_view_soldier_native(watching);
}

/* The stock shader colours a pixel of the unit while fewer than 13 of the 25
   pixels around it lie outside. A distant unit is only a few pixels wide and
   never qualifies, so it vanishes unless a scope enlarges it. Passing zero as
   the value makes the shader count the pixels inside an outline instead, which
   fills exactly what the first pass leaves out. The game's stencil test stays
   set between the two draws and still limits both to units of this colour. */
static void a5_outline_shade(Addr context,unsigned state,const A5OutlinePass *stock) {
  static const float colours[2][4]={{.1f,1,.15f,1},{1,.06f,.04f,1}};
  BYTE mode=__atomic_load_n(&a5_view_local,__ATOMIC_ACQUIRE);
  bool enemy=stock->value==A5_OUTLINE_ENEMY;
  if (!(enemy ? mode&(A5_VIEW_ENEMIES|A5_VIEW_BOTH) : stock->value==A5_OUTLINE_OWN && mode&A5_VIEW_BOTH)) {
    a5_shade_native(context,state,stock);
    return;
  }
  A5OutlinePass pass=*stock;
  memcpy(pass.colour,colours[enemy],sizeof pass.colour);
  a5_shade_native(context,state,&pass);
  pass.value=0;
  a5_shade_native(context,state,&pass);
}

/* A spotting change makes the game recompute one unit's outline, which would
   erase ours until the next frame. */
static BYTE a5_outline_keep(Addr spotting) {
  const Addr *unit=*(const Addr *const *)(spotting+8);
  return unit && *unit && a5_is_outlined(*unit);
}

/* 0 is hidden. 3 is the stock result for a minimap icon without a 3D marker. */
static unsigned a5_view_vehicle(Addr player,Addr first,Addr second) {
  unsigned mark=a5_vehicle_mark(player,first,second);
  return mark || !__atomic_load_n(&a5_view_mortar,__ATOMIC_ACQUIRE) ? mark : 3;
}

R2_DECL(a5_outline_native); R2_DECL(a5_view_unspotted); R2_DECL(a5_view_soldier);
static bool a5_view_start(Addr host,bool client) {
  GameplayHook hooks[]={
    {0x1528fc8,5,1,"\xe8\xa3\x32\x29\x00",R2_VENEER(p1_call),(Addr)a5_view_frame,{0x1528fcd},{0}},
    {0x15eb2e0,7,1,"\x48\x8b\xc4\x48\x89\x48\x08",R2_VENEER(a5_outline_native),(Addr)a5_outline_keep,{0x15eb2e7},{0}},
    {0x1517421,9,1,"\x83\x38\x04\x0f\x85\xb5\x01\x00\x00",R2_VENEER(a5_view_unspotted),(Addr)&a5_view_mortar,{0x151742a,0x15175df},{0}},
    {0x1529772,7,1,"\x48\x8b\x55\x47\x48\x8b\xce",R2_VENEER(a5_view_soldier),(Addr)&a5_view_mortar,{0x1529779},{0}},
    {0x1518ade,5,1,"\xe8\x0d\xa4\x00\x00",R2_VENEER(p1_call),(Addr)a5_view_vehicle,{0x1518ae3},{0}},
    {0x1169db3,5,1,"\xe8\x68\x9c\xea\xff",R2_VENEER(p1_call),(Addr)a5_outline_shade,{0x1169db8},{0}}
  };
  if (client) {
    /* Unit iterators, as set up by the stock fog of war code, then player lookup. */
    if (!spot_bytes(host+0x1892283,"\x48\x8b\x15\xb6\x24\xf6\x01\x48\x89\x54\x24\x40\x48\x8d\x0d\x9a\xe0\x58\x02\x48\x89\x4c\x24\x48\xe8\xf0\x22\x28\xff\x48\x8b\x08",32) ||
        !spot_bytes(host+0xb14590,"\x48\x63\x42\x28\x48\x83\xc0\x03\x48\xc1\xe0\x05\x48\x03\xc1\xc3",16) ||
        !spot_bytes(host+0x70e0d0,"\x40\x55\x53\x56\x57\x41\x56\x48\x8d\x6c\x24",11) ||
        !spot_bytes(host+0x13660a0,"\x40\x55\x53\x56\x57\x41\x56\x48\x8d\x6c\x24",11) ||
        !spot_bytes(host+0xb3eb30,"\x40\x53\x48\x83\xec\x20\x0f\xb6",8) ||
        !spot_bytes(host+0xb7ebf0,"\x4c\x8b\xdc\x57\x48\x81\xec\xd0\x00\x00\x00",11) ||
        !spot_bytes(host+0xb92e60,"\xf6\x81\xd1\x1d\x00\x00\x80\x74\x08\x48\x8b\x81\x38\x1d\x00\x00",16) ||
    /* Team, outline value and culling flag of soldiers and vehicles. */
        !spot_bytes(host+0x1876069,"\x49\x8b\x80\x78\x02\x00\x00",7) ||
        !spot_bytes(host+0x1876079,"\x8b\x80\x34\x1c\x00\x00",6) ||
        !spot_bytes(host+0x187611b,"\x41\xc6\x80\x24\x03\x00\x00\xf0\x41\x81\x60\x18\xff\xff\xf7\xff",16) ||
        !spot_bytes(host+0x1876237,"\x41\xc6\x80\x24\x03\x00\x00\x00\x41\x81\x48\x18\x00\x00\x08\x00",16) ||
        !spot_bytes(host+0x1876291,"\x41\x8b\x80\x24\x01\x00\x00",7) ||
        !spot_bytes(host+0x187631c,"\x41\xc6\x80\x0d\x05\x00\x00\xf0\x41\x81\x60\x18\xff\xff\xf7\xff",16) ||
        !spot_bytes(host+0xb8d440,"\x48\x89\x5c\x24\x08\x57\x48\x83\xec\x20\x48\x8b\x01\x8b\xfa",15) ||
        !spot_bytes(host+0x15e8aa6,"\x48\x8d\x8a\x10\x02\x00\x00\x48\x8b\x01\xff\x50\x08\x84\xc0\x0f",16) ||
        !spot_bytes(host+0x15eb354,"\x49\x8b\x4d\x08\x4c\x8b\x31",7) ||
    /* Minimap flag and the meaning of the vehicle result. */
        !spot_bytes(host+0x152976a,"\x41\xc6\x04\x24\x01\xc6\x03\x01",8) ||
        !spot_bytes(host+0x1522ef0,"\x48\x89\x5c\x24\x08\x57\x48\x83\xec\x20\x49\x8b\xd8",13) ||
        !spot_bytes(host+0x1518b19,"\x85\xff\x0f\x84\x8c\x00\x00\x00\x8d\x47\xff\x83\xf8\x01\x76\x0d",16) ||
        !spot_bytes(host+0x17bc270,"\x40\x53\x48\x83\xec\x20",6) ||
    /* Stencil state, arguments and entry of the outline pass. */
        !spot_bytes(host+0x1169c1c,"\xc7\x45\x10\x01\x00\xff\x00\x48\xc7\x45\x18\x07\x00\x00\x00\xc7\x45\x14\x02\x00\x00\x00",22) ||
        !spot_bytes(host+0x1169ce0,"\x40\x88\x7d\x11",4) ||
        !spot_bytes(host+0x1169ce8,"\x48\x8d\x55\x10\x49\x8b\xcc\xff\x90\xd8\x01\x00\x00",13) ||
        !spot_bytes(host+0x1169d9c,"\x0f\x29\x85\x50\x02\x00\x00\x4c\x8d\x85\x40\x02\x00\x00",14) ||
        !spot_bytes(host+0x1013a20,"\x48\x8b\xc4\x55\x56\x57\x41\x56\x41\x57\x48\x8d\x68\xa1",14) ||
        !spot_bytes(host+0x1013a45,"\x49\x8b\xf8\x8b\xda\x48\x8b\xf1\x4c\x8b\x71\x30",12) ||
        !spot_bytes(host+0x1013af6,"\x0f\xb6\x47\x20\x89\x45\x67",7) ||
        !spot_bytes(host+0x1013bb7,"\x4c\x8d\x47\x10",4)) return false;
    a5_view_host=host;
    a5_client_guard=(BYTE (*)(BYTE))(host+0xb3eb30);
    a5_client_player=(Addr (*)(Addr,int))(host+0xb7ebf0);
    a5_unit_list=(const Addr *(*)(Addr,Addr))(host+0xb14590);
    a5_next_vehicle=(Addr (*)(A5Units *))(host+0x70e0d0);
    a5_next_soldier=(Addr (*)(A5Units *))(host+0x13660a0);
    a5_outline_parts=(void (*)(Addr,unsigned,int))(host+0xb8d440);
    a5_vehicle_mark=(unsigned (*)(Addr,Addr,Addr))(host+0x1522ef0);
    a5_view_soldier_native=(Addr (*)(BYTE))(host+0x17bc270);
    a5_shade_native=(void (*)(Addr,unsigned,const A5OutlinePass *))(host+0x1013a20);
    Addr previous=repair_mod;
    bool installed=gameplay_install(host,1,hooks,ARRAYSIZE(hooks),"alpha5 view");
    repair_mod=previous;
    if (!installed) return false;
  }
  a5_view_ready=true;
  plog("alpha5 view stage=ready client=%u",client);
  return true;
}

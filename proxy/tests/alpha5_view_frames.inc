/* Outlines and the mortar minimap. The first two tests need no research input.
   The last one maps the 5161504 host as data and runs its own display code. */
enum { VIEW_UNITS=300 };
static BYTE view_players[4][0x1de0];
static BYTE view_soldiers[VIEW_UNITS][0x330],view_vehicles[6][0x510],view_data[2][0x138],view_frame[0x200];
static Addr view_soldier_list[VIEW_UNITS+1],view_vehicle_list[VIEW_UNITS+1],view_gone_table[2],view_type;
static unsigned view_passes,view_parts,view_guard;
static Addr view_local;
BYTE view_entry_ok;
extern void view_entry(void);
/* Stock entry after the displaced instructions: RAX is the entry RSP and the
   argument is in its home slot. Leave through the caller's return address. */
__asm__(".text\nview_entry:\n cmpq %rax,%rsp\n jne 1f\n cmpq 8(%rsp),%rcx\n jne 1f\n movb $1,view_entry_ok(%rip)\n"
        "1: jmp mock_no\n");

static BYTE view_gone_mock(Addr state) { return *(const BYTE *)(state+8); }
static BYTE view_guard_mock(BYTE on) { assert(on!=view_guard); view_guard=on; return 1; }
static Addr view_player_mock(Addr players,int index) { assert(players==77 && !index && view_guard); return view_local; }
static const Addr *view_list_mock(Addr type,Addr world) {
  static const Addr head[2]={1,2};
  assert(world==55);
  view_type=type;
  return head;
}
static Addr view_next(A5Units *units,const Addr *list,unsigned type) {
  assert(units->world==55 && units->type==a5_view_host+type && view_type==units->type && units->at==1 && units->key==2);
  view_passes+=!units->plain;
  return list[units->plain++];
}
static Addr view_next_soldier(A5Units *units) { return view_next(units,view_soldier_list,0x3e86240); }
static Addr view_next_vehicle(A5Units *units) { return view_next(units,view_vehicle_list,0x3e20330); }
static void view_parts_mock(Addr soldier,unsigned value,int slot) {
  assert(!slot && *(BYTE *)(soldier+0x324)==value);
  ++view_parts;
}
static unsigned view_mark_mock(Addr player,Addr first,Addr second) { assert(player==1 && first==2); return (unsigned)second; }
static Addr view_soldier_mock(BYTE watching) { return 900+watching; }

static void view_mocks(Addr host) {
  a5_view_host=host;
  AT(Addr,host,0x37f4740)=55;
  a5_client_guard=view_guard_mock;
  a5_client_player=view_player_mock;
  a5_unit_list=view_list_mock;
  a5_next_soldier=view_next_soldier;
  a5_next_vehicle=view_next_vehicle;
  a5_outline_parts=view_parts_mock;
  a5_vehicle_mark=view_mark_mock;
  a5_view_soldier_native=view_soldier_mock;
  a5_outline_sets[0].count=a5_outline_sets[1].count=0;
  view_gone_table[1]=(Addr)view_gone_mock;
}

/* Players: 0 local (team 1), 1 enemy, 2 squad mate, 3 without a team. */
static Addr view_soldier(unsigned i,int owner) {
  Addr soldier=(Addr)view_soldiers[i];
  memset(view_soldiers[i],0,sizeof *view_soldiers);
  AT(Addr,soldier,0x278)=owner<0 ? 0 : (Addr)view_players[owner];
  AT(Addr,soldier,0x210)=(Addr)view_gone_table;
  AT(unsigned,soldier,0x18)=A5_MAY_CULL|5;
  return soldier;
}
static void view_units(void) {
  memset(view_players,0,sizeof view_players);
  memset(view_vehicles,0,sizeof view_vehicles);
  for (unsigned i=0;i<4;i++) AT(unsigned,view_players[i],0x1c34)=i==1 ? 2 : i==3 ? 0 : 1;
  const int owners[]={0,1,2,3,-1,1};
  for (unsigned i=0;i<6;i++) view_soldier_list[i]=view_soldier(i,owners[i]);
  view_soldier_list[6]=0;
  view_soldiers[5][0x218]=1;          /* an enemy the stock code would not draw */
  view_soldiers[2][0x324]=0xf2;       /* the game's own distant squad outline */
  AT(unsigned,view_soldiers[2],0x18)=5;
  const unsigned teams[]={2,1,0,1,UINT32_MAX,2};
  for (unsigned i=0;i<6;i++) {
    AT(unsigned,view_vehicles[i],0x124)=teams[i];
    AT(unsigned,view_vehicles[i],0x18)=A5_MAY_CULL|5;
    AT(Addr,view_vehicles[i],0x30)=(Addr)view_data[i==3];
    view_vehicle_list[i]=(Addr)view_vehicles[i];
  }
  view_vehicle_list[6]=0;
  AT(const char *,view_data[0],0x130)="vehicles.MarkV";
  AT(const char *,view_data[1],0x130)="vehicles.mortar";
  view_local=(Addr)view_players[0];
}
static void view_seat(int vehicle) {
  view_players[0][0x1dd1]=vehicle<0 ? 5 : 0x85;
  AT(Addr,view_players[0],0x1d38)=vehicle<0 ? 0 : (Addr)view_vehicles[vehicle];
}
static void view_step(BYTE mode) {
  a5_view_local=mode;
  assert(a5_view_frame(mode&1)==900u+(mode&1) && !view_guard);
}
static void view_check(unsigned unit,bool soldier,BYTE value) {
  const BYTE *at=soldier ? view_soldiers[unit] : view_vehicles[unit];
  assert(at[soldier ? 0x324 : 0x50d]==value);
  assert(AT(unsigned,at,0x18)==(value ? 5u : (unsigned)A5_MAY_CULL|5));
}

static void view_outlines(void) {
  BYTE *host=calloc(1,0x3e90000);
  Addr context[16]={0};
  assert(host);
  view_mocks((Addr)host);
  view_units();
  view_seat(-1);

  /* Off: no lookup, no iteration. No client context: nothing to draw. */
  view_passes=view_parts=0;
  view_step(0);
  assert(!view_passes && !view_parts && !a5_view_mortar);
  view_step(A5_VIEW_BOTH);
  assert(view_passes==2 && !view_parts);
  context[0x68/8]=77;
  AT(Addr,host,0x37f4758)=(Addr)context;

  for (unsigned both=0;both<2;both++) {
    view_units();
    view_seat(1);
    a5_outline_sets[0].count=a5_outline_sets[1].count=0;
    view_step(both ? A5_VIEW_BOTH : A5_VIEW_ENEMIES);
    BYTE own=both ? 0xf0 : 0;
    view_check(0,true,0); view_check(1,true,0xf1); view_check(2,true,both ? 0xf0 : 0xf2);
    view_check(3,true,0); view_check(4,true,0); view_check(5,true,0);
    /* The occupied vehicle stays clear, as do neutral ones and bad teams. */
    view_check(0,false,0xf1); view_check(1,false,0); view_check(2,false,0);
    view_check(3,false,own); view_check(4,false,0); view_check(5,false,0xf1);
    assert(a5_is_outlined((Addr)view_soldiers[1]) && a5_is_outlined((Addr)view_soldiers[2])==both);
    Addr spotting[2]={0,(Addr)(view_soldier_list+1)},empty[2]={0};
    assert(a5_outline_keep((Addr)spotting) && !a5_outline_keep((Addr)empty));
    spotting[1]=(Addr)(view_soldier_list+4);
    assert(!a5_outline_keep((Addr)spotting));

    /* The crew leaves an enemy vehicle, an enemy dies and the game clears one. */
    AT(unsigned,view_vehicles[0],0x124)=0;
    view_soldiers[1][0x218]=1;
    view_vehicles[5][0x50d]=0;
    AT(unsigned,view_vehicles[5],0x18)|=A5_MAY_CULL;
    view_step(both ? A5_VIEW_BOTH : A5_VIEW_ENEMIES);
    view_check(0,false,0); view_check(1,true,0); view_check(5,false,0xf1);
    view_soldiers[1][0x218]=0;
    view_step(both ? A5_VIEW_BOTH : A5_VIEW_ENEMIES);
    view_check(1,true,0xf1);

    /* Changing sides swaps the colours without leaving any behind. */
    AT(unsigned,view_players[0],0x1c34)=2;
    view_step(both ? A5_VIEW_BOTH : A5_VIEW_ENEMIES);
    view_check(1,true,own); view_check(2,true,0xf1); view_check(5,false,own); view_check(3,false,0xf1);
    AT(unsigned,view_players[0],0x1c34)=1;

    /* Turning it off, or losing the player between maps, clears only ours. */
    view_step(both ? A5_VIEW_BOTH : A5_VIEW_ENEMIES);
    view_soldiers[4][0x324]=0xf0;
    AT(unsigned,view_soldiers[4],0x18)=5;
    if (both) view_step(0);
    else { view_local=0; view_step(A5_VIEW_ENEMIES); }
    for (unsigned i=0;i<6;i++) { view_check(i,false,0); view_check(i,true,i==4 ? 0xf0 : 0); }
    view_passes=0;
    view_step(0);
    assert(!view_passes && !a5_is_outlined((Addr)view_soldiers[1]));
  }

  /* More units than the list holds: what is drawn can always be cleared. */
  view_units();
  view_seat(-1);
  for (unsigned i=0;i<VIEW_UNITS;i++) view_soldier_list[i]=view_soldier(i,1);
  view_soldier_list[VIEW_UNITS]=0;
  for (unsigned pass=0;pass<3;pass++) {
    view_step(pass==2 ? 0 : A5_VIEW_ENEMIES);
    for (unsigned i=0;i<VIEW_UNITS;i++) view_check(i,true,pass<2 && i<A5_OUTLINES ? 0xf1 : 0);
  }
  /* Units past the limit last time are drawn once there is room. */
  view_step(A5_VIEW_ENEMIES);
  memmove(view_soldier_list,view_soldier_list+100,(VIEW_UNITS-99)*sizeof *view_soldier_list);
  view_step(A5_VIEW_ENEMIES);
  for (unsigned i=100;i<VIEW_UNITS;i++) view_check(i,true,0xf1);

  /* Mortar state: the seat, the vehicle and the setting must all agree. */
  view_units();
  a5_outline_sets[0].count=a5_outline_sets[1].count=0;
  for (int seat=-1;seat<6;seat++) for (BYTE mode=0;mode<8;mode++) {
    view_seat(seat);
    view_step(mode);
    assert(a5_view_mortar==(seat==3 && mode&A5_VIEW_MORTAR));
    for (unsigned mark=0;mark<5;mark++)
      assert(a5_view_vehicle(1,2,mark)==(!mark && a5_view_mortar ? 3 : mark));
  }
  view_players[0][0x1dd1]=5; /* a stale pointer after leaving the seat */
  AT(Addr,view_players[0],0x1d38)=(Addr)view_vehicles[3];
  view_step(A5_VIEW_MORTAR);
  assert(!a5_view_mortar);
  view_step(0);
  free(host);
  puts("v0.5 view: teams, colours, own seat, neutral, dead, stock outlines, side change, limit, disable and mortar passed");
}

/* A render context that records each pass drawn with it. */
typedef struct { float colour[4]; unsigned value; } ViewPass;
static ViewPass view_drawn[4];
static unsigned view_draws;
static Addr view_render_table[0x270/8],view_render[1],view_context[8];
static void view_shade_mock(Addr context,unsigned state,const A5OutlinePass *pass) {
  assert(context==(Addr)view_context && state==0xd3317007 && pass->stencil==4242 && view_draws<4);
  ViewPass *drawn=view_drawn+view_draws++;
  memcpy(drawn->colour,pass->colour,sizeof drawn->colour);
  drawn->value=pass->value;
}
/* Every combination of mode and value. Draw is the hook or its host call site. */
static void view_shades(void (*draw)(Addr,unsigned,const A5OutlinePass *),Addr stencil) {
  view_render[0]=(Addr)view_render_table;
  view_context[6]=(Addr)view_render;
  for (BYTE mode=0;mode<8;mode++) for (BYTE value=0xf0;value<0xf3;value++) {
    _Alignas(16) A5OutlinePass stock={.stencil=stencil,.colour={.25f,.5f,.75f,.7f},.value=value},before=stock;
    a5_view_local=mode;
    view_draws=0;
    draw((Addr)view_context,0xd3317007,&stock);
    bool ours=value==0xf1 ? (mode&3)!=0 : value==0xf0 && mode&2;
    assert(view_draws==(ours ? 2u : 1u) && !memcmp(&stock,&before,sizeof stock));
    for (unsigned i=0;i<view_draws;i++) {
      assert(view_drawn[i].value==(i ? 0u : value));
      const float *c=view_drawn[i].colour;
      if (ours) assert(c[3]==1 && c[value==0xf1 ? 0 : 1]==1 && c[value==0xf1 ? 1 : 0]<.2f && c[2]<.2f);
      else assert(!memcmp(c,stock.colour,sizeof stock.colour));
    }
  }
  a5_view_local=0;
}
static void view_shading(void) {
  a5_shade_native=view_shade_mock;
  view_shades(a5_outline_shade,4242);
  puts("v0.5 view: outline colours, distant units and stock squad outlines passed");
}

/* Host is zero for the copied veneers, or the mapped image with its hooks. */
static void view_icons(Addr host) {
  static BYTE view_config[0x80];
  for (BYTE mortar=0;mortar<2;mortar++) {
    a5_view_mortar=mortar;
    for (unsigned type=0;type<6;type++) {
      for (unsigned i=0;i<15;i++) frame_gpr[i]=100+i;
      for (unsigned i=0;i<16;i++) frame_xmm[i]=i+1;
      frame_gpr[AX]=(Addr)&type;
      if (host) { frame_entry=host+0x1517421; run_game_frame(); }
      else run(R2_VENEER(a5_view_unspotted),(Addr)&a5_view_mortar,(Addr)frame_yes,(Addr)frame_no,0);
      assert(frame_branch==(mortar || type==4) && frame_gpr[AX]==(Addr)&type);
      for (unsigned i=0;i<15;i++) assert(i==AX || i==CX || frame_gpr[i]==100+i);
      for (unsigned i=0;i<16;i++) assert(frame_xmm[i]==i+1);
    }
    for (BYTE marked=0;marked<2;marked++) {
      BYTE flag=marked;
      for (unsigned i=0;i<15;i++) frame_gpr[i]=100+i;
      frame_gpr[BP]=(Addr)(view_frame+0x80);
      AT(Addr,view_frame,0x80+0x47)=4242;
      frame_gpr[R12]=(Addr)&flag;
      frame_gpr[R15]=(Addr)view_config;
      if (host) { frame_entry=host+0x1529772; run_game_frame(); }
      else run(R2_VENEER(a5_view_soldier),(Addr)&a5_view_mortar,(Addr)frame_yes,0,0);
      assert(frame_branch && flag==(marked || mortar) && frame_gpr[CX]==100+SI && frame_gpr[DX]==4242);
      for (unsigned i=0;i<15;i++) assert(i==CX || i==DX || i==BP || i==R12 || i==R15 || frame_gpr[i]==100+i);
    }
  }
  a5_view_mortar=0;
}

static void view_frames(void) {
  view_icons(0);
  /* A plain function entry. Kept outlines return straight to the caller. */
  Addr unit=(Addr)view_soldiers[0],other=(Addr)view_soldiers[1];
  Addr units[2][2]={{0,(Addr)&unit},{0,(Addr)&other}};
  a5_outlined->count=1;
  a5_outlined->unit[0]=unit;
  for (unsigned i=0;i<2;i++) {
    for (unsigned r=0;r<15;r++) frame_gpr[r]=100+r;
    for (unsigned r=0;r<16;r++) frame_xmm[r]=r+1;
    frame_gpr[CX]=(Addr)units[i];
    view_entry_ok=0;
    run_at(R2_VENEER(a5_outline_native),(Addr)a5_outline_keep,(Addr)view_entry,0,0,0);
    assert(frame_branch==!i && view_entry_ok==i && frame_gpr[CX]==(Addr)units[i]);
    for (unsigned r=DX;r<15;r++) assert(r==R9 || frame_gpr[r]==100+r); /* R9 belongs to the harness */
    for (unsigned r=0;r<16;r++) assert(frame_xmm[r]==r+1);
  }
  a5_outlined->count=0;
  puts("v0.5 view: unspotted soldier, minimap flag, stock outline entry and displaced code passed");
}

/* Settings, the mapping shared with the host's client and its key thread. */
static void view_settings(void) {
  /* Two views, as in the two processes. The client thread unmaps its own. */
  HANDLE mapping=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,4096,NULL);
  T5Panel *shared=MapViewOfFile(mapping,FILE_MAP_WRITE,0,0,4096),*client=MapViewOfFile(mapping,FILE_MAP_WRITE,0,0,4096);
  T5Panel *old_panel=t5_panel;
  assert(mapping && shared && client && shared!=client);
  bool server=alpha_server,rules=a5_rules_ready,ammo=a5_ammo_ready;
  WCHAR folder[MAX_PATH],file[MAX_PATH];
  assert(GetTempPathW(MAX_PATH,folder) && GetTempFileNameW(folder,L"vie",0,file));
  const struct { const WCHAR *outline,*mortar; BYTE mode; } values[]={{L"enemies",L"0",1},{L"Both",L"1",6},{L"off",L"1",4},
    {L"everyone",L"2",0},{L"enemies",L"1",5},{NULL,NULL,0}};
  a5_rules_ready=true;
  a5_ammo_ready=false;
  for (unsigned ready=0;ready<2;ready++) for (unsigned i=0;i<ARRAYSIZE(values);i++) {
    a5_view_ready=ready;
    assert(WritePrivateProfileStringW(L"OfflineAI",L"UnitOutline",values[i].outline,file));
    assert(WritePrivateProfileStringW(L"OfflineAI",L"MortarMinimap",values[i].mortar,file));
    a5_read_rules(file);
    assert(a5_view_mode==(ready ? values[i].mode : 0));
  }
  assert(DeleteFileW(file));

  t5_panel=shared;
  alpha_server=false;
  a5_view_mode=5;
  a5_view_refresh(5000);
  assert(a5_view_local==5 && !shared->host_view);
  a5_view_mode=0;
  a5_view_refresh(5001);
  assert(!a5_view_local);
  alpha_server=true;
  a5_view_mode=6;
  a5_view_refresh(5002);
  assert(!a5_view_local && shared->host_view==6); /* the server itself draws nothing */

  /* The client follows the live server, then stops when it goes silent. */
  shared->signature=0x354b534d;
  HANDLE thread=CreateThread(NULL,0,a5_local_keys,client,0,NULL);
  assert(thread);
  const struct { DWORD age,mode; BYTE want; } live[]={{0,6,6},{0,0xfd,5},{60000,5,0},{0,1,1}};
  for (unsigned i=0;i<ARRAYSIZE(live);i++) {
    shared->host_view=live[i].mode;
    for (unsigned wait=0;wait<400 && __atomic_load_n(&a5_view_local,__ATOMIC_ACQUIRE)!=live[i].want;wait++) {
      shared->tick=GetTickCount()-live[i].age;
      Sleep(5);
    }
    assert(a5_view_local==live[i].want);
  }
  shared->signature=0;
  assert(WaitForSingleObject(thread,5000)==WAIT_OBJECT_0 && CloseHandle(thread) && !a5_view_local);
  a5_view_mode=0;
  a5_view_refresh(5003);
  assert(!shared->host_view);
  assert(UnmapViewOfFile(shared) && CloseHandle(mapping));
  a5_view_ready=false;
  a5_ammo_ready=ammo;
  a5_rules_ready=rules;
  t5_panel=old_panel;
  alpha_server=server;
  puts("v0.5 view: settings, failed hooks, solo, server, live client and silent server passed");
}

static void view_write(BYTE *at,const void *data,size_t size) {
  DWORD old;
  assert(VirtualProtect(at,size,PAGE_EXECUTE_WRITECOPY,&old));
  memcpy(at,data,size);
  assert(VirtualProtect(at,size,old,&old) && FlushInstructionCache(GetCurrentProcess(),at,size));
}
static void view_jump(BYTE *at,Addr target) {
  BYTE code[14]={0xff,0x25};
  memcpy(code+6,&target,8);
  view_write(at,code,sizeof code);
}

static BYTE view_settings_block[0x100],view_part[2][0x130],view_component[0x6b8];
static Addr view_component_mock(Addr soldier,Addr type) {
  assert(soldier==(Addr)view_soldiers[1] && type==a5_view_host+0x3e27160);
  return (Addr)view_component;
}

/* The stock pass hands its arguments to the shader by parameter handle. */
enum { VIEW_DIM=71, VIEW_TINT, VIEW_STENCIL };
static Addr view_site,view_texture[1],view_texture_table[16];
static ViewPass view_sent;
static Addr view_slot_mock(void) { return 0; }
static unsigned view_width_mock(Addr texture) { assert(texture==(Addr)view_texture); return 2560; }
static void view_constant_mock(Addr render,unsigned handle,const float *value) {
  assert(render==(Addr)view_render);
  if (handle==VIEW_TINT) memcpy(view_sent.colour,value,sizeof view_sent.colour);
  if (handle==VIEW_DIM) memcpy(&view_sent.value,value+2,sizeof view_sent.value);
}
static void view_texture_mock(Addr render,unsigned handle,Addr texture) {
  assert(render==(Addr)view_render && handle==VIEW_STENCIL && texture==(Addr)view_texture);
}
static void view_quad_mock(Addr context) { /* the full-screen triangle */
  assert(context==(Addr)view_context && view_draws<4);
  view_drawn[view_draws++]=view_sent;
}
static void view_shade_site(Addr context,unsigned state,const A5OutlinePass *stock) {
  memset(frame_gpr,0,sizeof frame_gpr);
  frame_gpr[CX]=context;
  frame_gpr[DX]=state;
  frame_gpr[R8]=(Addr)stock;
  frame_entry=view_site;
  run_game_frame();
  assert(frame_branch);
}

/* Pass the 5161504 host executable. Never run its entry point. */
static void view_engine(const char *exe) {
  BYTE *host=map_engine(exe);
  Addr marker=repair_mod;
  const unsigned sites[]={0x1528fc8,0x15eb2e0,0x1517421,0x1529772,0x1518ade,0x1169db3};
  assert(a5_view_start((Addr)host,false) && host[sites[0]]==0xe8); /* a server draws nothing */
  /* One changed byte in any dependency must leave every site alone. */
  BYTE odd=host[0xb92e60]^1;
  view_write(host+0xb92e60,&odd,1);
  a5_view_ready=false;
  assert(!a5_view_start((Addr)host,true) && !a5_view_ready);
  for (unsigned i=0;i<ARRAYSIZE(sites);i++) assert(host[sites[i]]!=0xe9);
  odd^=1;
  view_write(host+0xb92e60,&odd,1);
  assert(a5_view_start((Addr)host,true) && a5_view_ready && repair_mod==marker);
  for (unsigned i=0;i<ARRAYSIZE(sites);i++) assert(host[sites[i]]==0xe9);

  /* The stock per-frame HUD call still receives its argument and result. */
  void (*parts)(Addr,unsigned,int)=a5_outline_parts;
  unsigned (*mark)(Addr,Addr,Addr)=a5_vehicle_mark;
  const Addr *(*list)(Addr,Addr)=a5_unit_list;
  Addr world[6]={0};
  world[5]=3;
  assert(list(1000,(Addr)world)==(const Addr *)(Addr)(1000+6*32));
  DWORD old;
  assert(VirtualProtect(host+0x37f4000,0x1000,PAGE_WRITECOPY,&old));
  view_mocks((Addr)host);
  a5_outline_parts=parts;
  a5_vehicle_mark=mark;
  Addr context[16]={0};
  context[0x68/8]=77;
  AT(Addr,host,0x37f4758)=(Addr)context;
  view_units();
  view_seat(3);
  view_soldier_list[0]=(Addr)view_soldiers[1];
  view_soldier_list[1]=0;
  static Addr table[0x120/8],weak[2],entries[4];
  table[0x118/8]=(Addr)view_component_mock;
  AT(Addr,view_soldiers[1],0)=(Addr)table;
  for (unsigned i=0;i<2;i++) {
    weak[i]=(Addr)view_part[i]+8;
    entries[i*2]=(Addr)(weak+i);
    AT(unsigned,view_part[i],0x18)=A5_MAY_CULL|3;
  }
  AT(Addr,view_component,0x6a8)=(Addr)entries;
  AT(Addr,view_component,0x6b0)=(Addr)(entries+4);
  view_jump(host+0x1528fcd,(Addr)frame_yes);
  for (unsigned on=1;on<2;on--) {
    a5_view_local=on ? A5_VIEW_ENEMIES|A5_VIEW_MORTAR : 0;
    frame_gpr[CX]=1;
    frame_entry=(Addr)host+sites[0];
    run_game_frame();
    assert(frame_branch && frame_gpr[AX]==901 && a5_view_mortar==on);
    view_check(1,true,on ? 0xf1 : 0);
    /* The stock helper marks the soldier's equipment with the same value. */
    for (unsigned i=0;i<2;i++)
      assert(view_part[i][0x129]==(on ? 0xf1 : 0) && AT(unsigned,view_part[i],0x18)==(on ? 3u : (unsigned)A5_MAY_CULL|3));
    if (on) {
      Addr spotting[2]={0,(Addr)view_soldier_list},other[2]={0,(Addr)(view_soldier_list+1)};
      const BYTE leave=0xc3;
      view_write(host+0x15eb2e7,&leave,1);
      ((void (*)(Addr))(host+0x15eb2e0))((Addr)spotting); /* would fault if it ran without a client */
      ((void (*)(Addr))(host+0x15eb2e0))((Addr)other);
    }
  }

  /* Soldier icons, including the stock EnableMinimapSpotting check. */
  Addr settings=(Addr)view_settings_block;
  assert(VirtualProtect(host+0x3a02000,0x1000,PAGE_WRITECOPY,&old));
  AT(Addr,host,0x3a02b00)=settings;
  view_settings_block[0xdb]=view_settings_block[0xdc]=1;
  view_jump(host+0x151742a,(Addr)frame_yes);
  view_jump(host+0x15175df,(Addr)frame_no);
  view_jump(host+0x1529779,(Addr)frame_yes);
  view_icons((Addr)host);
  view_jump(host+0x1529805,(Addr)frame_yes);
  for (BYTE spotting=0;spotting<2;spotting++) {
    BYTE flag=1,marker3d=0;
    view_settings_block[0xdb]=spotting;
    memset(frame_gpr,0,sizeof frame_gpr);
    frame_gpr[BP]=(Addr)(view_frame+0x80);
    frame_gpr[R12]=(Addr)&flag;
    frame_gpr[BX]=(Addr)&marker3d;
    frame_gpr[R15]=(Addr)view_frame;
    frame_entry=(Addr)host+0x1529790;
    run_game_frame();
    assert(flag==spotting && !marker3d);
  }

  /* Vehicle icons: the real lookup finds no mark, then the stock code turns
     the result into a minimap icon without a 3D marker. */
  static BYTE icon[0x100];
  view_settings_block[0xdb]=1;
  view_jump(host+0x1518ae3,(Addr)frame_yes);
  for (BYTE mortar=0;mortar<2;mortar++) {
    a5_view_mortar=mortar;
    memset(frame_gpr,0,sizeof frame_gpr);
    frame_gpr[CX]=(Addr)view_players[0];
    frame_entry=(Addr)host+sites[4];
    run_game_frame();
    assert(frame_gpr[AX]==(mortar ? 3 : 0));
  }
  view_jump(host+0x1518bc8,(Addr)frame_yes);
  for (unsigned result=0;result<4;result+=3) {
    memset(frame_gpr,0,sizeof frame_gpr);
    frame_gpr[DI]=result;
    frame_gpr[BX]=0x5000;
    frame_gpr[R14]=(Addr)icon;
    frame_entry=(Addr)host+0x1518b19;
    run_game_frame();
    assert((BYTE)frame_gpr[BX]==(result ? 1 : 0) && !(BYTE)frame_gpr[DI] && AT(Addr,icon,0x18)==0x5210);
  }
  a5_view_mortar=0;

  /* The real outline pass, from its call site to the shader's arguments. */
  const unsigned handles[3]={VIEW_DIM,VIEW_TINT,VIEW_STENCIL};
  assert(VirtualProtect(host+0x39e5000,0x1000,PAGE_WRITECOPY,&old));
  memcpy(host+0x39e570c,handles,sizeof handles);
  for (unsigned i=0;i<ARRAYSIZE(view_render_table);i++) view_render_table[i]=(Addr)view_slot_mock;
  view_render_table[0x268/8]=(Addr)view_constant_mock;
  view_render_table[0x248/8]=(Addr)view_texture_mock;
  view_render_table[0x1d8/8]=0; /* the second draw relies on an untouched stencil test */
  view_texture[0]=(Addr)view_texture_table;
  view_texture_table[0x68/8]=view_texture_table[0x70/8]=(Addr)view_width_mock;
  view_jump(host+0x1015e70,(Addr)view_quad_mock);
  view_jump(host+0x1169db8,(Addr)frame_yes);
  view_site=(Addr)host+0x1169db3;
  view_shades(view_shade_site,(Addr)view_texture);
  puts("5161504 view: 6 installed sites, changed dependency, equipment, stock entry, icons and outline pass passed");
}

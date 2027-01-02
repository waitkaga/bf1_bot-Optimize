/* 5161504 offline host. MSK v0.5 code stays read-only. Only a solo or
   dedicated simulation owns the bot, seat and soldier callbacks. */
#include "alpha5_loadout.inc"
R2_DECL(a5_host_tick); R2_DECL(a5_host_hit); R2_DECL(a5_host_hp);
R2_DECL(a5_host_name); R2_DECL(a5_host_driver);
static _Thread_local float a5_before;
static Addr (*a5_copy)(Addr,const BYTE *);
static void (*a5_input)(Addr,Addr);
_Static_assert(sizeof(CrewSnapshot)==0x140,"Alpha 5 vehicle list stride");

static bool a5_team_ready,a5_seats_ready,a5_rules_ready;
static void a5_read_rules(const WCHAR *file) {
  const WCHAR *s=L"OfflineAI";
  if (!a5_rules_ready) return;
  sight_smoke=a5_smoke_ready && GetPrivateProfileIntW(s,L"smoke_sight",0,file)==1;
  sight_reaction_ms=(t5_features&T5_SIGHT) ? profile_uint_setting(file,s,L"shotgun_reaction_ms",0,800) : 0;
  if (sight_smoke) t5_features|=T5_SMOKE;
  else t5_features&=~T5_SMOKE;
  unsigned mask=t5_priority&~(T5_TEAMS|T5_SEATS);
  if (a5_team_ready && GetPrivateProfileIntW(s,L"TeamPriority",1,file)==1) mask|=T5_TEAMS;
  if (a5_seats_ready && GetPrivateProfileIntW(s,L"SeatPriority",1,file)==1) mask|=T5_SEATS;
  t5_priority=mask;
  t5_driver_delay=profile_uint_setting(file,s,L"DriverDelay",1500,5000);
  t5_global_driver=a5_seats_ready && t5_drive && GetPrivateProfileIntW(s,L"GlobalDriver",0,file)==1;
  t5_fixed_yield=a5_seats_ready && GetPrivateProfileIntW(s,L"FixedYield",0,file)==1;
  if (!(mask&T5_SEATS)) {
    t5_swap=(SeatRequest){0};
    t5_driver.due=0;
    if (alpha_server) for (unsigned i=0;i<ARRAYSIZE(t5_remote);i++) t5_remote[i].due=0;
  }
  WCHAR ammo[16];
  GetPrivateProfileStringW(s,L"HostAmmo",L"off",ammo,ARRAYSIZE(ammo),file);
  a5_ammo_mode=!a5_ammo_ready ? 0 : !_wcsicmp(ammo,L"reserve") ? A5_AMMO_MAGS :
    !_wcsicmp(ammo,L"magazine") ? A5_AMMO_FULL : 0;
  WCHAR outline[16];
  GetPrivateProfileStringW(s,L"UnitOutline",L"off",outline,ARRAYSIZE(outline),file);
  a5_view_mode=!a5_view_ready ? 0 :
    (BYTE)((!_wcsicmp(outline,L"enemies") ? A5_VIEW_ENEMIES : !_wcsicmp(outline,L"both") ? A5_VIEW_BOTH : 0)|
           (GetPrivateProfileIntW(s,L"MortarMinimap",0,file)==1 ? A5_VIEW_MORTAR : 0));
  a5_summon_on=a5_summon_ready && GetPrivateProfileIntW(s,L"SummonBehemoth",0,file)==1;
  t5_events=GetPrivateProfileIntW(s,L"observe_combat",0,file)==1;
  t5_reporting=GetPrivateProfileIntW(s,L"SampleMovement",0,file)==1;
  t5_extra_ms=profile_uint_setting(file,s,L"bot_extra_seconds",0,86400)*1000;
  if (t5_features&T5_CLAIM) {
    t5_grace=profile_uint_setting(file,s,L"vehicle_spawn_grace_ms",0,30000);
    bool active=t5_grace!=0;
    fixed_frequency=100;
    for (unsigned i=1;i<CLAIM_KINDS;i++) {
      claim_percent[i]=profile_uint_setting(file,s,claim_types[i].key,100,100);
      if (claim_percent[i]!=100) active=true;
    }
    claim_active=active;
  }
  plog("alpha5 rules team=%u seats=%u drive=%u fixed=%u delay=%u grace=%u respawn=%u smoke=%u reaction=%u",
       !!(mask&T5_TEAMS),!!(mask&T5_SEATS),t5_global_driver,t5_fixed_yield,t5_driver_delay,t5_grace,
       t5_extra_ms/1000,sight_smoke,sight_reaction_ms);
}

/* One timestamp and one settings read. Consuming the timestamp in a
   combat-only poll would prevent the loadout reader seeing the same edit. */
static void a5_settings(ULONGLONG now) {
  AcquireSRWLockExclusive(&elite_lock);
  t5_refresh(now);
  ReleaseSRWLockExclusive(&elite_lock);
}

static BYTE a5_manual(Addr player) {
  return (t5_priority&T5_TEAMS) && t5_active() && t5_is_human(player,0) &&
         playing_team(spot_int(player+0x1c34));
}

/* The first caller is MSK's menu. The others are the host's three mode
   handlers. Exclude automatic assignment and the transfer we issue here. */
static BYTE a5_menu(Addr service,Addr player,unsigned team,Addr caller) {
  if (caller!=repair_mod+0xd72e1 && caller!=t5_host+0x14f9b32 &&
      caller!=t5_host+0x14f9d3f && caller!=t5_host+0x14f9fb1) return 2;
  if (service!=t5_host+0x3a06cf0 || !a5_manual(player) ||
      team!=3-spot_int(player+0x1c34)) return 2;
  return t5_team(service,player,team,1,1);
}

R2_DECL(a5_team_a); R2_DECL(a5_team_b); R2_DECL(a5_team_c); R2_DECL(a5_team_request);
static bool a5_team_start(Addr mod,Addr host) {
  GameplayHook hooks[]={
    {0x14f99ea,8,1,"\x45\x0f\xb6\xf9\x41\x0f\xb6\xf8",R2_VENEER(a5_team_a),(Addr)a5_manual,{0x14f99f2},{0}},
    {0x14f9bb9,12,1,"\x41\x0f\xb6\xf9\x48\x8b\x48\x28\x41\x0f\xb6\xd8",R2_VENEER(a5_team_b),(Addr)a5_manual,{0x14f9bc5},{0}},
    {0x14f9f11,8,1,"\x45\x0f\xb6\xe1\x45\x0f\xb6\xf0",R2_VENEER(a5_team_c),(Addr)a5_manual,{0x14f9f19},{0}},
    {0x158073f,9,1,"\x48\xc7\x44\x24\x28\xfe\xff\xff\xff",R2_VENEER(a5_team_request),(Addr)a5_menu,{0x1580748},{0}}
  };
  return spot_bytes(mod+0xd72cf,"\x49\x8d\x8f\xf0\x6c\xa0\x03\x41\xb1\x01\x44\x8b\xc7\x49\x8b\xd4\xff\xd0",18) &&
    spot_bytes(host+0x14f9b28,"\xc6\x44\x24\x20\x01\xe8\xfe\x6b\x08\x00",10) &&
    spot_bytes(host+0x14f9d35,"\xc6\x44\x24\x20\x01\xe8\xf1\x69\x08\x00",10) &&
    spot_bytes(host+0x14f9fa7,"\xc6\x44\x24\x20\x01\xe8\x7f\x67\x08\x00",10) &&
    spot_bytes(host+0x1580730,"\x40\x55\x56\x57\x41\x56\x41\x57\x48\x81\xec\x80\x01\x00\x00",15) &&
    spot_bytes(host+0x158080a,"\x44\x38\xbc\x24\xd0\x01\x00\x00\x74\x1a\x8b\xd6",12) &&
    spot_bytes(host+0x15808ae,"\x48\x8b\xcb\xff\x90\xc0\x02\x00\x00\x8b\xd6\x48\x8b\xcf\xe8\x3f\x59\x7d\xff",19) &&
    gameplay_install(host,1,hooks,ARRAYSIZE(hooks),"alpha5 team");
}

static void a5_name(Addr manager,Addr player,char *text,Addr caller) {
  (void)manager;
  (void)player;
  if (caller!=repair_mod+0xe9e95 || !(t5_priority&T5_NAMES)) return;
  unsigned bot=t5_bot_index(spot_ptr((Addr)text-8));
  if (bot<254) t5_name(text,24,NULL,bot+1);
}

static BYTE a5_driver(Addr player,Addr vehicle,unsigned seat,Addr caller) {
  if (seat || (!claim_active && t5_drive) || !t5_active()) return 1;
  switch (caller-repair_mod) {
    case 0xe440d: case 0x1877b5: case 0x1889f5: case 0x19abdf: case 0x19c1e4: break;
    default: return 1;
  }
  unsigned team=spot_int(player+0x1c34);
  if (!playing_team(team) || t5_owned(player)<0) return 1;
  enum ClaimKind kind=t5_model(vehicle);
  if (!t5_drive && t5_ground(kind)) return 0;
  if (!claim_active) return 1;
  Addr seats=spot_ptr(vehicle+0x1c0);
  /* Existing passengers use DriverDelay. A seat exchange must not restart
     the deployment grace period after the human has already boarded. */
  bool reserve=kind<CLAIM_MG && spot_ptr(player+0x1d38)!=vehicle;
  return !seats || t5_allowed(kind,team,vehicle,seats,reserve);
}

/* Solo has one human. On a dedicated server the host is the bound controller,
   or the only human while the client joined from this PC is running. A friend
   on a server whose host is not playing must not inherit the setting. */
static void a5_ammo_refresh(ULONGLONG now) {
  Addr player=0;
  if (a5_ammo_mode && !alpha_server) player=t5_human;
  else if (a5_ammo_mode && t5_active()) {
    bool joined=t5_panel && a5_recent((DWORD)now,(DWORD)t5_panel->host_client);
    for (unsigned i=0;i<t5_guests.count && !player;i++) {
      const T5Guest *g=t5_guests.players+i;
      if (t5_remote[g->slot].controls || (t5_guests.count==1 && joined)) player=g->player;
    }
  }
  Addr id=player ? spot_ptr(player+0x38) : 0;
  BYTE bits=id ? a5_ammo_mode : 0;
  static unsigned logged;
  unsigned state=a5_ammo_mode|(bits ? 1u : 0u);
  if (state!=logged) {
    logged=state;
    plog("alpha5 host_ammo stage=%s mode=%s",bits ? "active" : a5_ammo_mode ? "waiting" : "off",
         a5_ammo_mode==A5_AMMO_FULL ? "magazine" : a5_ammo_mode ? "reserve" : "off");
  }
  a5_ammo_publish(player,id,bits);
  if (!alpha_server) __atomic_store_n(&a5_ammo_client,bits,__ATOMIC_RELEASE);
  else if (t5_panel) __atomic_store_n(&t5_panel->host_ammo,bits,__ATOMIC_RELEASE);
}

/* Outlines and the mortar minimap only change what one computer displays. Solo
   draws them itself. A dedicated server passes the setting to the client
   joined from the same PC, so no player has to be identified. */
static void a5_view_refresh(ULONGLONG now) {
  BYTE mode=a5_view_mode;
  bool shown=mode && (!alpha_server || (t5_panel && t5_panel->view_ready &&
    a5_recent((DWORD)now,(DWORD)t5_panel->host_client)));
  static unsigned logged;
  unsigned state=mode|(shown ? 8u : 0u);
  if (state!=logged) {
    logged=state;
    plog("alpha5 view stage=%s outline=%s mortar=%u",shown ? "active" : mode ? "waiting" : "off",
         mode&A5_VIEW_BOTH ? "both" : mode&A5_VIEW_ENEMIES ? "enemies" : "off",(mode&A5_VIEW_MORTAR)!=0);
  }
  if (!alpha_server) __atomic_store_n(&a5_view_local,mode,__ATOMIC_RELEASE);
  else if (t5_panel) __atomic_store_n(&t5_panel->host_view,mode,__ATOMIC_RELEASE);
}

static void a5_tick(Addr manager) {
  Addr context=spot_ptr(t5_host+0x39c62e0);
  if (!context || manager!=spot_ptr(context+0x68) || spot_ptr(repair_mod+0x4efab8)!=t5_host) return;
  ULONGLONG now=GetTickCount64();
  if (a5_player_enabled) a5_player_world(context,now);
  a5_settings(now);
  __atomic_add_fetch(&t5_list_epoch,1,__ATOMIC_RELAXED);
  Addr slots=spot_ptr(manager+0x2c0);
  unsigned count=spot_int(manager+0x10);
  if (!slots || !count || count>255) {
    if (alpha_server && t5_active()) t5_server_reset();
    t5_human=0;
    a5_ammo_refresh(now);
    a5_view_refresh(now);
    return;
  }
  t5_measure_gap(spot_enter(),GetCurrentThreadId());
  t5_handle_roster(manager,slots,count);
  a5_ammo_refresh(now);
  a5_view_refresh(now);
}

/* Called only at the soldier-specific game copy, after the game has
   resolved both identities. Never change the caller's shared hit record. */
static Addr a5_hit(Addr dest,const BYTE *hit,Addr attacker,Addr body) {
  _Alignas(16) BYTE local[0xd0];
  Addr health=dest-0x7d40;
  t5_pending_hit.frame=NULL;
  if (spot_ptr(health)!=t5_host+0x2cc65b0 || spot_ptr(body)!=t5_host+0x2c6c608 ||
      spot_ptr(spot_ptr(health+8))!=body) return a5_copy(dest,hit);
  const BYTE *use=t5_damage(hit,local,attacker,body);
  if (t5_pending_hit.frame==local) {
    memcpy(&a5_before,(void *)(health+0x20),sizeof a5_before);
    t5_pending_hit.frame=(const BYTE *)health;
  }
  return a5_copy(dest,use);
}
static void a5_hp(Addr health) {
  if (t5_pending_hit.frame!=(const BYTE *)health) return;
  float after;
  memcpy(&after,(void *)(health+0x20),sizeof after);
  t5_damage_result((const BYTE *)health,a5_before,after);
}

/* Vehicles and horses have their own health components. Only the driver seat
   counts, so a tank whose human moved to a gun is a bot's tank again. */
static bool a5_human_drives(Addr vehicle) {
  if (!vehicle) return false;
  if (!alpha_server) {
    Addr player=t5_human,id=spot_ptr(repair_mod+0x7c196d8);
    return id && spot_ptr(player+0x38)==id && spot_ptr(player+0x1d38)==vehicle && !spot_int(player+0x1d30);
  }
  bool found=false;
  AcquireSRWLockShared(&t5_guest_lock);
  for (unsigned i=0;i<t5_guests.count && !found;i++) {
    const T5Guest *g=t5_guests.players+i;
    found=spot_ptr(g->player+0x1d38)==vehicle && !spot_int(g->player+0x1d30) && t5_guest_live(g,t5_guests.slots);
  }
  ReleaseSRWLockShared(&t5_guest_lock);
  return found;
}
static float a5_vehicle_scale(Addr health,Addr hit) {
  unsigned percent=__atomic_load_n(&t5_vehicle_percent,__ATOMIC_RELAXED);
  float amount;
  if (percent==100 || !t5_active() || !spot_read(hit+0x88,&amount,sizeof amount) ||
      !isfinite(amount) || amount<=0 || /* repairs are negative */
      !a5_human_drives(spot_ptr(spot_ptr(health+8)))) return 1;
  if (alpha_server) {
    /* Same rule as for soldiers: scale only what certainly came from a bot. */
    Addr giver=spot_ptr(spot_ptr(spot_ptr(hit+0xb0)+8));
    if (t5_owned(giver ? giver-8 : 0)<0) return 1;
  }
  return percent/100.0f;
}
static float a5_vehicle_hit(Addr health,Addr hit) {
  float scale=a5_vehicle_scale(health,hit),pair[2];
  if (scale!=1 && spot_read(hit+0x88,pair,sizeof *pair)) {
    LONG64 value;
    pair[1]=pair[0]*scale;
    memcpy(&value,pair,sizeof value);
    InterlockedExchange64(&a5_vehicle_last,value);
    InterlockedIncrement(&a5_vehicle_hits);
  }
  return scale;
}
R2_DECL(a5_vehicle_hull); R2_DECL(a5_vehicle_parts); R2_DECL(a5_vehicle_horse);
static bool a5_vehicle_start(Addr host) {
  /* The hull routine also feeds part-only hits. An explosion reads the amount
     a second time for the nearest part before it enters the hull routine. */
  GameplayHook hooks[]={
    {0xd37522,9,1,"\xf3\x41\x0f\x10\xb5\x88\x00\x00\x00",R2_VENEER(a5_vehicle_hull),(Addr)a5_vehicle_hit,{0xd3752b},{0}},
    {0x15f45e5,9,1,"\xf3\x41\x0f\x59\xb5\x88\x00\x00\x00",R2_VENEER(a5_vehicle_parts),(Addr)a5_vehicle_scale,{0x15f45ee},{0}},
    {0x15f4c10,8,1,"\xf3\x0f\x10\x8f\x88\x00\x00\x00",R2_VENEER(a5_vehicle_horse),(Addr)a5_vehicle_hit,{0x15f4c18},{0}}
  };
  Addr previous=repair_mod;
  bool ok=spot_bytes(host+0xd3749e,"\x4d\x8b\xe8",3) && spot_bytes(host+0xd374ac,"\x4c\x8b\xf1",3) &&
    spot_bytes(host+0xd374d6,"\x48\x8b\x41\x08\x4c\x8b\x38",7) &&
    spot_bytes(host+0x15f454f,"\x4d\x8b\xe8\x48\x8b\xda\x48\x8b\xf1",9) &&
    spot_bytes(host+0x15f4ac5,"\x4d\x8b\xc5\x48\x8b\xd3\x48\x8b\xce\xe8\x6d\x29\x74\xff",14) &&
    spot_bytes(host+0x15f4b1c,"\x49\x8b\xf8\x48\x8b\xda\x48\x8b\xf1",9) &&
    spot_bytes(host+0x15f4b4e,"\x48\x8b\x41\x08\x48\x8b\x28",7) &&
    spot_bytes(host+0xd31750,"\x48\x8b\x41\x08\x48\x85\xc0\x74\x0d\x48\x8b\x00\x48\x85\xc0\x74\x05\x48\x83\xc0\xf8\xc3",22) &&
    gameplay_install(host,1,hooks,ARRAYSIZE(hooks),"alpha5 vehicle damage");
  repair_mod=previous;
  if (ok) plog("alpha5 vehicle_damage stage=ready");
  else plog("alpha5 vehicle_damage stage=unavailable host layout or installation failed");
  return ok;
}

static void a5_fire(Addr player,Addr input) {
  a5_fire_at(player,input,GetTickCount64());
}
static void a5_submit(Addr player,Addr input) {
  a5_fire(player,input);
  a5_input(player,input);
}

static bool a5_host_start(Addr mod,Addr host,const WCHAR *file) {
  GameplayHook tick={0xd566d9,6,1,"\x0f\x28\xf1\x48\x8b\xf9",R2_VENEER(a5_host_tick),(Addr)a5_tick,{0xd566df},{0}};
  GameplayHook hit[]={
    {0x1585694,5,1,"\xe8\x37\x25\x7a\xff",R2_VENEER(a5_host_hit),(Addr)a5_hit,{0x1585699},{0}},
    {0x15859f1,11,1,"\x48\x8b\xc7\x4c\x8d\x9c\x24\xc0\x00\x00\x00",R2_VENEER(a5_host_hp),(Addr)a5_hp,{0x15859fc},{0}}
  };
  GameplayHook input={0xd56991,5,1,"\xe8\x7a\xcb\xf9\xff",R2_VENEER(p1_call),(Addr)a5_submit,{0xd56996},{0}};
  if (!spot_bytes(mod+0xe9436,"\x49\x8d\x8d\xc0\x02\x00\x00",7) ||
      !spot_bytes(mod+0xe944f,"\x48\x8d\x4b\x10",4) ||
      !spot_bytes(mod+0x21c70a,"\x48\x81\xc1\xc0\x66\xd5\x00",7) ||
      !spot_bytes(mod+0x1fda9f,"\xff\x15\x83\x1b\x2f\x00",6)) {
    plog("alpha5 host roster layout mismatch");
    return false;
  }
  repair_mod=mod;
  wcscpy(t5_file,file);
  t5_setup_priority(mod,host,file,false);
  a5_settings(GetTickCount64());
  const WCHAR *s=L"OfflineAI";
  a5_seats_ready=spot_bytes(host+0xd48d60,"\x48\x8b\xc4\x41\x56\x48\x83\xec\x70",9) &&
    spot_bytes(host+0xd4e140,"\x48\x8b\xc4\x41\x56\x48\x83\xec\x70",9) &&
    spot_bytes(mod+0x189f70,"\x48\x89\x5c\x24\x08\x57\x48\x83\xec\x20",10);
  if (!a5_seats_ready) t5_priority&=~T5_SEATS;
  else if (spot_bytes(mod+0x1864de,"\x48\x8d\x0d\xdb\xeb\x76\x07",7) &&
           spot_bytes(mod+0x19a98c,"\x48\x05\x40\xe1\xd4\x00",6))
    a5_dismount=(BYTE (*)(Addr,BYTE,BYTE))(host+0xd4e140);
  a5_summon_start(mod,host);
  a5_copy=(Addr (*)(Addr,const BYTE *))(host+0xd27bd0);
  a5_input=(void (*)(Addr,Addr))(host+0xcf3510);
  if (!gameplay_install(host,1,&tick,1,"alpha5 roster")) return false;
  repair_mod=mod;
  if (GetPrivateProfileIntW(s,L"ElitePlayers",1,file)==1 &&
      !a5_player_start(host,!alpha_server,true))
    plog("alpha5 player_elite stage=unavailable host layout or installation failed");
  if (!a5_ammo_start(host,true,!alpha_server))
    plog("alpha5 host_ammo stage=unavailable host layout or installation failed");
  if (!a5_view_start(host,!alpha_server))
    plog("alpha5 view stage=unavailable host layout or installation failed");
  a5_team_ready=a5_team_start(mod,host);
  if (!a5_team_ready) {
    plog("alpha5 team layout mismatch");
    t5_priority&=~T5_TEAMS;
  }
  repair_mod=mod;
  t5_loadout_ready=a5_loadout_start(mod,host);
  repair_mod=mod;
  /* Both entries belong to MSK's startup table. Wait until the native
     frame and nonvolatile saves are in place before inspecting arguments. */
  GameplayHook name={0xd46253,9,1,"\x49\x8b\xe8\x4c\x8b\xf2\x4c\x8b\xe9",R2_VENEER(a5_host_name),(Addr)a5_name,{0xd4625c},{0}};
  if ((t5_priority&T5_NAMES) &&
      (!spot_bytes(host+0xd46230,"\x48\x8b\xc4\x48\x89\x50\x10\x56\x57\x41\x55\x41\x56\x41\x57\x48\x83\xec\x50",19) ||
       !spot_bytes(mod+0xe9e41,"\x48\x89\x45\xb0",4) ||
       !spot_bytes(mod+0xe9e72,"\x4c\x8d\x45\xb8",4) ||
       !spot_bytes(mod+0xe9e8d,"\x48\x05\x30\x62\xd4\x00\xff\xd0",8) ||
       !gameplay_install(host,1,&name,1,"alpha5 names"))) t5_priority&=~T5_NAMES;
  repair_mod=mod;
  GameplayHook driver={0xd48d81,9,1,"\x41\x8b\xe8\x48\x8b\xf2\x48\x8b\xd9",R2_VENEER(a5_host_driver),(Addr)a5_driver,{0xd48d8a,0xd48d94},{0}};
  bool vehicles=a5_seats_ready && spot_bytes(mod+0x7e3e0,"\x48\x89\x5c\x24\x08\x48\x89\x6c\x24\x10",10) &&
    spot_bytes(mod+0x1877ad,"\x48\x05\x60\x8d\xd4\x00\xff\xd0",8) &&
    spot_bytes(mod+0x1889ed,"\x48\x05\x60\x8d\xd4\x00\xff\xd0",8) &&
    spot_bytes(mod+0x19abd7,"\x48\x05\x60\x8d\xd4\x00\xff\xd0",8) &&
    spot_bytes(mod+0x19c1d9,"\x48\x05\x60\x8d\xd4\x00\x45\x8b\xc6\xff\xd0",11) &&
    spot_bytes(mod+0xe4404,"\x44\x8b\x47\x20\x49\x8b\xcf\xff\xd0",9) &&
    gameplay_install(host,1,&driver,1,"alpha5 driver");
  repair_mod=mod;
  bool damage=spot_bytes(host+0x1585675,"\x48\x8b\x46\x08\x4c\x8b\x30",7) &&
    spot_bytes(host+0xd27bd0,"\x48\x89\x5c\x24\x08\x57\x48\x83\xec\x20",10) &&
    gameplay_install(host,1,hit,ARRAYSIZE(hit),"alpha5 soldier");
  repair_mod=mod;
  a5_vehicle_start(host);
  a5_position=(BYTE (*)(Addr,SpotVec *))(mod+0xed7c0);
  a5_held=(Addr (*)(Addr))(mod+0x12a800);
  a5_read_action=(float (*)(Addr,unsigned))(host+0xcd86c0);
  a5_write_axis=(void (*)(Addr,unsigned,float))(host+0xcdc080);
  a5_write_button=(void (*)(Addr,unsigned,BYTE))(host+0xcdbe30);
  a5_write_yaw=(void (*)(Addr,float))(host+0x14276f0);
  bool aim=spot_bytes(mod+0x1de15f,"\x88\x8c\x1f\x0a\x07\x00\x00",7) &&
    spot_bytes(mod+0x1de34b,"\x48\x05\x80\xc0\xcd\x00",6) &&
    spot_bytes(mod+0x1de35f,"\x40\x84\xf6\x74\x05\x0f\x28\xd6\xeb\x04\x41\x0f\x28\xd7\xba\x30\x85\xaf\x3c\x48\x8b\xcb\xff\xd0",24) &&
    spot_bytes(mod+0x1df0c4,"\x49\x81\xc0\xc0\x86\xcd\x00\xba\x30\x85\xaf\x3c\x48\x8b\x4d\x18\x41\xff\xd0",19) &&
    spot_bytes(mod+0x18d1d6,"\xba\x30\x85\xaf\x3c\x48\x8b\xcb\x48\x8b\x05\xd3\x28\x36\x00\x45\x33\xc0\x48\x05\x30\xbe\xcd\x00\xff\xd0",26) &&
    spot_bytes(host+0xcd86c0,"\x40\x53\x48\x83\xec\x10\x4c\x8b\x15\x6b\x12\xc5\x02",13) &&
    spot_bytes(host+0xcdc080,"\x40\x53\x48\x83\xec\x30\x4c\x8b\x15\xab\xd8\xc4\x02",13) &&
    spot_bytes(host+0xcdbe30,"\x40\x57\x48\x83\xec\x10\x4c\x8b\x1d\xfb\xda\xc4\x02",13) &&
    spot_bytes(mod+0x12a800,"\x40\x53\x48\x83\xec\x20\x48\x81\xc1\xe0\x08\x00\x00",13) &&
    spot_bytes(mod+0x1de3da,"\x48\x69\xf0\x10\x07\x00\x00\x48\x03\x35\x78\x10\xc0\x00",14) &&
    spot_bytes(mod+0x1267c5,"\x4a\x8b\x8c\x36\xd8\x04\x00\x00",8) &&
    spot_bytes(mod+0x126894,"\x4a\x8b\x8c\x36\xe0\x04\x00\x00",8) &&
    spot_bytes(mod+0xed7c0,"\x48\x89\x5c\x24\x18\x57\x48\x83\xec\x70",10) &&
    spot_bytes(mod+0x1de673,"\xf3\x41\x0f\x11\xb4\x24\xf0\x04\x00\x00",10) &&
    spot_bytes(mod+0x1dec15,"\x48\x05\x50\x69\xd5\x00",6) &&
    spot_bytes(host+0x14276f0,"\xf3\x0f\x11\x89\xf4\x00\x00\x00\xc3",9) &&
    spot_bytes(host+0xcf3510,"\x48\x8b\xc1\x8b\x0d\x33\x64\xc3\x02",9) &&
    gameplay_install(host,1,&input,1,"alpha5 firing");
  repair_mod=mod;
  GameplayHook smoke={0xd2e4d9,10,1,"\x4c\x89\x44\x24\x28\x4c\x89\x4c\x24\x30",
    R2_VENEER(a5_host_smoke),(Addr)a5_detonate,{0xd2e4e3},{0}};
  a5_smoke_ready=aim && spot_bytes(mod+0x1314f6,"\x48\x8d\x05\xe3\xde\xbe\x07",7) &&
    spot_bytes(mod+0x13186a,"\x48\x8d\x8b\xb8\xe6\xc6\x02\x48\x3b\xc1",10) &&
    spot_bytes(mod+0x131882,"\x48\x8d\x8b\xc8\xbc\xdf\x02\x48\x3b\xc1",10) &&
    spot_bytes(mod+0x1318aa,"\x48\x8d\x88\xe0\x00\x00\x00\xe8\x4a\x57\x0f\x00",12) &&
    spot_bytes(host+0x13b1e79,"\x48\x8b\x41\x30\x48\x8b\x80\xb8\x00\x00\x00\x48\x89\x44\x24\x60",16) &&
    spot_bytes(host+0x13b21e0,"\x4c\x89\x74\x24\x50",5) &&
    spot_bytes(host+0x13b2228,"\x4c\x8b\xcb\x48\x8d\x55\xb0\x48\x8b\x4c\x24\x60\xe8\x47\xc2\x97\xff",17) &&
    spot_bytes(host+0xd2e4bb,"\x48\x8b\xb5\xf0\x00\x00\x00",7) &&
    spot_bytes(host+0xd2e4c2,"\x0f\xb6\x87\x3c\x01\x00\x00\xa8\x02\x0f\x85\x4c\x02\x00\x00\x0c\x02\x88\x87\x3c\x01\x00\x00",23) &&
    spot_bytes(host+0xd2e669,"\x48\x8b\x47\x28",4) && spot_bytes(host+0xd2e69c,"\x0f\x28\x57\x40",4) &&
    gameplay_install(host,1,&smoke,1,"alpha5 smoke");
  repair_mod=mod;
  t5_features=(damage ? T5_HIT : 0)|(aim ? T5_SIGHT : 0)|(t5_loadout_ready ? T5_WAIT : 0)|
              (vehicles ? T5_CLAIM : 0);
  a5_rules_ready=true;
  a5_read_rules(file);
  if (alpha_server) t5_open_panel();
  request_timer=GetPrivateProfileIntW(s,L"high_precision_timer",0,file)==1;
  apply_timer_request();
  apply_process_options(profile_uint_setting(file,s,L"boost_priority",0,2),
                        GetPrivateProfileIntW(s,L"disable_power_throttling",0,file)==1);
  plog("alpha5 host roster=1 damage=%u aim=%u seats=%u panel=%u giant=%u loadout=%u cavalry=%u vehicles=%u names=%u smoke=%u reaction=%u team_hook=%u smoke_hook=%u",damage,aim,
       (t5_priority&T5_SEATS)!=0,t5_panel!=NULL,a5_dismount!=NULL && (t5_priority&T5_SEATS),
       t5_loadout_ready,aim,vehicles,(t5_priority&T5_NAMES)!=0,sight_smoke,sight_reaction_ms,a5_team_ready,a5_smoke_ready);
  return true;
}

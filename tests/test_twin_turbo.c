#include <shared/ctr_test.h>
#include <game/twin-turbo/TwinRules.h>
#include <game/twin-turbo/TwinRiderAI.h>

static void Tick(TwinMeter *m,int ticks,int step)
{
    while (ticks>0)
    {
        int dt=ticks<step?ticks:step;
        TwinRules_Tick(m,dt,false);
        ticks-=dt;
    }
}
static void Damage(void)
{
    TwinMeter m=TwinRules_Fresh();
    CTR_TEST_CHECK_EQ(m.hp,100,"a fresh crew has 100 HP");
    CTR_TEST_CHECK_EQ(TwinRules_Hit(&m,0,false),TWIN_GUARD,"zero damage is harmless");
    m.patchTime=1100;
    CTR_TEST_CHECK_EQ(TwinRules_Hit(&m,35,false),TWIN_DENT,"missile takes health");
    CTR_TEST_CHECK_EQ(m.hp,65,"one missile costs 35 HP");
    CTR_TEST_CHECK_EQ(m.patchTime,0,"heavy damage interrupts a repair");
    CTR_TEST_CHECK_EQ(TwinRules_Hit(&m,35,false),TWIN_GUARD,"splash cannot hit twice");
    Tick(&m,TWIN_SECOND,32);
    m.hp=1;
    CTR_TEST_CHECK_EQ(TwinRules_Hit(&m,1,true),TWIN_BREAK,"gun can land the final hit");
    CTR_TEST_CHECK_EQ(m.hp,0,"no negative health");
    CTR_TEST_CHECK_EQ(TwinRules_Hit(&m,40,false),TWIN_GUARD,"no second crash");
    TwinRules_Tick(&m,TWIN_SECOND,true);
    CTR_TEST_CHECK_EQ(m.hp,0,"regen waits until the kart is controllable");
    CTR_TEST_CHECK_EQ(TwinRules_Speed(&m,10000),8500,"recovery begins at 85 percent speed");
    Tick(&m,2*TWIN_SECOND,32);
    CTR_TEST_CHECK_EQ(m.hp,40,"crew repairs 20 HP per second");
    CTR_TEST_CHECK_EQ(TwinRules_Speed(&m,10000),9100,"speed ramps with recovery");
    CTR_TEST_CHECK(!TwinRules_Fire(&m,true),"no immune gunfire");
    Tick(&m,3*TWIN_SECOND,16);
    CTR_TEST_CHECK(!m.recovering && m.hp==100,"regeneration stops at full health");
    CTR_TEST_CHECK_EQ(TwinRules_Speed(&m,10000),10000,"original speed restored");
    for (int i=0;i<32;i++) { TwinRules_Hit(&m,1,true); }
    CTR_TEST_CHECK_EQ(m.hp,84,"the entire field shares one gun damage limit");
    CTR_TEST_CHECK_EQ(TwinRules_Speed(&m,10000),10000,"normal chips do not slow a kart");
    CTR_TEST_CHECK_EQ(TwinRules_Hit(&m,25,false),TWIN_DENT,"bullets do not confer item immunity");
}
static void Equipment(void)
{
    TwinMeter m=TwinRules_Fresh();
    CTR_TEST_CHECK_EQ(m.fruit,3,"passenger starts with three fruit");
    CTR_TEST_CHECK(TWIN_RED!=TWIN_MINE,"a red beaker is never counted as a passenger mine");
    CTR_TEST_CHECK_EQ(TwinRules_Damage(TWIN_MINE),25,"mine takes a quarter of a full kart");
    CTR_TEST_CHECK_EQ(TwinRules_Damage(TWIN_GRENADE),30,"lob damage");
    CTR_TEST_CHECK_EQ(TwinRules_Damage(TWIN_ACCURATE_ROUND),3,"bullet and aim bonus");
    CTR_TEST_CHECK_EQ(TwinRules_Damage(TWIN_NONE),0,"ordinary hazards do not use crew health");
    CTR_TEST_CHECK(!TwinRules_Patch(&m,true,2000),"no repair at full health");
    m.hp=45;
    TwinRules_Patch(&m,true,1000);
    TwinRules_Patch(&m,false,32);
    CTR_TEST_CHECK_EQ(m.patchTime,0,"released repair cancels");
    CTR_TEST_CHECK_EQ(m.fruit,3,"interrupted repair is free");
    CTR_TEST_CHECK(TwinRules_Patch(&m,true,1920),"two seconds completes the repair");
    CTR_TEST_CHECK_EQ(m.hp,70,"a repair restores 25 HP");
    CTR_TEST_CHECK_EQ(m.fruit,1,"the passenger pays two fruit");
    CTR_TEST_CHECK(!TwinRules_Spend(&m,2),"insufficient funds cannot buy a mine");
    TwinRules_Fruit(&m,7);
    CTR_TEST_CHECK_EQ(m.fruit,8,"the box pays its full roll");
    TwinRules_Fruit(&m,7);
    CTR_TEST_CHECK_EQ(m.fruit,10,"the passenger cap is independent");
    CTR_TEST_CHECK(TwinRules_Spend(&m,TWIN_MINE_COST) && TwinRules_Spend(&m,TWIN_THROW_COST),"banked fruit pays for both without a cooldown");
    CTR_TEST_CHECK_EQ(m.fruit,5,"mine and grenade cost five total");
    m.hp=94;
    TwinRules_Patch(&m,true,1920);
    CTR_TEST_CHECK_EQ(m.hp,100,"repair never overheals");
}
static void Weapon(int dt)
{
    TwinMeter m=TwinRules_Fresh();
    int shots=0,damage=0;
    for (int time=0;time<TWIN_RATE*12;time+=dt)
    {
        TwinRules_Tick(&m,dt,false);
        if (TwinRules_Fire(&m,true)) { ++shots; damage+=TwinRules_RoundDamage(&m,7); }
    }
    CTR_TEST_CHECK_EQ(shots,12,"two six-shot bursts at ten rounds a second");
    CTR_TEST_CHECK_EQ(damage,16,"four hits in a burst earn a two-point accuracy bonus");
    CTR_TEST_CHECK(m.overheat>0 && !TwinRules_Fire(&m,true),"the gun is hot");
    Tick(&m,m.overheat-1,dt);
    CTR_TEST_CHECK(!TwinRules_Fire(&m,true),"last tick of cooling still blocks firing");
    TwinRules_Tick(&m,1,false);
    CTR_TEST_CHECK(TwinRules_Fire(&m,true),"two seconds restores fire");
    TwinRules_Tick(&m,TWIN_RATE,false);
    CTR_TEST_CHECK(TwinRules_Fire(&m,false),"a tap commits a burst");
    m.patchTime=1;
    CTR_TEST_CHECK(!TwinRules_Fire(&m,true),"cannot shoot while repairing");
}
static int LookTravel(int stick,int dt)
{
    TwinLookAxis axis={0};
    int turn=0;
    for (int elapsed=0;elapsed<TWIN_SECOND;elapsed+=dt)
    {
        turn+=TwinRules_LookStep(&axis,stick,TWIN_AIM_HORIZONTAL,dt);
    }
    return turn;
}
static void RiderLook(void)
{
    TwinLook look={0};
    const int full=LookTravel(127,32);
    CTR_TEST_CHECK_EQ(full,-LookTravel(-128,32),"equal travel at both stick limits");
    CTR_TEST_CHECK(full>2048 && full<2800,"a full push turns past the rear smoothly");
    const int fast=LookTravel(127,16);
    CTR_TEST_CHECK(fast-full<=3 && full-fast<=3,"turn rate is independent of tick interval");
    CTR_TEST_CHECK_EQ(LookTravel(TWIN_AIM_DEADZONE,32),0,"centre noise never accumulates");
    CTR_TEST_CHECK(LookTravel(TWIN_AIM_DEADZONE+1,32)>0,"fractional precision steps accumulate");
    CTR_TEST_CHECK(LookTravel(36,32)<LookTravel(70,32) && LookTravel(70,32)<full/2,
                   "fine aim has slower travel than a flick");
    int yaw=TwinRules_LookHorizontal(&look,0,127,32);
    CTR_TEST_CHECK(yaw>4000,"right crosses the front seam clockwise");
    int reverse=TwinRules_LookHorizontal(&look,yaw,-127,32);
    CTR_TEST_CHECK_EQ(reverse,0,"changing direction cancels old momentum");
    int back=TwinRules_LookHorizontal(&look,TWIN_REAR,100,32);
    CTR_TEST_CHECK(back<TWIN_REAR,"right still turns right while facing backwards");
    CTR_TEST_CHECK_EQ(TwinRules_LookHorizontal(&look,back,0,32),back,"release stops immediately");
    CTR_TEST_CHECK_EQ(TwinRules_LookHorizontal(&look,back,127,0),back,"pause blocks aim input");
    look.steady=true;
    CTR_TEST_CHECK_EQ(TwinRules_LookPivot(&look,20,100),4016,"countersteer across wrap while aiming");
    CTR_TEST_CHECK_EQ(TwinRules_LookPivot(&look,20,-4090),14,"vehicle yaw wraps through zero");
    look.steady=false;
    CTR_TEST_CHECK_EQ(TwinRules_LookPivot(&look,20,100),20,"a released seat stays with the kart");
    TwinRules_LookVertical(&look,-90,32);
    CTR_TEST_CHECK(look.elevation>0,"push up to look up");
    const int up=look.elevation;
    for (int i=0;i<80;i++) { TwinRules_LookVertical(&look,(i&1)?12:-14,32); }
    CTR_TEST_CHECK_EQ(look.elevation,up,"letting go retains elevation without drift");
    for (int i=0;i<50;i++) { TwinRules_LookVertical(&look,-128,32); }
    CTR_TEST_CHECK_EQ(TwinRules_LookPitch(&look),TWIN_AIM_HIGH,"upper stop prevents flipping");
    TwinRules_LookVertical(&look,127,32);
    CTR_TEST_CHECK(TwinRules_LookPitch(&look)<TWIN_AIM_HIGH,"down responds immediately at the limit");
    for (int i=0;i<50;i++) { TwinRules_LookVertical(&look,127,32); }
    CTR_TEST_CHECK_EQ(TwinRules_LookPitch(&look),TWIN_AIM_LOW,"lower stop prevents flipping");
    TwinRules_Level(&look);
    for (int i=0;i<12;i++) { TwinRules_LookVertical(&look,0,32); }
    CTR_TEST_CHECK_EQ(look.elevation,0,"front and rear shortcuts restore normal pitch");
    TwinMeter m=TwinRules_Fresh();
    CTR_TEST_CHECK(TwinRules_SightReady(&look,&m),"ready sight");
    m.patchTime=1;
    CTR_TEST_CHECK(!TwinRules_SightReady(&look,&m),"muted sight during repair");
    m.patchTime=0;
    m.recovering=true;
    CTR_TEST_CHECK(!TwinRules_SightReady(&look,&m),"muted sight during recovery");
    m.recovering=false;
    m.overheat=1;
    CTR_TEST_CHECK(!TwinRules_SightReady(&look,&m),"muted sight during overheat");
    m.overheat=0;
    look.silenced=true;
    CTR_TEST_CHECK(!TwinRules_SightReady(&look,&m),"muted sight when weapons are disabled");
}
static void Steering(void)
{
    TwinMeter m=TwinRules_Fresh();
    int turn=0;
    for (int i=0;i<12;i++) { turn=TwinRules_Turn(turn,2048,32); }
    CTR_TEST_CHECK_EQ(turn,2048,"rear aim");
    CTR_TEST_CHECK_EQ(TwinRules_Turn(turn,turn,32),2048,"neutral aim retains rear swivel");
    CTR_TEST_CHECK_EQ(TwinRules_Turn(turn,0,0),2048,"pause freezes swivel");
    CTR_TEST_CHECK_EQ(TwinRules_Turn(4090,20,32),20,"turns take shortest path across zero");
    CTR_TEST_CHECK_EQ(TwinRules_Lean(&m,1,-1,480),0,"wrong lean earns nothing");
    CTR_TEST_CHECK_EQ(TwinRules_Lean(&m,1,1,432),240,"correct lean earns a quarter second");
    CTR_TEST_CHECK_EQ(TwinRules_Lean(&m,1,1,432),0,"one reward per bend");
    CTR_TEST_CHECK_EQ(TwinRules_Slide(&m,0),144,"first slide rewards coordination");
    CTR_TEST_CHECK_EQ(TwinRules_Slide(&m,1),144,"second coordinated slide");
    CTR_TEST_CHECK_EQ(TwinRules_Slide(&m,2),480,"third adds a full-chain reward");
    TwinRules_Lean(&m,-1,1,16);
    CTR_TEST_CHECK_EQ(TwinRules_Slide(&m,0),0,"missed lean breaks the chain");
    CTR_TEST_CHECK_EQ(TwinRules_Lean(&m,-1,-1,432),240,"a switchback earns a new reward");
    TwinRules_Slide(&m,1);
    CTR_TEST_CHECK_EQ(TwinRules_Slide(&m,2),144,"two hits cannot earn a three-hit reward");
}
static void Shield(void)
{
    TwinMeter m=TwinRules_Fresh();
    TwinRules_Shield(&m,false);
    CTR_TEST_CHECK_EQ(m.shield,40,"fresh standard shield");
    m.hp=79;
    m.patchTime=375;
    CTR_TEST_CHECK_EQ(TwinRules_Hit(&m,30,false),TWIN_ABSORB,"grenade absorbed");
    CTR_TEST_CHECK_EQ(m.shield,10,"shield remains active");
    CTR_TEST_CHECK_EQ(m.hp,79,"no hull damage");
    CTR_TEST_CHECK_EQ(m.patchTime,375,"shield keeps repairs going");
    CTR_TEST_CHECK_EQ(TwinRules_Hit(&m,30,false),TWIN_GUARD,"splash cannot drain the shield twice");
    Tick(&m,480,32);
    CTR_TEST_CHECK_EQ(TwinRules_Hit(&m,35,false),TWIN_DENT,"missile breaks shield");
    CTR_TEST_CHECK_EQ(m.shield,0,"shield depleted");
    CTR_TEST_CHECK_EQ(m.hp,54,"only 25 overflow");
    CTR_TEST_CHECK_EQ(m.patchTime,0,"hull damage interrupts repairs");
    m=TwinRules_Fresh();
    TwinRules_Shield(&m,true);
    for (int n=0;n<18;n++) { TwinRules_Hit(&m,1,true); }
    CTR_TEST_CHECK_EQ(m.shield,44,"pack gun ceiling also protects a juiced shield");
    CTR_TEST_CHECK_EQ(m.hp,100,"no gun damage through active shield");
    Tick(&m,TWIN_GUN_WINDOW,32);
    CTR_TEST_CHECK_EQ(TwinRules_Hit(&m,45,false),TWIN_DENT,"TNT penetrates depleted shield");
    CTR_TEST_CHECK_EQ(m.hp,99,"one HP overflow");
    TwinRules_Shield(&m,true);
    TwinRules_NoShield(&m);
    CTR_TEST_CHECK_EQ(m.shield,0,"firing or expiring clears the shield");
    Tick(&m,TWIN_GRACE,32);
    TwinRules_Shield(&m,false);
    CTR_TEST_CHECK_EQ(TwinRules_Hit(&m,40,false),TWIN_ABSORB,"exact bomb absorbed");
    CTR_TEST_CHECK_EQ(m.hp,99,"no damage for an exact shield break");
    m=TwinRules_Fresh();
    TwinRules_Shield(&m,false);
    m.hp=1;
    m.shield=2;
    CTR_TEST_CHECK_EQ(TwinRules_Hit(&m,3,true),TWIN_BREAK,"accurate bullet can finish through a weak shield");
    CTR_TEST_CHECK_EQ(m.hp,0,"shield and kart together exhausted");
}
static VehAIRaceProfile Rider(int level)
{
    return (VehAIRaceProfile){
        .overall=level, .aggression=50, .risk=50, .patience=50, .adaptability=50,
        .skills={.talent={.items=level,.consistency=level,.powerslide=level,.boostTiming=level},
                 .defence=level,.awareness=level,.recovery=level,.composure=level}};
}

static void PassengerTraits(void)
{
    const int medians[]={11,31,51,71,91};
    VehAIRaceProfile low=Rider(medians[0]);
    for (int i=1;i<5;i++)
    {
        const VehAIRaceProfile high=Rider(medians[i]);
        CTR_TEST_CHECK(TwinAI_Spread(&low,false)>TwinAI_Spread(&high,false) &&
                       TwinAI_ScanTime(&low)>TwinAI_ScanTime(&high) &&
                       TwinAI_SettleTime(&low)>TwinAI_SettleTime(&high),"stronger passengers observe faster and aim more precisely");
        CTR_TEST_CHECK(TwinAI_TrackingDistance(&high)<TwinAI_TrackingDistance(&low) &&
                       TwinAI_EquipmentReview(&high)<TwinAI_EquipmentReview(&low),"better awareness handles faster targets and new chances sooner");
        CTR_TEST_CHECK(TwinAI_ShotChance(&low)<TwinAI_ShotChance(&high) &&
                       TwinAI_BurstSpacing(&low)>TwinAI_BurstSpacing(&high),"stronger passengers recognise more burst opportunities");
        CTR_TEST_CHECK(TwinAI_MineChance(&low)<TwinAI_MineChance(&high) &&
                       TwinAI_LobChance(&low,false)<TwinAI_LobChance(&high,false),"equipment decisions scale with the passenger");
        CTR_TEST_CHECK(TwinAI_RepairChance(&low,35)<TwinAI_RepairChance(&high,35) &&
                       TwinAI_LeanChance(&low)<TwinAI_LeanChance(&high),"teamwork improves independently of weapon damage");
        CTR_TEST_CHECK(TwinAI_Correction(&low,180)<TwinAI_Correction(&high,180),"expert passengers track a moving rival more closely");
        low=high;
    }
    const VehAIRaceProfile normal=Rider(31);
    VehAIRaceProfile aim=normal,guard=normal,calm=normal,aggressive=normal,corner=normal;
    aim.skills.talent.items=41;
    guard.skills.defence=41;
    calm.skills.composure=41;
    aggressive.aggression=85;
    aggressive.patience=15;
    corner.skills.talent.boostTiming=41;
    CTR_TEST_CHECK(TwinAI_Correction(&normal,-300)==-TwinAI_Correction(&normal,300) &&
                   TwinAI_Correction(&normal,300)>0 && TwinAI_Correction(&normal,300)<300,"mid-burst aim changes are partial and symmetric");
    CTR_TEST_CHECK(TwinAI_Spread(&aim,false)<TwinAI_Spread(&normal,false) &&
                   TwinAI_LobChance(&aim,false)>TwinAI_LobChance(&normal,false) &&
                   TwinAI_RepairChance(&aim,28)==TwinAI_RepairChance(&normal,28),"item aim affects shooting and throwing independently of repair");
    CTR_TEST_CHECK(TwinAI_RepairChance(&guard,25)>TwinAI_RepairChance(&normal,25) &&
                   TwinAI_MineChance(&guard)>TwinAI_MineChance(&normal) &&
                   TwinAI_Spread(&guard,false)==TwinAI_Spread(&normal,false),"a defensive specialist can guard well without better aim");
    CTR_TEST_CHECK(TwinAI_Spread(&calm,false)==TwinAI_Spread(&normal,false) &&
                   TwinAI_Spread(&calm,true)<TwinAI_Spread(&normal,true),"composure reduces errors under fire");
    CTR_TEST_CHECK(TwinAI_BurstSpacing(&aggressive)<TwinAI_BurstSpacing(&normal) &&
                   TwinAI_ShotChance(&aggressive)>TwinAI_ShotChance(&normal) &&
                   TwinAI_Spread(&aggressive,false)==TwinAI_Spread(&normal,false),"aggression affects trigger choices without better aim");
    CTR_TEST_CHECK(TwinAI_LeanChance(&corner)>TwinAI_LeanChance(&normal) &&
                   TwinAI_ShotChance(&corner)==TwinAI_ShotChance(&normal),"lean timing is independent of the trigger");
    TwinMeter m=TwinRules_Fresh();
    m.hp=20;
    CTR_TEST_CHECK(TwinAI_SaveFruit(&guard,&m,TWIN_MINE_COST),"a damaged crew saves the last two fruit for a repair");
    VehAIRaceProfile cautious=normal;
    cautious.patience=88;
    cautious.risk=20;
    m.hp=TWIN_MAX_HP;
    CTR_TEST_CHECK(TwinAI_SaveFruit(&cautious,&m,TWIN_THROW_COST) &&
                   !TwinAI_SaveFruit(&aggressive,&m,TWIN_THROW_COST),"a cautious rider can budget the starting fruit for repairs");
    m.hp=20;
    m.fruit=TWIN_PATCH_COST+TWIN_MINE_COST;
    CTR_TEST_CHECK(!TwinAI_SaveFruit(&guard,&m,TWIN_MINE_COST),"spare fruit can fund an attack");
    CTR_TEST_CHECK(TwinAI_RepairChance(&normal,20)>TwinAI_RepairChance(&normal,35),"critical health raises repair priority");
}

int main(void)
{
    CTR_TEST_SECTION("Health and recovery");
    Damage();
    CTR_TEST_SECTION("Shield durability");
    Shield();
    CTR_TEST_SECTION("Independent passenger equipment");
    Equipment();
    CTR_TEST_SECTION("Burst timing at two frame intervals");
    Weapon(16);
    Weapon(32);
    CTR_TEST_SECTION("Aiming and cooperative cornering");
    Steering();
    CTR_TEST_SECTION("Passenger right stick and sight");
    RiderLook();
    CTR_TEST_SECTION("Passenger difficulty and individual skills");
    PassengerTraits();
    return CtrTest_Summary();
}

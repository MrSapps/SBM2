/* Super Bomberman 2 routines ported to C. Each replaces the ROM routine at
 * its address (see hook.h); names follow tools/sbm2/symbols.txt.
 *
 * The routines keep the original's register and flag outputs, since callers
 * written in asm may read them; where that takes bookkeeping (carry and
 * overflow of the original's arithmetic) it is kept apart from the logic. */
#include "hook.h"
#include "dead_scratch.h"

/* port/game/bombs.cpp */
void Bombs_BombsUpdate(void);
void Bombs_ExtendUp(void), Bombs_ExtendDown(void), Bombs_ExtendLeft(void), Bombs_ExtendRight(void);
void Bombs_CellLit(void), Bombs_LightSpecial(void);
void Magnet_Update(void);
/* port/game/sound.cpp */
void Sound_QueuePush(void), Sound_QueuePump(void), Sound_UploadBoot(void), Sound_UploadPack(void);
/* port/game/bosses.cpp */
void Boss_InsertChild(void), Boss_SpawnChild(void), Boss_Defeated(void), Boss_KeepAlive(void), Boss_HurtTick2(void),
    Boss_HurtTick(void), Boss_SenseFlames(void), Boss_SenseThrownBombs(void), Boss_MoveXFacing(void),
    Boss_AnchorSprites(void), Boss_AnchorSpritesDefault(void), Boss_TouchPlayer(void);
void Explosion_Start(void), Explosion_Burst(void), ExplosionSpark_Appear(void), ExplosionSpark_Burn(void);
void Dropper_Setup(void), Dropper_Intro(void), Dropper_Travel(void), Dropper_Drop(void), Dropper_Hurt(void), Dropper_Dying(void), Dropper_Fading(void);
void DroppedBomb_Launch(void), DroppedBomb_Rise(void), DroppedBomb_Climb(void), DroppedBomb_Wait(void), DroppedBomb_Fall(void);
void DropMarker_Appear(void), DropMarker_Blink(void), LaunchPuff_Appear(void), LaunchPuff_Burn(void);
void DropperFace_Appear(void), DropperFace_Follow(void), DropperFlash_Appear(void), DropperFlash_First(void), DropperFlash_Second(void);
void Robot_Setup(void), Robot_Idle(void), Robot_Arrive(void), Robot_Enter(void), Robot_Walk(void), Robot_Dying(void), Robot_Fading(void);
void RobotFlash_Appear(void), RobotFlash_First(void), RobotFlash_Second(void), RobotBomb_Arm(void), RobotBomb_Fuse(void);
void BossEngine_SpawnBouncer(void), BossEngine_SpawnRobot(void), BossEngine_SpawnFinal(void);
void Bouncer_Setup(void), Bouncer_Descend(void), Bouncer_Bounce(void), Bouncer_Seeker(void), Bouncer_Ring(void), Bouncer_Hold(void),
    Bouncer_Chase(void), Bouncer_Hurt(void), Bouncer_Dying(void), Bouncer_Fading(void);
void BouncerFlash_Appear(void), BouncerFlash_First(void), BouncerFlash_Second(void);
void BouncerShot_Appear(void), BouncerShot_Fly(void), BouncerSeeker_Appear(void), BouncerSeeker_Seek(void), BouncerSeeker_Burst(void);
void BouncerEye_Appear(void), BouncerEye_Open(void), BouncerEye_Watch(void);
void FinalBoss_Setup(void), FinalBoss_Appear(void), FinalBoss_Patrol(void), FinalBoss_Slam(void), FinalBoss_Volley(void);
void FinalBoss_Collapse(void), FinalBoss_Pose(void), FinalBoss_Brighten(void), FinalBoss_Hold(void), FinalBoss_Descend(void),
    FinalBoss_Burst(void), FinalBoss_Vanish(void);
void FinalBoss_Reform(void), FinalBoss_Fly(void), FinalBoss_Hurt(void), FinalBoss_Dying(void), FinalBoss_Silence(void),
    FinalBoss_Escape(void), FinalBoss_Over(void);
void FinalBossArm_Appear(void), FinalBossArm_Hang(void), FinalBossArm_Drop(void), FinalBossArm_Hold(void), FinalBossArm_Lift(void),
    FinalBossArm_Sink(void), FinalBossArm_Fall(void), FinalBossArm_Gone(void);
void FinalBall_Drop(void), FinalBall_Blink(void), FinalBall_HandOver(void), FinalBall_TakeOver(void), FinalBall_Roll(void);
void FinalBossHead_Appear(void), FinalBossHead_Watch(void), FinalBossHead_Fallen(void), FinalBossHead_Rise(void),
    FinalBossHead_Rest(void), FinalBossHead_Flash(void), FinalBossHead_Fade(void), FinalBossBeam_Appear(void), FinalBossBeam_Fall(void);
void Sun_Setup(void), Sun_Intro(void), Sun_Walk(void), Sun_TurnPause(void), Sun_Strike(void), Sun_Hurt(void), Sun_Dying(void), Sun_Fading(void);
void SunSpark_Appear(void), SunSpark_Burn(void);
void SunGlow_Appear(void), SunGlow_Follow(void), SunGlow_Fade(void), SunFlare_Appear(void), SunFlare_Charge(void),
    SunFlare_Burst(void), SunFlare_Hold(void), SunArm_Right0(void), SunArm_Right1(void), SunArm_Right2(void),
    SunArm_Left0(void), SunArm_Left1(void), SunArm_Left2(void), SunArm_Sway(void), SunHand_Right(void),
    SunHand_Left(void), SunHand_Strike(void);
void Sound_Cmd(void), Sound_CmdRaw(void), Sound_CmdVolume(void), Sound_CmdFade(void), Sound_MenuMove(void), Sound_MenuConfirm(void),
    Sound_PasswordRejected(void), Sound_PasswordChecked(void), Sound_CueRecordStart(void), Sound_CuePasswordIdle(void),
    Sound_CueAccepted(void), Sound_CueCountdownEnd(void), Sound_CueCountdown(void);
/* port/game/scenes.cpp */ void Scenes_MenuCursorStep(void), Scenes_PasswordCursorStep(void), Scenes_CursorStepUnique(void), Scenes_CheckPassword(void), Scenes_ListCursorStepHorizontal(void), Scenes_ListCursorStepVertical(void), Scenes_OptionRowStep(void), Scenes_OptionRowStepFloor(void), Scenes_OptionRowStepFloorB(void), Scenes_RecordCountStep(void),
    Scenes_StageSelectOpen(void), Scenes_StageSelectChoose(void), Scenes_StageSelectConfirm(void),
    Scenes_StageSelectFlash(void), Scenes_StageSelectLeave(void), Scenes_StageSelectArrowsAppear(void),
    Scenes_StageSelectArrows(void), Scenes_DrawAnimFrame(void), Scenes_Return(void),
    Scenes_IntroBannerHold(void), Scenes_IntroBannerOpen(void), Scenes_IntroBannerZoom(void), Scenes_IntroEmblemOpen(void), Scenes_IntroEmblemRun(void), Scenes_IntroEmblemSecond(void), Scenes_IntroFade(void), Scenes_IntroOpen(void), Scenes_IntroSecondFade(void), Scenes_IntroSecondOpen(void), Scenes_IntroSecondRun(void), Scenes_IntroSecondSprite1(void), Scenes_IntroSecondSprite2(void), Scenes_IntroSecondSprite3(void), Scenes_IntroSecondSprite4(void), Scenes_IntroSecondSprite5(void), Scenes_IntroSkip(void), Scenes_IntroSkipHold(void), Scenes_IntroSprite1(void), Scenes_IntroSprite2(void), Scenes_IntroSprite3(void), Scenes_IntroSprite4(void), Scenes_IntroSprite5(void), Scenes_IntroSpriteDrift(void), Scenes_IntroSpriteShow(void), Scenes_IntroSpriteWait(void), Scenes_IntroWait(void),
    Scenes_TitleBackRun(void), Scenes_TitleBackSprite1(void), Scenes_TitleBackSprite2(void), Scenes_TitleCursor(void), Scenes_TitleCursorMove(void), Scenes_TitleCursorMoving(void), Scenes_TitleCursorOpen(void), Scenes_TitleDemo(void), Scenes_TitleHold(void), Scenes_TitleHoldWaited(void), Scenes_TitleLeave(void), Scenes_TitleLogo1(void), Scenes_TitleLogo2(void), Scenes_TitleLogo3(void), Scenes_TitleLogo4(void), Scenes_TitleLogo5(void), Scenes_TitleLogoRun(void), Scenes_TitleMenu(void), Scenes_TitleOpen(void), Scenes_TitleOpenWaited(void), Scenes_TitleReady(void), Scenes_TitleReopen(void), Scenes_TitleRestart(void), Scenes_TitleSecretCode(void), Scenes_TitleSettle(void),
    Scenes_StageStart(void), Scenes_StageRestart(void), Scenes_StageRestartSetup(void),
    Scenes_StoryOpenEarly(void), Scenes_StorySetUp(void), Scenes_StoryRun(void), Scenes_StoryLeave(void),
    Scenes_PreviewChange(void), Scenes_PreviewBlur(void), Scenes_PreviewUpload(void), Scenes_PreviewPalette(void), Scenes_PreviewScroll(void), Scenes_PreviewSharpen(void),
    Scenes_LotteryOpen(void), Scenes_LotterySpin(void), Scenes_LotteryStop(void), Scenes_LotteryWait(void), Scenes_LotteryRoll(void), Scenes_LotteryRolled(void), Scenes_LotteryBlink(void), Scenes_LotteryLeave(void), Scenes_LotteryArrow(void), Scenes_LotteryButtonsOpen(void), Scenes_LotteryButtons(void), Scenes_PrizeOpen(void), Scenes_PrizeLit(void),
    Scenes_ChampionOpen(void), Scenes_ChampionPlay(void), Scenes_ChampionShow(void), Scenes_ChampionLeave(void), Scenes_BannerStep(void), Scenes_BackdropScriptStep(void), Scenes_CopyTileRows(void), Scenes_ChampionCheer(void), Scenes_ChampionBomber1(void), Scenes_ChampionBomber2(void), Scenes_ChampionBomber3(void), Scenes_ChampionBomber4(void), Scenes_ConfettiOpen(void), Scenes_ConfettiFall(void),
    Scenes_ResultsOpenTeam(void), Scenes_ResultsOpen(void), Scenes_ResultsTally(void), Scenes_TallyPair(void), Scenes_CountAllTrophies(void), Scenes_ResultsWait(void), Scenes_ResultsLeave(void), Scenes_WinnerOpen(void), Scenes_WinnerRise(void), Scenes_WinnerFall(void), Scenes_TrophiesOpen(void), Scenes_TrophiesTeam(void), Scenes_TrophiesSingle(void), Scenes_TrophiesDraw(void), Scenes_SparkOpen(void), Scenes_SparkRun1(void), Scenes_SparkRun2(void), Scenes_SparkLast(void), Scenes_Panel1(void), Scenes_Panel2(void), Scenes_Panel3(void), Scenes_Panel4(void), Scenes_Accelerate(void),
    Scenes_TieOpen(void), Scenes_TieWait(void), Scenes_TieLeave(void), Scenes_TieBomber1(void), Scenes_TieBomber2(void), Scenes_TieBomber3(void), Scenes_TieBomber4(void), Scenes_TieBomberTurn(void), Scenes_TieBomberFly(void),
    Scenes_ContinueOpen(void), Scenes_ContinueChoose(void), Scenes_ContinueFade(void), Scenes_ContinueLeave(void), Scenes_ChoiceDraw(void), Scenes_ContinueTitle(void), Scenes_ContinueTitleWait(void), Scenes_ContinueAnswer(void), Scenes_ContinueRise(void),
    Scenes_ArrowAStart(void), Scenes_ArrowAShown(void), Scenes_ArrowBStart(void), Scenes_ArrowBShown(void), Scenes_PasswordDigitStep(void), Scenes_PasswordRedrawMove(void), Scenes_DrawPasswordDigits(void), Scenes_DrawDigitRow(void), Scenes_DrawPasswordCursor(void);
/* port/game/enemies.cpp, objects.cpp */
void Enemy_CellTaken(void), Enemy_UpdateGeneric(void), Enemy_ReadNeighbours(void), Enemy_PickRandomMove(void);
void Enemy_StartMove(void), Enemy_SetVelocity(void), Enemy_ContinueMove(void), Enemy_MoveStep(void);
void Enemy_FinishStep(void), Enemy_KeepToLane(void), Enemy_StopAtCentre(void), Object_NearCellCentre(void);
void Enemy_FlameCheck(void), Enemy_Hurt(void), Enemy_HurtStop(void), Enemy_HurtDone(void), Enemy_Dying(void);
void Enemy_TimerDone(void), Enemy_Die(void), Enemy_DeathAnimation(void), Enemy_DyingOver(void), Enemy_CommonTick(void);
void Enemy_AimAtPlayer(void), Enemy_StartLeg(void), Enemy_StartLegHorizontal(void), Enemy_StartLegVertical(void);
void Enemy_ChaseDetour(void), Enemy_ChaseLeg(void), Enemy_ChaseUpdate(void);
void Enemy_FaceHurtChase(void), Enemy_UpdateXRayChaser(void), Enemy_UpdateHurtChaser(void);
void Enemy_FaceChase(void), Enemy_ResetAI(void), Enemy_StartAttack(void), Enemy_NoteGfxCell(void), Enemy_SpawnBlast(void);
void Enemy_WaitAfterBlast(void), Enemy_AttackPiercing(void), Enemy_AttackPlain(void), Enemy_UpdateBlaster(void), Enemy_UpdateQuickBlaster(void);
void Enemy_FaceChaseKeepAction(void), Enemy_SpeedUpAfterHit(void), Enemy_UpdateQuickeningChaser(void);
void Enemy_LetGoOfPlayer(void), Enemy_StopPulling(void), Enemy_PullPlayer(void), Enemy_StartPulling(void);
void Enemy_ClaimPlayer(void), Enemy_LookToPull(void), Enemy_KeepPulling(void), Enemy_PullTick(void), Enemy_UpdatePuller(void);
void Enemy_SwitchWaysEven(void), Enemy_SwitchWaysOdd(void), Enemy_UpdateEvenSwitchChaser(void), Enemy_UpdateOddSwitchChaser(void);
void Enemy_WarmUp(void), Enemy_DashStep(void), Enemy_PickDashDirection(void), Enemy_UpdateDasher(void);
void Enemy_LurkPose(void), Enemy_LurkStep(void), Enemy_UpdateLurker(void); void Enemy_LayBlock(void), Enemy_UpdateBlockLayer(void);
void Enemy_TryPassOn(void), Enemy_PassStep(void), Enemy_PickPassDirection(void), Enemy_UpdateBlockPasser(void);
void Enemy_CatchPlayer(void), Enemy_LandPlayer(void), Enemy_ThrowPlayer(void), Enemy_UpdateJumpPad(void);
void Enemy_SetOffRow(void), Enemy_SetOffColumn(void), Enemy_LookToCharge(void), Enemy_WatchStep(void), Enemy_ChargeStep(void), Enemy_UpdateCharger(void);
void Enemy_StartLunge(void), Enemy_Strike(void), Enemy_LungeFrame(void), Enemy_LungeTick(void), Enemy_UpdateLunger(void);
void Enemy_SightRow(void), Enemy_SightColumn(void), Enemy_SightRowTarget(void), Enemy_SightColumnTarget(void), Enemy_SeesPlayer(void), Enemy_SeesPlayerXRay(void);
void Enemy_DropCarried(void), Enemy_CarriedTiles(void), Enemy_NoteCells(void), Enemy_HarmlessType(void), Enemy_OnPlayerCell(void), Enemy_PlayerContact(void), Enemy_Dispatch(void), Enemy_ObjectsUpdate(void);
/* port/game/player.cpp */
void Stage_TileAt(void), Stage_GfxIndexAt(void), Stage_CellCentre(void), Stage_FindTile(void), Stage_FindItem(void);
void Stage_FindGoldPanels(void), Stage_CheckGoldPanels(void), Stage_FindExitGate(void);
void Stage_TileLayersInit(void), Stage_ListC2Tiles(void), Stage_BuildCellMaps(void), Stage_DecodeCellRuns(void), Stage_DecodeRunsAt7C(void), Stage_UnpackRuns(void);
void Stage_CellBitmapsA(void), Stage_CellBitmapsB(void), Stage_ArenaShrinkGate(void), Stage_ArenaShrinkStep(void), Stage_RespawnAnimStep(void), Stage_RespawnPick(void), Stage_RespawnTick(void), Stage_CellNearObject(void);
/* The stage lookup as a value (port/game/stage.cpp): no scratch word left behind. */
typedef struct { uint16_t tile, cell; int carry; } StageTile;
StageTile Stage_TileUnder(uint16_t x, uint16_t y);
void Thrown_Scatter(void), Thrown_Debris(void);
void Player_BombButton(void), Player_HitCheck(void), Player_Die(void);
void Object_TileUpdate(void), Object_StopX(void), Object_StopY(void);
void Player_MotionUpdate(void), Player_SaveMotion(void), Player_ApplyInput(void);

/* --- WRAM --- */
#define TileMap          0x7FC000   /* 2 bytes per cell, rows $80 apart */
#define CellItems        0x7FD000   /* per cell; $0E = special (guess) */
#define BlastMap         0x7F8000   /* per cell, $FFFF = reached by a blast */
#define TileGfxMap       0x7FA000   /* per-cell graphics codes (guess) */
#define TileGfxMap2      0x7FB000
#define StageOriginX     0x7E5F01
#define StageOriginY     0x7E5EFB
#define GoldPanels       0x7E5B56   /* 8-byte entries: +0 state, +2 cell, +4 gfx */
#define Exit_PanelState  0x7E5D94
#define BlastStopped     0x7E5DAE
#define BlastHitSpecial  0x7E5E46
#define Player1          0x7E8000
#define PasswordDigits   0x7F0028   /* 4 digits, one per word */
#define PasswordResult   0x7F0030
#define PasswordIndex    0x001C6A
#define Lives            0x001C6C
#define ScoreHundreds    0x7E5DEE   /* score / 100 */
#define Exit_Blocked     0x7E5D70
#define ExitGateCell     0x7E5D72

/* Direct page (all hooks run with D = 0). */
#define dp_TileX     0x4A
#define dp_TileY     0x4C
#define dp_TileIndex 0x4E
#define dp_PlayerCell 0x5E

/* Player object (+$100 per player). */
enum { OBJ_STATE60 = 0x60, OBJ_CELL = 0xA8 };
/* Bomb object ($7F2000 + $100 * n). */
enum { BOMB_POS = 0x02, BOMB_RANGE = 0x07, BOMB_CELL = 0x0A };

/* --- carry/overflow bookkeeping for exact flag outputs --- */
static int fc, fv;

static void load_cv(void) { fc = GetFlag(FC); fv = GetFlag(FV); }
static void store_cv(void) { SetFlag(FC, fc); SetFlag(FV, fv); }

static uint16_t adc16(uint16_t a, uint16_t b, int carry)
{
    uint32_t r = (uint32_t)a + b + carry;
    fc = r > 0xFFFF;
    fv = (~(a ^ b) & (a ^ r) & 0x8000) != 0;
    return r;
}
static uint16_t sbc16(uint16_t a, uint16_t b, int carry) { return adc16(a, ~b, carry); }
/* cmp: carry = no borrow; returns the difference for N/Z. */
static uint16_t cmp16(uint16_t a, uint16_t b) { fc = a >= b; return a - b; }
static uint8_t cmp8(uint8_t a, uint8_t b) { fc = a >= b; return a - b; }

/* C1:4031  Runs the handler for the tile under player 1 (table C1:58DE,
 * 4 bytes per tile type), or only the exit check while +$60 is negative. */
static void PlayerTileHandler(void)
{
    Cpu *c = g_cpu;
    ram8_set(0x6A, 0x00);   /* [$6A] = player 1 object, as handlers expect */
    ram8_set(0x6B, 0x80);
    ram8_set(0x6C, 0x7E);
    SetM8(0);
    uint16_t cell = ram16(Player1 + OBJ_CELL);
    uint16_t type = PeekLong16(TileMap + cell) & 0x3F;
    c->y = OBJ_CELL;
    if (ram16(Player1 + OBJ_STATE60) & 0x8000) {
        c->x = cell;
        c->a = type;
        SetNZ16(cmp16(type, 9));
        SetFlag(FC, fc);
        if (type == 9) JumpLong(0xC141A8);   /* PlayerOnExitTile */
        else Ret_RTL();
        return;
    }
    uint32_t entry = 0xC158DE + type * 4;
    uint8_t lo = PeekLong8(entry), hi = PeekLong8(entry + 1), bank = PeekLong8(entry + 2);
    ram8_set(0x7F, lo);
    ram8_set(0x80, hi);
    ram8_set(0x81, bank);
    c->x = type * 4 + 2;
    c->a = bank;
    SetNZ8(bank);
    SetFlag(FC, 0);
    JumpLong((uint32_t)bank << 16 | hi << 8 | lo);   /* jml [$7F] */
}

/* --- multiply helpers and the RNG --- */

/* C0:0D20  $44 = $40 * $42 (low 16 bits), shift-and-add from the top bit of
 * $40; leaves $40 = 0, Y = 0 and A = the last partial sum. */
static void Mul16x16_core(void)
{
    uint16_t acc = ram16(0x44), m = ram16(0x40), k = ram16(0x42);
    for (int i = 0; i < 16; i++) {
        acc <<= 1;
        fc = m >> 15;
        m <<= 1;
        if (fc) g_cpu->a = acc = adc16(k, acc, 0);
    }
    ram16_set(0x44, acc);
    ram16_set(0x40, m);
    g_cpu->y = 0;
    SetNZ16(0);
}

static void Mul16x16(void)
{
    load_cv();
    Mul16x16_core();
    store_cv();
    Ret_RTL();
}

/* C0:0D02  $40:$44 = (high byte of $D8) * $42, MSB first; $D8 <<= 8. */
static void Mul8x16_core(void)
{
    uint16_t lo = 0, hi = 0, d8 = ram16(0xD8), k = ram16(0x42);
    for (int i = 0; i < 8; i++) {
        hi = hi << 1 | lo >> 15;
        lo <<= 1;
        fc = d8 >> 15;
        d8 <<= 1;
        if (fc) {
            g_cpu->a = lo = adc16(k, lo, 0);
            if (fc) hi++;
        }
    }
    ram16_set(0x44, lo);
    ram16_set(0x40, hi);
    ram16_set(0xD8, d8);
    g_cpu->y = 0;
    SetNZ16(0);
}

static void Mul8x16(void)
{
    load_cv();
    Mul8x16_core();
    store_cv();
    Ret_RTL();
}

/* C0:0CDF  Random: seed $D6 = ($D6 | 1) * $383; returns in A (and $40)
 * the high word of (low byte of X) * seed. Callers pass the old seed in X. */
static void Random(void)
{
    Cpu *c = g_cpu;
    load_cv();
    SetM8(0);
    ram16_set(0x40, ram16(0xD6) | 1);
    ram16_set(0x42, 0x0383);
    c->a = 0x0383;
    Mul16x16_core();
    uint16_t seed = ram16(0x44);
    ram16_set(0x42, seed);
    ram16_set(0xD6, seed);
    ram16_set(0xD8, (uint16_t)(c->x >> 8 | c->x << 8));
    Mul8x16_core();
    c->a = ram16(0x40);
    SetNZ16(c->a);
    store_cv();
    Ret_RTL();
}



/* --- password --- */

/* --- object sprites ---
 * [$6A] = object, [$79] = sprite piece {dx, dy, tile, attr, ...}. Object
 * fields: +$80 OAM slot, +$82/+$84 screen x/y, +$86 tile + attr (word),
 * +$88 added to the attr byte, +$06 palette (bits 1-3 of attr) unless
 * negative, +$04 bit 6 = hidden, +$52 bit 4 (with scene $1A&$0F = 7) and
 * scene group $40 force priority bits. */
#define OamBuffer 0x7E2200      /* 4 bytes per slot */
#define OamHigh   0x7E2400      /* 2 bits per slot */

static uint32_t dp_ptr(uint8_t dp) { return ram16(dp) | (uint32_t)ram8(dp + 2) << 16; }
static uint8_t ind8(uint8_t dp, uint16_t y) { return PeekLong8(dp_ptr(dp) + y); }
static uint16_t ind16(uint8_t dp, uint16_t y) { return PeekLong16(dp_ptr(dp) + y); }
static void ind8_set(uint8_t dp, uint16_t y, uint8_t v) { WriteLong8(dp_ptr(dp) + y, v); }
static void ind16_set(uint8_t dp, uint16_t y, uint16_t v) { WriteLong16(dp_ptr(dp) + y, v); }

/* Register-exact helpers: lda [$6A],y (16-bit) and the 8-bit forms. */
static uint16_t xl16(uint16_t y)
{
    g_cpu->y = y;
    g_cpu->a = ind16(0x6A, y);
    SetNZ16(g_cpu->a);
    return g_cpu->a;
}
/* ldy #y; sep #$20; lda [$6A],y: low byte of A, 8-bit N/Z (M left as is). */
static uint8_t xl8(uint16_t y)
{
    uint8_t v = ind8(0x6A, y);
    g_cpu->y = y;
    g_cpu->a = (g_cpu->a & 0xFF00) | v;
    SetNZ8(v);
    return v;
}
static void xbit(uint16_t v, uint16_t m) { SetFlag(FZ, !(v & m)); }
static void xlda(uint16_t v) { g_cpu->a = v; SetNZ16(v); }
static void xldx(uint16_t v) { g_cpu->x = v; SetNZ16(v); }
static void xcmp(uint16_t a, uint16_t b) { SetNZ16(cmp16(a, b)); SetFlag(FC, fc); }


/* C0:A077  Screen position = object x/y + the piece's signed dx/dy. Leaves
 * $4E = dy (word), A = y, Y = $84, C/V from the add, N/Z from Y. */
static void SpritePieceOffset_core(void)
{
    Cpu *c = g_cpu;
    uint16_t dx = (int8_t)ind8(0x79, 0);
    ram16_set(0x4E, dx);
    ind16_set(0x6A, 0x82, adc16(ind16(0x6A, 0x10), dx, 0));
    uint16_t dy = (int8_t)ind8(0x79, 1);
    ram16_set(0x4E, dy);
    c->a = adc16(ind16(0x6A, 0x18), dy, 0);
    ind16_set(0x6A, 0x84, c->a);
    c->y = 0x84;
    SetNZ16(c->y);   /* ldy #$0084 is the last flag setter */
}

static void SpritePieceOffset(void)
{
    load_cv();
    SpritePieceOffset_core();
    store_cv();
    Ret_RTL();
}

/* C0:9FFB  Priority bits $30 into attr (+$86) in scene group $40, or in
 * scene type 7 while +$52 bit 4 is set. Not while $B9 is negative. */
static void SpritePriority_core(void)
{
    Cpu *c = g_cpu;
    c->a = ram16(0xB9);
    if (c->a & 0x8000) { SetNZ16(c->a); return; }
    uint16_t a = ram16(0x1A) & 0xF0;
    if (a != 0x40) {
        uint16_t t = ram16(0x1A) & 0x0F;
        if (t != 7) { c->a = t; SetNZ16(cmp16(t, 7)); return; }
        fc = 1;
        c->y = 0x52;
        c->a = ind16(0x6A, 0x52);
        if (!(c->a & 0x10)) { SetFlag(FN, c->a & 0x8000); SetFlag(FZ, 1); return; }
    } else {
        fc = 1;
        c->a = a;
    }
    c->y = 0x86;
    uint8_t v = ind8(0x6A, 0x86) | 0x30;
    ind8_set(0x6A, 0x86, v);
    c->a = (c->a & 0xFF00) | v;
    SetNZ8(v);
}

static void SpritePriority(void)
{
    load_cv();
    SpritePriority_core();
    SetFlag(FC, fc);
    Ret_RTL();
}

/* C0:A02D  Tile (+$86) and attr (+$87) from the piece, palette from +$06. */
static void SpritePieceAttr_core(void)
{
    Cpu *c = g_cpu;
    uint8_t tile = ind8(0x79, 2);
    ram8_set(0x4E, tile);
    c->y = 0x86;
    ind8_set(0x6A, 0x86, (ind8(0x79, 3) & 1) | tile);
    SpritePriority_core();
    c->y = 0x87;
    ind8_set(0x6A, 0x87, ind8(0x79, 4));
    c->y = 6;
    uint16_t pal = ind16(0x6A, 6);
    if (pal & 0x8000) { c->a = pal; SetNZ16(pal); return; }
    uint8_t shifted = (uint8_t)(pal << 1);
    fc = (pal >> 7) & 1;
    ram8_set(0x4E, shifted);
    c->y = 0x86;
    uint8_t v = (ind8(0x6A, 0x86) & 0xF1) | shifted;
    ind8_set(0x6A, 0x86, v);
    c->a = (pal & 0xFF00) | v;
    SetNZ8(v);
}

static void SpritePieceAttr(void)
{
    load_cv();
    SpritePieceAttr_core();
    SetFlag(FC, fc);
    Ret_RTL();
}

/* C0:A0B8  The slot's two OAM high-table bits: bit 0 = x bit 8 (+$82 bit 8),
 * bit 1 = size (piece attr bit 7), shifted into place in $7E2400 using the
 * mask table at C5:FBEB. Returns with A/X/Y 16-bit. */
static void SpriteHighBits_core(void)
{
    Cpu *c = g_cpu;
    uint8_t bits = 0;
    if (ind16(0x6A, 0x82) & 0x100) bits |= 1;
    if (ind8(0x79, 3) & 0x80) bits |= 2;
    uint16_t slot = ind16(0x6A, 0x80);
    ram16_set(0x48, slot);
    uint16_t a16 = slot >> 2;
    uint8_t xi = a16 & 0xFF;
    uint8_t old = ram8(OamHigh + xi);
    ram8_set(0x40, old);
    uint8_t sub = slot & 3;
    uint8_t mask = PeekLong8(0xC5FBEB + sub);
    ram8_set(0x44, mask);
    for (int i = 0; i < sub * 2; i++) bits <<= 1;
    ram16_set(0x46, bits);
    ram8_set(0x42, 0);
    uint8_t v = (old & mask) | bits;
    uint8_t lo = slot & 0xFF;
    fc = (lo >> 1) & 1;
    xi = lo >> 2;
    ram8_set(OamHigh + xi, v);
    c->x = xi;
    c->y = v;
    c->a = (a16 & 0xFF00) | v;
    SetNZ8(v);
    SetM8(0);
    SetX8(0);
}

static void SpriteHighBits(void)
{
    load_cv();
    SpriteHighBits_core();
    SetFlag(FC, fc);
    Ret_RTL();
}

/* C1:4E1E  Builds an object's OAM entry from its current sprite piece. */
static void DrawObjectSprite(void)
{
    Cpu *c = g_cpu;
    load_cv();
    SpritePieceOffset_core();
    int v_offset = fv;
    SpritePieceAttr_core();
    SpriteHighBits_core();
    uint16_t slot = ind16(0x6A, 0x80);
    uint16_t x = slot << 2;
    c->x = x;
    c->y = 4;
    uint16_t flags = ind16(0x6A, 4);
    if (flags & 0x40) {             /* hidden */
        c->a = flags;
        SetFlag(FN, flags & 0x8000);
        SetFlag(FZ, 0);
        SetFlag(FC, (slot >> 14) & 1);
        SetFlag(FV, v_offset);
        Ret_RTL();
        return;
    }
    uint16_t tw = ind16(0x6A, 0x86);
    uint16_t sum = adc16((uint16_t)(tw << 8 | tw >> 8), ind16(0x6A, 0x88), 0);
    uint16_t nw = sum << 8 | sum >> 8;
    ind16_set(0x6A, 0x86, nw);
    WriteLong8(OamBuffer + x, ind8(0x6A, 0x82));
    WriteLong8(OamBuffer + x + 1, ind8(0x6A, 0x84));
    WriteLong8(OamBuffer + x + 2, nw >> 8);
    WriteLong8(OamBuffer + x + 3, nw & 0xFF);
    c->x = x + 3;
    c->y = 0x86;
    c->a = nw;
    SetNZ8(nw & 0xFF);
    store_cv();
    Ret_RTL();
}

/* --- map scans (stage setup) --- */

/* --- enemies --- */

/* C0:A570  Object [$6A] flashing (+4 bit 5): +$B9 counts down ($FF = no
 * limit); while it runs, palette +6 toggles between 7 and +$2A on even
 * frames; at 0 the palette is restored and the flag cleared. */
static void ObjFlashTick(void)
{
    Cpu *c = g_cpu;
    load_cv();
    c->y = 4;
    uint16_t f = ind16(0x6A, 4);
    if (!(f & 0x20)) { c->a = f; SetFlag(FN, f & 0x8000); SetFlag(FZ, 1); SetM8(0); Ret_RTL(); return; }
    c->y = 0xB9;
    uint8_t t = ind8(0x6A, 0xB9);
    cmp8(t, 0xFF);
    int restore = 0;
    if (t != 0xFF) {
        if (--t == 0) restore = 1;
        else ind8_set(0x6A, 0xB9, t);
    }
    SetM8(0);
    if (restore) {
        ind16_set(0x6A, 6, ind16(0x6A, 0x2A));
        c->y = 4;
        c->a = ind16(0x6A, 4) & 0xFFDF;
        ind16_set(0x6A, 4, c->a);
        SetNZ16(c->a);
        store_cv();
        Ret_RTL();
        return;
    }
    c->a = ram16(0x32);
    if (c->a & 1) { SetFlag(FN, c->a & 0x8000); SetFlag(FZ, 0); store_cv(); Ret_RTL(); return; }
    uint16_t pal = ind16(0x6A, 6);
    cmp16(pal, 7);
    c->a = pal == 7 ? ind16(0x6A, 0x2A) : 7;
    c->y = 6;
    ind16_set(0x6A, 6, c->a);
    SetNZ16(c->y);   /* the last flag setter is ldy #$0006 */
    store_cv();
    Ret_RTL();
}

/* C1:1E6F  Enemy [$82] gets stunned unless already (+$BE bit 0 / negative)
 * or +$D0 & $0F: state reset, motion cleared, flashing without limit. */
static void EnemyStun(void)
{
    Cpu *c = g_cpu;
    c->y = 0xBE;
    uint16_t be = ind16(0x82, 0xBE);
    c->a = be;
    SetNZ16(be);
    if (be & 0x8000) { Ret_RTL(); return; }
    if (be & 1) { SetFlag(FZ, 0); Ret_RTL(); return; }
    c->y = 0xD0;
    c->a = ind16(0x82, 0xD0) & 0x0F;
    if (c->a) { SetNZ16(c->a); Ret_RTL(); return; }
    ind16_set(0x82, 0xBE, ind16(0x82, 0xBE) | 1);
    ind16_set(0x82, 0x50, 0);
    ind16_set(0x82, 0x6A, 4);
    ind16_set(0x82, 0x0C, 0);
    ind16_set(0x82, 0x68, (ind16(0x82, 0x68) & 0x7FFF) | 1);
    ind16_set(0x82, 0x14, 0);
    ind16_set(0x82, 0x16, 0);
    ind16_set(0x82, 0x1C, 0);
    ind16_set(0x82, 0x1E, 0);
    uint16_t f = ind16(0x82, 4) | 0x20;
    ind16_set(0x82, 4, f);
    ind8_set(0x82, 0xB9, 0xFF);
    c->y = 0xB9;
    c->a = (f & 0xFF00) | 0xFF;
    SetNZ8(0xFF);
    SetM8(0);
    Ret_RTL();
}

/* C1:1EE2  Enemy [$82] takes a hit (unless +$43 & $7F = $7F, or types
 * $A4/$A6 while +$50 is set): C1:1F41, then hit points +$43 down; at 0 it
 * is marked dying (+$68 bit 1) and flashes. */
static void EnemyHit(void)
{
    Cpu *c = g_cpu;
    load_cv();
    c->y = 0x43;
    uint16_t hp = ind8(0x82, 0x43) & 0x7F;
    if (hp == 0x7F) {
        c->a = 0x7F;
        SetNZ16(0);
        SetFlag(FC, 1);
        SetM8(0);
        Ret_RTL();
        return;
    }
    c->y = 0x7E;
    uint16_t type = ind16(0x82, 0x7E);
    c->a = type;
    if (type == 0xA4 || type == 0xA6) {
        fc = 1;
        c->y = 0x50;
        c->a = ind16(0x82, 0x50);
        if (c->a) { SetNZ16(c->a); store_cv(); SetM8(0); Ret_RTL(); return; }
    } else {
        cmp16(type, 0xA6);
    }
    SetNZ16(c->a);
    store_cv();
    SetM8(0);
    CallLong(0xC11F41);
    c->y = 0x43;
    uint8_t v = ind8(0x82, 0x43);
    if (v && --v) {
        ind8_set(0x82, 0x43, v);
        c->a = (c->a & 0xFF00) | v;
        SetNZ8(v);
        SetM8(0);
        Ret_RTL();
        return;
    }
    SetM8(0);
    ind16_set(0x82, 0x68, ind16(0x82, 0x68) | 2);
    uint16_t f = ind16(0x82, 4) | 0x20;
    ind16_set(0x82, 4, f);
    ind8_set(0x82, 0xB9, 0xFF);
    c->y = 0xB9;
    c->a = (f & 0xFF00) | 0xFF;
    SetNZ8(0xFF);
    Ret_RTL();
}


/* --- stage timer and score display ---
 * $7E5E10/$5E12 = minutes/seconds; $5E14 = frame counter for a second ($40
 * logic frames); $5E16..$5E1E = decimal digits scratch (10000s..1s);
 * $5E04/06/08 = timer digits m, s tens, s ones and $5E0A.. their gfx codes;
 * $5DF0..$5DF8 = score digits and $5DFA.. their gfx codes (word table at
 * C5:D432 per digit). */
#define TimerMinutes 0x7E5E10
#define TimerSeconds 0x7E5E12

/* C1:1CA3  Decimal digits of A by repeated subtraction. Leaves A = the
 * last remainder (the ones digit) with N/Z of it, and C/V of the last sbc. */
static void DigitSplit(uint16_t v)
{
    static const uint16_t kPow[4] = { 10000, 1000, 100, 10 };
    int c = 1, ov = 0;
    ram16_set(0x40, v);
    for (int i = 0; i < 5; i++) ram16_set(0x7E5E16 + 2 * i, 0);
    for (int i = 0; i < 4; i++) {
        for (;;) {
            uint16_t r = sbc16(ram16(0x40), kPow[i], 1);
            c = fc; ov = fv;
            if (r & 0x8000) break;
            ram16_set(0x40, r);
            ram16_set(0x7E5E16 + 2 * i, ram16(0x7E5E16 + 2 * i) + 1);
        }
    }
    ram16_set(0x7E5E1E, ram16(0x40));
    g_cpu->a = ram16(0x40);
    SetNZ16(g_cpu->a);
    SetFlag(FC, c); SetFlag(FV, ov);
}

static uint16_t digit_gfx(uint16_t d) { return PeekLong16(0xC5D432 + (uint16_t)(d << 1)); }

/* Tail of the digit-graphics loads: asl A; tax; lda $C5D432,x. */
static void digit_tail(uint16_t d)
{
    g_cpu->x = (uint16_t)(d << 1);
    g_cpu->a = digit_gfx(d);
    SetNZ16(g_cpu->a);
    SetFlag(FC, d & 0x8000);
}

/* C1:1BA3  Score digits and their graphics. */
static void ScoreDigits(void)
{
    DigitSplit(ram16(ScoreHundreds));
    for (int i = 0; i < 5; i++) ram16_set(0x7E5DF0 + 2 * i, ram16(0x7E5E16 + 2 * i));
    for (int i = 0; i < 5; i++) ram16_set(0x7E5DFA + 2 * i, digit_gfx(ram16(0x7E5DF0 + 2 * i)));
    digit_tail(ram16(0x7E5DF8));
    Ret_RTL();
}

/* C1:1C1A  Stage timer: unless stopped ($5E20 < 0, or $5C54 >= $0A / = 4
 * outside play), one second per $40 frames; at 0:00 $5C56 = 0 (time up). */
static void StageTimer(void)
{
    Cpu *c = g_cpu;
    c->a = ram16(0x7E5E20);
    SetNZ16(c->a);
    if (c->a & 0x8000) { Ret_RTL(); return; }
    uint16_t mode = ram16(0x7E5C54);
    c->a = mode;
    if (ram16(0xB9) & 0x8000) {
        SetNZ16(cmp16(mode, 4)); SetFlag(FC, fc);
        if (mode == 4) { Ret_RTL(); return; }
    } else {
        SetNZ16(cmp16(mode, 0x0A)); SetFlag(FC, fc);
        if (mode >= 0x0A) { Ret_RTL(); return; }
    }
    uint16_t t = ram16(0x7E5E14);
    c->a = t;
    SetNZ16(cmp16(t, 0x40)); SetFlag(FC, fc);
    if (t != 0x40) {
        ram16_set(0x7E5E14, t + 1);
        c->a = t + 1; SetNZ16(c->a);
        Ret_RTL(); return;
    }
    ram16_set(0x7E5E14, 0);
    uint16_t sec = ram16(TimerSeconds) - 1;
    if (!(sec & 0x8000)) ram16_set(TimerSeconds, sec);
    else if (ram16(TimerMinutes)) {
        ram16_set(TimerMinutes, ram16(TimerMinutes) - 1);
        ram16_set(TimerSeconds, 59);
    } else ram16_set(0x7E5C56, 0);
    DigitSplit(ram16(TimerSeconds));
    ram16_set(0x7E5E04, ram16(TimerMinutes));
    ram16_set(0x7E5E06, ram16(0x7E5E1C));
    ram16_set(0x7E5E08, ram16(0x7E5E1E));
    for (int i = 0; i < 3; i++) ram16_set(0x7E5E0A + 2 * i, digit_gfx(ram16(0x7E5E04 + 2 * i)));
    digit_tail(ram16(0x7E5E08));
    Ret_RTL();
}


/* --- input ---
 * $C3/$C4 pad 1 ($C3 word), $C5-$C8 pads 2-4 low/high, $CD-$CF pad present
 * bits, $C9/$CB multitap pads 3/4 serial, $D0/$D1 their present bits, $C2
 * multitap flags ($80 port 1, $40 port 2). Player +$6E = filtered pad. */

/* C0:1797  Reads the auto-joypad registers and the multitap serial lines.
 * Saves/restores P; returns A = $0080, X = X & $FF, Y = 0. */
static void ReadJoypads_core(void)
{
    Cpu *c = g_cpu;
    ram8_set(0xC2, 0);
    while (ReadLong8(0x4212) & 1) {}
    ram8_set(0xC4, ReadLong8(0x4219));
    uint8_t p1 = ReadLong8(0x4218);
    ram8_set(0xC3, p1);
    ram8_set(0xCD, (uint8_t)((p1 & 0x0F) << 1 | (ReadLong8(0x4016) & 1)));
    ram8_set(0xC6, ReadLong8(0x421B));
    uint8_t p2 = ReadLong8(0x421A);
    ram8_set(0xC5, p2);
    uint8_t ce = p2 & 0x0F;
    ram8_set(0xC8, ReadLong8(0x421F));
    uint8_t p4 = ReadLong8(0x421E);
    ram8_set(0xC7, p4);
    uint8_t cf = p4 & 0x0F;
    uint8_t v = ReadLong8(0x4017);
    ram8_set(0xCE, (uint8_t)(ce << 1 | (v & 1)));
    ram8_set(0xCF, (uint8_t)(cf << 1 | (v >> 1 & 1)));
    WriteLong8(0x4201, 0);
    uint16_t c9 = ram16(0xC9), cb = ram16(0xCB);
    for (int i = 0; i < 16; i++) {
        v = ReadLong8(0x4017);
        c9 = c9 << 1 | (v & 1);
        cb = cb << 1 | (v >> 1 & 1);
    }
    ram16_set(0xC9, c9);
    ram16_set(0xCB, cb);
    v = ReadLong8(0x4017);
    ram8_set(0xD0, (uint8_t)((c9 & 0x0F) << 1 | (v & 1)));
    ram8_set(0xD1, (uint8_t)((cb & 0x0F) << 1 | (v >> 1 & 1)));
    WriteLong8(0x4201, 0x80);
    c->a = 0x0080;
    c->x &= 0xFF;
    c->y = 0;
}

static void ReadJoypads(void) { ReadJoypads_core(); Ret_RTL(); }

/* C0:1862  Multitap detection: strobes the pads and reads 16 bits of the
 * data-2 lines of both ports; all 1s then not = a tap. Saves/restores P. */
static void MultitapCheck_core(void)
{
    Cpu *c = g_cpu;
    ram8_set(0xC2, 0);
    while (ReadLong8(0x4212) & 1) {}
    WriteLong8(0x4016, 0);
    WriteLong8(0x4016, 1);
    uint8_t d3 = ram8(0xD3), d5 = ram8(0xD5), d2 = ram8(0xD2), d4 = ram8(0xD4);
    for (int i = 0; i < 8; i++) {
        d3 = (uint8_t)(d3 << 1 | (ReadLong8(0x4016) >> 1 & 1));
        d5 = (uint8_t)(d5 << 1 | (ReadLong8(0x4017) >> 1 & 1));
    }
    WriteLong8(0x4016, 0);
    for (int i = 0; i < 8; i++) {
        d2 = (uint8_t)(d2 << 1 | (ReadLong8(0x4016) >> 1 & 1));
        d4 = (uint8_t)(d4 << 1 | (ReadLong8(0x4017) >> 1 & 1));
    }
    ram8_set(0xD3, d3); ram8_set(0xD5, d5); ram8_set(0xD2, d2); ram8_set(0xD4, d4);
    uint8_t a;
    if (d3 == 0xFF && d2 != 0xFF) ram8_set(0xC2, 0x80);
    if (d5 != 0xFF) a = d5;
    else if (d4 == 0xFF) a = d4;
    else { a = 0x40 | ram8(0xC2); ram8_set(0xC2, a); }
    c->a = (c->a & 0xFF00) | a;
    c->x = 0;
    c->y &= 0xFF;
}

static void MultitapCheck(void) { MultitapCheck_core(); Ret_RTL(); }

/* C0:1625  Player 1's pad (when it can move and pad 1 alone is plugged in)
 * minus opposite directions held together -> $C3 and +$6E. */
static void FilterPlayer1Pad_core(void)
{
    Cpu *c = g_cpu;
    uint16_t v;
    if ((v = ram16(Player1)) & 0x0800) { c->a = v; SetFlag(FN, v & 0x8000); SetFlag(FZ, 0); return; }
    if ((v = ram16(Player1 + 4)) & 1) { c->a = v; SetFlag(FN, v & 0x8000); SetFlag(FZ, 0); return; }
    if ((v = ram16(Player1 + 0x52)) & 1) { c->a = v; SetFlag(FN, v & 0x8000); SetFlag(FZ, 0); return; }
    uint8_t cd = ram8(0xCD) & 0x1F;
    if (cd != 1) {
        c->a = (v & 0xFF00) | cd;
        SetNZ8(cmp8(cd, 1));
        SetFlag(FC, fc);
        return;
    }
    uint16_t pad = ram16(0xC3);
    ram16_set(0x40, pad);
    if ((pad & 0x0300) == 0x0300) pad &= 0xFCFF;   /* left + right */
    ram16_set(0x40, pad);
    cmp16(pad & 0x0C00, 0x0C00);
    if (fc) pad &= 0xF3FF;                         /* up + down */
    ram16_set(0x40, pad);
    ram16_set(0xC3, pad);
    ram16_set(Player1 + 0x6E, pad);
    c->a = pad;
    SetNZ16(pad);
    SetFlag(FC, fc);
}

static void FilterPlayer1Pad(void) { FilterPlayer1Pad_core(); SetM8(0); Ret_RTL(); }

/* C0:1602  Per-frame input: pads, multitap, CC:96BB (a scripted pad value
 * from $1C76 while $1000 is set), player 1 filter; players 2-4 in battle
 * mode ($B9 < 0: C0:167C/16D3/172A). */
static void InputUpdate(void)
{
    Cpu *c = g_cpu;
    uint8_t p = c->p;
    ReadJoypads_core();
    c->p = p;
    MultitapCheck_core();
    c->p = p;
    SetM8(0);
    c->a = ram16(0x001000);
    if (c->a) {
        uint16_t sc = ram16(0x001C76);
        c->a = sc;
        if (sc) {
            ram16_set(0xC3, sc & 0xFFF0);
            c->a = 0;
            ram16_set(0x001C76, 0);
        }
    }
    SetX8(0);
    FilterPlayer1Pad_core();
    SetM8(0);
    c->a = ram16(0xB9);
    SetNZ16(c->a);
    if (c->a & 0x8000) {
        CallLong(0xC0167C);
        CallLong(0xC016D3);
        CallLong(0xC0172A);
    }
    Ret_RTL();
}


/* --- exit --- */

/* C1:41A8  Player [$6A] on the open gate: if it may leave (not already
 * leaving or locked, C1:9BFB agrees, exit not blocked, all panels done),
 * starts the stage-clear sequence. */
static void PlayerOnExitTile(void)
{
    Cpu *c = g_cpu;
    c->y = 2;
    c->a = ind16(0x6A, 2);
    SetNZ16(c->a);
    if (c->a & 0xC000) { SetFlag(FZ, 0); Ret_RTL(); return; }
    SetFlag(FZ, 1);
    c->y = 0x52;
    c->a = ind16(0x6A, 0x52);
    SetNZ16(c->a);
    SetFlag(FZ, !(c->a & 1));
    if (c->a & 1) { Ret_RTL(); return; }
    c->a = 4;
    ram16_set(0x52, 4);
    SetNZ16(4);
    CallLong(0xC19BFB);
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    c->a = ram16(Exit_Blocked);
    SetNZ16(c->a);
    if (c->a & 0x8000) { Ret_RTL(); return; }
    c->a = ram16(Exit_PanelState);
    SetNZ16(c->a);
    if (!(c->a & 0x8000)) { Ret_RTL(); return; }
    c->y = 2;
    c->a = ind16(0x6A, 2) | 0xC000;
    ind16_set(0x6A, 2, c->a);
    c->a = 0x100;
    ram16_set(0x7E5E5C, 0x100);
    SetNZ16(0x100);
    CallLong(0xC08D52);
    CallLong(0xC08D3A);
    CallLong(0xC163E8);
    c->a = ram16(0x7E8060);
    SetNZ16(c->a);
    if (!(c->a & 0x8000)) {
        ram16_set(0x7E8050, 0x0004);
        ram16_set(0x7E8052, 0x0801);
        ram16_set(0x7E806A, 0x0012);
        ram16_set(0x7E800E, (ram16(0x7E800E) | 0x3000) & 0x3FFF);
        c->a = 0x0FFF;
        ram16_set(0x7E800C, 0x0FFF);
        SetNZ16(0x0FFF);
    }
    ram16_set(0x7E5E20, 0x8000);
    uint16_t scene = ram16(0x1A) & 0x0F;
    load_cv();
    cmp16(scene, 6);
    c->a = scene;
    SetNZ16(scene - 6);
    if (fc) {
        ram8_set(0x70, 0x73);
        ram8_set(0x71, 0xA2);
        ram8_set(0x72, 0xC3);
        c->a = (scene & 0xFF00) | 0xC3;
        SetNZ8(0xC3);
        store_cv();
        CallLong(0xC3A385);
        SetM8(0);
    } else store_cv();
    c->a = 2;
    ram16_set(0x40, 2);
    ram16_set(0x42, 0);
    SetNZ16(2);
    CallLong(0xC3A4B5);
    c->a = 0xFFFF;
    ram16_set(0x7E5E38, 0xFFFF);
    ram16_set(0x7E5E3A, 0xFFFF);
    SetNZ16(0xFFFF);
    Ret_RTL();
}

/* --- bombs ---
 * Bomb objects ($7F2000 + $100 * n), [$6A] while updated: +$00 state (bit 14
 * exploding, 12 frozen?, 11 alt anim, 7/6/0 fuse control, 5 no tile, 0-4 anim
 * set), +$02 gfx index, +$04 fuse, +$07 range, +$08/+$09 anim timer/frame,
 * +$0A cell, +$0C attr. BombList ($7E2960): live bombs, $FFFF-terminated. */
#define BombList 0x7E2960






















/* --- bomb button --- */








/* --- frame drivers --- */

/* C0:FCA4  The normal-game stage loop, from the exit of its NMI wait (the
 * wait itself, C0:FC95-FCA2, stays in asm so frame boundaries are where
 * they were): one frame of game logic as a list of calls (ported routines
 * run natively through their hooks), then on to the next wait, or C0:FD42
 * when the stage ends. */
static const uint32_t kStageFrameCalls[] = {   /* jsl at C0:FCBD + 4 n */
    0xC00C36, 0xC1368C, 0xC00000, 0xC0D8E8, 0xC01602 /* InputUpdate */,
    0xC13CE7, 0xC152C5, 0xC10F10, 0xCCEAC4, 0xC0DCB4,
    0xC0E0AA /* BombsUpdate */, 0xC0DA42, 0xC00617, 0xC005EA, 0xC1334B,
    0xC1232C, 0xC11C1A /* StageTimer */, 0xC11BA3 /* ScoreDigits */,
    0xC10971, 0xC137EF, 0xC00CAA, 0xC15B3E,
};

static uint16_t Pull16(void) { uint16_t lo = Pull8(); return lo | Pull8() << 8; }

#define NCALLS(t) (sizeof t / sizeof *t)

/* Continuation entries: C0:FCA4 (after the wait), C0:FCC1 + 4 i (after
 * call i), C0:FD31, C0:FD3E. */
static void StageFrame(void)
{
    Cpu *c = g_cpu;
    uint32_t e = g_entry_pc;
    unsigned i = 0;
    if (e == 0xC0FD31) goto after_363e;
    if (e == 0xC0FD3E) goto after_bd;
    if (e != 0xC0FCA4) i = (e - 0xC0FCC1) / 4 + 1;
    else {
        if (--c->x) { SetNZ16(c->x); JumpLong(0xC0FC9C); return; }   /* dex / bne */
        c->a = Pull16();
        c->x = Pull16();
        ram16_set(0x16, 0);                 /* LogicDone */
        c->a = 0;
        SetNZ16(0);
    }
    for (; i < NCALLS(kStageFrameCalls); i++)
        if (!CallLongC(kStageFrameCalls[i], 0xC0FCC1 + 4 * i)) return;
    {
        uint16_t want = ram16(0x7E5D42), stage = ram16(0x1A);
        if (want != stage) {            /* stage change requested */
            SetFlag(FC, want >= stage);
            ram16_set(0x1A, want - 1);
            c->a = ram16(0x7E8002) | 0x4000;
            ram16_set(0x7E8002, c->a);
            SetNZ16(c->a);
            JumpLong(0xC0FD42);
            return;
        }
    }
    if (!CallLongC(0xC1363E, 0xC0FD31)) return;
after_363e:
    ram16_set(0x16, ram16(0x16) + 1);
    c->a = ram16(0xB9);
    SetFlag(FN, c->a & 0x8000);
    if (c->a & 0x4000) { SetFlag(FZ, 0); JumpLong(0xC0FD42); return; }
    if (!CallLongC(0xC100BD, 0xC0FD3E)) return;
after_bd:
    JumpLong(0xC0FC95);
}

/* C0:FB20  The other stage loop (C0:FB11; used where the gold-panel/exit
 * logic of C0:FC95 is not), from the exit of its NMI wait: its jsl list,
 * then the next wait, or C0:FBA6 when the stage ends ($B9 bit 14 and $BE
 * clear). */
static const uint32_t kStageFrameBCalls[] = {  /* jsl at C0:FB39 + 4 n */
    0xC00C36, 0xC00000, 0xC01602 /* InputUpdate */, 0xC0D8E8, 0xC10C3C,
    0xC0D843, 0xC036E6, 0xC01E1D, 0xC10CAF, 0xC0DCB4,
    0xC0E0AA /* BombsUpdate */, 0xC0E076, 0xC0DA42, 0xC00617, 0xC005EA,
    0xC1334B, 0xC09615, 0xC11C1A /* StageTimer */, 0xC10971, 0xC00CAA,
    0xC00A38,
};

/* Continuation entries: C0:FB20, C0:FB3D + 4 i, C0:FB9A. */
static void StageFrameB(void)
{
    Cpu *c = g_cpu;
    uint32_t e = g_entry_pc;
    unsigned i = 0;
    if (e == 0xC0FB9A) goto after_bd;
    if (e != 0xC0FB20) i = (e - 0xC0FB3D) / 4 + 1;
    else {
        if (--c->x) { SetNZ16(c->x); JumpLong(0xC0FB18); return; }
        c->a = Pull16();
        c->x = Pull16();
        ram16_set(0x16, 0);
        c->a = 0;
        SetNZ16(0);
    }
    for (; i < NCALLS(kStageFrameBCalls); i++)
        if (!CallLongC(kStageFrameBCalls[i], 0xC0FB3D + 4 * i)) return;
    ram16_set(0x16, ram16(0x16) + 1);
    c->a = ram16(0xB9);
    if (c->a & 0x4000) {
        c->a = ram16(0xBE);
        SetNZ16(c->a);
        JumpLong(c->a ? 0xC0FB11 : 0xC0FBA6);
        return;
    }
    SetFlag(FN, c->a & 0x8000);
    SetFlag(FZ, 1);
    if (!CallLongC(0xC100BD, 0xC0FB9A)) return;
after_bd:
    JumpLong(0xC0FB11);
}

/* CC:0054  MainLoop (CC:003C) after its NMI wait: the scene/task driver for
 * everything outside the stage loop. Mode 7 registers from $7F400C-$7F4019,
 * frame counter $7F4006 (also $1C7A), input, then the task list at $7F0000
 * ($40 bytes each, +$00 entry point (24-bit), +$06 next index, $FFFF end;
 * the first entry is run before CC:7241), then CC:E7AF; $7F003C/$7F003E,
 * if set, is the next scene (jml), else back to the wait. */
static void SceneTaskSetup(uint16_t x)
{
    Cpu *c = g_cpu;
    c->x = x;
    ram16_set(0x6A, ram16(0x7F0000 + x));
    ram16_set(0x6B, ram16(0x7F0001 + x));
    c->a = ram16(0x7F0001 + x);
}

static void MainLoopFrame(void)
{
    Cpu *c = g_cpu;
    CO_BEGIN;
    if (--c->x) { SetNZ16(c->x); JumpLong(0xCC004C); return; }
    c->a = Pull16();
    c->x = Pull16();
    SetM8(0);
    c->a &= 0xFF00;
    WriteLong8(0x00420C, 0);
    CO_CALL(0xCC7235, 0xCC0066);
    {
        static const struct { uint16_t reg, src; uint8_t two; } kMode7[] = {
            { 0x211B, 0x4012, 1 }, { 0x211C, 0x4014, 1 }, { 0x211D, 0x4016, 1 },
            { 0x211E, 0x4018, 1 }, { 0x211F, 0x400C, 1 }, { 0x2120, 0x400E, 1 },
            { 0x211A, 0x4010, 0 },
        };
        for (int k = 0; k < 7; k++) {
            WriteLong8(kMode7[k].reg, ram8(0x7F0000 | kMode7[k].src));
            if (kMode7[k].two) WriteLong8(kMode7[k].reg, ram8(0x7F0001 | kMode7[k].src));
        }
        SetM8(0);
        uint16_t f = ram16(0x7F4006) + 1;
        ram16_set(0x7F4006, f);
        ram16_set(0x001C7A, f);
        c->a = f;
        SetNZ16(f);
    }
    CO_CALL(0xCC779A, 0xCC00E3);
    CO_CALL(0xCC77CF, 0xCC00E7);
    SetM8(0);
    ram16_set(0x7F4000, 0x2200);
    ram8_set(0x7F4002, 0x7E);
    c->a = 0x227E;
    SetNZ8(0x7E);
    SetM8(1);
    CO_CALL(0xCC7731, 0xCC00FC);
    CO_CALL(0xC01602, 0xCC0100);              /* InputUpdate */
    CO_CALL(0xCC75EB, 0xCC0104);
    SetM8(0);
    SceneTaskSetup(0);
    CO_CALL(0xCC03E1, 0xCC0119);    /* jml [$006A] */
    CO_CALL(0xCC7241, 0xCC011D);
    c->x = 0x40;
    for (;;) {
        SceneTaskSetup(c->x);
        CO_CALL(0xCC03E1, 0xCC0132);
        SetM8(0);
        c->x = ram16(0x7F0006 + c->x);
        c->a = c->x + 1;
        SetNZ16(c->a);
        if (c->a == 0) break;
    }
    CO_CALL(0xCCE7AF, 0xCC0140);
    SetM8(0);
    c->a = ram16(0x7F003C);
    SetNZ16(c->a);
    if (!c->a) { JumpLong(0xCC003C); return; }
    ram16_set(0x6A, c->a);
    c->a = ram16(0x7F003E);
    ram16_set(0x6C, c->a);
    SetNZ16(c->a);
    JumpLong(ram16(0x6A) | (uint32_t)ram8(0x6C) << 16);   /* jml [$006A] */
    CO_END;
}




/* C0:20FA  Every OAM slot off screen (y = $E0) and the $7E2000 shadow
 * zeroed, 128 slots. Leaves A = 0, X = $200, Y = 0, Z set. */
static void ClearOamBuffer(void)
{
    Cpu *c = g_cpu;
    for (uint16_t x = 0; x < 0x200; x += 4) {
        ram16_set(OamBuffer + x, 0xE0FF);
        ram16_set(0x7E2000 + x, 0);
        ram16_set(0x7E2002 + x, 0);
    }
    c->a = 0;
    c->x = 0x200;
    c->y = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* C0:28A7  Sorts the $FFFF-terminated word list $7E2A70 by low byte,
 * largest first ($22 = position, $40 = best low byte, $42 = swap temp). */
static void SortObjList(void)
{
    Cpu *c = g_cpu;
    const uint32_t list = 0x7E2A70;
    ram16_set(0x22, 0);
    for (;;) {
        uint16_t i = ram16(0x22), x = i;
        uint16_t a = ram16(list + x);
        if (a == 0xFFFF) {
            c->a = a;
            c->x = x;
            SetNZ16(0);
            SetFlag(FC, 1);
            Ret_RTL();
            return;
        }
        ram16_set(0x40, a & 0xFF);
        for (;;) {
            x += 2;
            c->y = x;
            a = ram16(list + x);
            if (a == 0xFFFF) break;
            if ((a & 0xFF) > ram16(0x40)) {
                ram16_set(0x42, a);
                ram16_set(list + x, ram16(list + i));
                ram16_set(list + i, a);
                ram16_set(0x40, a & 0xFF);
            }
        }
        ram16_set(0x22, i + 2);
    }
}


/* Pointers to the n entries of `stride` bytes from bank:addr whose first
 * word is not negative go to the $FFFF-ended list $7E2860 ([$6A] walks
 * them, $1E counts down). Leaves A = $6A, X = 2 * found, Y = 0. */
static void FreeSlotList_core(uint8_t bank, uint16_t addr, uint16_t n, uint16_t stride)
{
    Cpu *c = g_cpu;
    load_cv();
    ram16_set(0x6A, addr);
    ram8_set(0x6C, bank);
    ram16_set(0x1E, n);
    ram16_set(0x7E2860, 0xFFFF);
    uint16_t x = 0;
    do {
        if (!(ind16(0x6A, 0) & 0x8000)) {
            ram16_set(0x7E2860 + x, ram16(0x6A));
            x += 2;
            ram16_set(0x7E2860 + x, 0xFFFF);
        }
        ram16_set(0x6A, adc16(ram16(0x6A), stride, 0));
        ram16_set(0x1E, ram16(0x1E) - 1);
    } while (ram16(0x1E));
    c->a = ram16(0x6A);
    c->x = x;
    c->y = 0;
    SetM8(0);   /* rep #$20 */
    SetNZ16(0);
    store_cv();
    Ret_RTL();
}

/* C0:DE63  Free entries of the 16 at $7E3D88. */
static void FreeSlotsA(void) { FreeSlotList_core(0x7E, 0x3D88, 0x10, 0x10); }
/* C0:DEA5  Free entries of the 32 at $7F0000. */
static void FreeSlotsB(void) { FreeSlotList_core(0x7F, 0x0000, 0x20, 0x10); }

/* C1:540F  Rebuilds the live-object lists from the 29 slots at $7E8000
 * (+$100 each; a slot is live when its first word is negative): $7E2620 =
 * object, $7E26A0 = cell +$A8, $7E2720 = target cell +$4C (both 0 for a
 * dormant object, +4 bit 15, or type +$7E = $400). $FFFF-ended; $B7 = 0. */
static void BuildObjLists(void)
{
    Cpu *c = g_cpu;
    load_cv();
    ram16_set(0x6A, 0x8000);
    ram8_set(0x6C, 0x7E);
    ram16_set(0x1E, 0x1D);
    ram16_set(0xB7, 0);
    ram16_set(0x7E2620, 0xFFFF);
    uint16_t x = 0;
    do {
        if (ind16(0x6A, 0) & 0x8000) {
            ram16_set(0x7E2620 + x, ram16(0x6A));
            c->y = 0x04;
            int quiet = (ind16(0x6A, 0x04) & 0x8000) != 0;
            if (!quiet) { c->y = 0x7E; quiet = ind16(0x6A, 0x7E) == 0x400; }
            if (quiet) {
                ram16_set(0x7E26A0 + x, 0);
                ram16_set(0x7E2720 + x, 0);
            } else {
                c->y = 0xA8;
                ram16_set(0x7E26A0 + x, ind16(0x6A, 0xA8));
                c->y = 0x4C;
                ram16_set(0x7E2720 + x, ind16(0x6A, 0x4C));
            }
            x += 2;
            ram16_set(0x7E2620 + x, 0xFFFF);
            ram16_set(0x7E26A0 + x, 0xFFFF);
            ram16_set(0x7E2720 + x, 0xFFFF);
        }
        ram16_set(0x6A, adc16(ram16(0x6A), 0x100, 0));
        ram16_set(0x1E, ram16(0x1E) - 1);
    } while (ram16(0x1E));
    c->a = ram16(0x6A);
    c->x = x;
    SetNZ16(0);
    store_cv();
    Ret_RTL();
}

/* C1:0F10  Draw order: $7E2A70 = the live objects, each with its +$18
 * low byte (y) in the low byte, sorted by it (C0:28A7); then each is drawn
 * front to back: types $00-$0F by C0:9C7B, others (unless +4 is negative)
 * by C1:4DBB. $9A = object being keyed, $1C = position. */
static void DrawObjects(void)
{
    Cpu *c = g_cpu;
    ram8_set(0x9C, 0x7E);
    for (uint16_t x = 0;; x += 2) {
        uint16_t p = ram16(0x7E2620 + x);
        ram16_set(0x7E2A70 + x, p);
        ram16_set(0x9A, p);
        if (p == 0xFFFF) { c->x = x; break; }
        c->y = 0x18;
        ram16_set(0x7E2A70 + x, (ind16(0x9A, 0x18) & 0xFF) | p);
    }
    c->a = 0xFFFF;
    CallLong(0xC028A7);
    ram8_set(0x6C, 0x7E);
    ram16_set(0x1C, 0);
    for (;; ram16_set(0x1C, ram16(0x1C) + 2)) {
        c->x = ram16(0x1C);
        uint16_t e = ram16(0x7E2A70 + c->x);
        if (e == 0xFFFF) break;
        ram16_set(0x6A, e & 0xFF00);
        c->y = 0x7E;
        if (!(ind16(0x6A, 0x7E) & 0xF0)) { CallLong(0xC09C7B); continue; }
        c->y = 0x04;
        if (!(ind16(0x6A, 0x04) & 0x8000)) CallLong(0xC14DBB);
    }
    c->a = 0xFFFF;
    SetNZ16(0);
    SetFlag(FC, 1);
    Ret_RTL();
}



/* C1:531D  Exit_Blocked bit 15 = some enemy (from list index 10) still
 * counts: type +$7E low byte set, not bit 6, +4 bit 13 clear, not a $96,
 * and a $90/$98 only while +$BE is negative. */
static void UpdateExitBlocked(void)
{
    Cpu *c = g_cpu;
    ram16_set(Exit_Blocked, ram16(Exit_Blocked) & 0x7FFF);
    for (ram16_set(0x1C, 0x0A);; ram16_set(0x1C, ram16(0x1C) + 2)) {
        c->x = ram16(0x1C);
        uint16_t p = ram16(0x7E2620 + c->x);
        if (p == 0xFFFF) {
            c->a = p;
            SetNZ16(0);
            SetFlag(FC, 1);
            Ret_RTL();
            return;
        }
        ram16_set(0x6A, p);
        c->y = 0x7E;
        uint16_t t = ind16(0x6A, 0x7E);
        if (!(t & 0xFF) || (t & 0x40)) continue;
        c->y = 0x04;
        if (ind16(0x6A, 0x04) & 0x2000) continue;
        c->y = 0x7E;
        if (t == 0x98 || t == 0x90) {
            c->y = 0xBE;
            if (ind16(0x6A, 0xBE) & 0x8000) continue;
            SetFlag(FC, 1);
        } else if (t == 0x96) {
            continue;
        } else {
            SetFlag(FC, t >= 0x96);
        }
        c->a = ram16(Exit_Blocked) | 0x8000;
        ram16_set(Exit_Blocked, c->a);
        SetNZ16(c->a);
        Ret_RTL();
        return;
    }
}


/* C1:0592  For each player object (+$7E bit 8): C0:A8D3 reads its pad into
 * $7E5BFC; the target cell list $7E2720 gets the cell it is heading for
 * (+$A8 one step right/left/down/up by pad bits 8/9/10/11), or 0 with no
 * direction held. */
static void PlayerTargetCells(void)
{
    Cpu *c = g_cpu;
    load_cv();
    ram8_set(0x6C, 0x7E);
    for (ram16_set(0x1C, 0);; ram16_set(0x1C, ram16(0x1C) + 2)) {
        c->x = ram16(0x1C);
        uint16_t p = ram16(0x7E2620 + c->x);
        if (p == 0xFFFF) break;
        ram16_set(0x6A, p);
        c->y = 0x7E;
        if (!(ind16(0x6A, 0x7E) & 0x100)) continue;
        store_cv();
        CallLong(0xC0A8D3);
        load_cv();
        uint16_t pad = ram16(0x7E5BFC);
        if (!pad) {
            c->x = ram16(0x1C);
            ram16_set(0x7E2720 + c->x, 0);
            continue;
        }
        uint16_t step = pad & 0x100 ? 2 : pad & 0x200 ? 0xFFFE : pad & 0x400 ? 0x80 : 0xFF80;
        c->y = OBJ_CELL;
        uint16_t t = adc16(step, ind16(0x6A, OBJ_CELL), 0);
        c->x = ram16(0x1C);
        ram16_set(0x7E2720 + c->x, t);
    }
    c->a = 0xFFFF;
    SetNZ16(0);
    fc = 1;
    store_cv();
    Ret_RTL();
}


/* C0:A146  Screen wrap for the object at [$6A] (live: first word
 * negative): x +$10 &= $7E5D3E, y +$18 &= $7E5D3C. Bit 12 of the first word
 * = on screen (x < $110 or >= $1E8, y < $F0 or >= $1F8, both < $200). An
 * object coming on screen gets bit 12 and loses bit 13; one going off gets
 * bit 13 and loses bit 12 if +4 bit 10 is set, else its whole $100-byte
 * slot is cleared. */
static void ObjScreenWrap(void)
{
    Cpu *c = g_cpu;
    uint16_t f = ind16(0x6A, 0);
    if (!(f & 0x8000)) { c->a = f; SetNZ16(f); Ret_RTL(); return; }
    c->y = 0x10;
    uint16_t x = ind16(0x6A, 0x10) & ram16(0x7E5D3E);
    ind16_set(0x6A, 0x10, x);
    c->y = 0x18;
    uint16_t y = ind16(0x6A, 0x18) & ram16(0x7E5D3C);
    ind16_set(0x6A, 0x18, y);
    f = ind16(0x6A, 0);
    /* The compares as the original makes them: A, C, N/Z are those of the
     * last one when it returns from a compare. */
#define CMP(v, k) (c->a = (v), SetNZ16((v) - (k)), SetFlag(FC, (v) >= (k)), (v) >= (k))
    int on;
    c->y = 0x18;
    if (CMP(y, 0x200)) on = 0;
    else if (!CMP(y, 0xF0)) on = -1;          /* y on screen: check x */
    else on = CMP(y, 0x1F8) ? -1 : 0;
    if (on < 0) {
        c->y = 0x10;
        if (CMP(x, 0x200)) on = 0;
        else if (!CMP(x, 0x110)) on = 1;
        else on = CMP(x, 0x1E8);
    }
#undef CMP
    if (!(f & 0x1000)) {
        if (on) {
            f = (f | 0x1000) & 0xDFFF;
            ind16_set(0x6A, 0, f);
            c->a = f;
            SetNZ16(f);
        }
    } else if (!on) {
        c->y = 0x04;
        if (!(ind16(0x6A, 0x04) & 0x400)) {
            for (uint16_t i = 0; i < 0x100; i += 2) ind16_set(0x6A, i, 0);
            c->a = 0;
            c->x = 0;
            c->y = 0x100;
            SetNZ16(0);
        } else {
            f = (ind16(0x6A, 0) | 0x2000) & 0xEFFF;
            ind16_set(0x6A, 0, f);
            c->a = f;
            SetNZ16(f);
        }
    }
    Ret_RTL();
}


/* C1:4DCF  Draws an object made of +$7C sprite pieces: C0:9D93 sets up
 * the piece pointer $79; the first OAM slot +$80 comes from table C5:D862
 * by +$08, then each piece takes the next slot not yet used in this frame
 * ($7E2000 = slot taken) and is drawn by DrawObjectSprite, $79 moving 5
 * bytes per piece. */
static void DrawPieces(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC09D93);
    c->y = 0x08;
    c->a = ind16(0x6A, 0x08);
    SetFlag(FC, c->a & 0x8000);
    c->x = (uint16_t)(c->a << 1);
    c->a = PeekLong16(0xC5D862 + c->x);
    c->y = 0x80;
    ind16_set(0x6A, 0x80, c->a);
    for (;;) {
        uint16_t slot;
        for (;;) {
            c->y = 0x80;
            slot = ind16(0x6A, 0x80);
            SetFlag(FC, slot & 0x8000);
            c->x = (uint16_t)(slot << 1);
            if (!ram16(0x7E2000 + c->x)) break;
            ind16_set(0x6A, 0x80, slot + 1);
        }
        c->a = 0xFFFF;
        ram16_set(0x7E2000 + c->x, 0xFFFF);
        SetNZ16(0xFFFF);
        CallLong(0xC14E1E);
        ram16_set(0x79, ram16(0x79) + 5);
        c->y = 0x7C;
        c->a = ind16(0x6A, 0x7C) - 1;
        SetNZ16(c->a);
        if (!c->a) break;
        ind16_set(0x6A, 0x7C, c->a);
    }
    Ret_RTL();
}


/* C0:9D93  Piece pointer $79-$7B = the object's +$79-$7B; +$7D = 0, +$7C
 * = the piece count (first byte of the list); $79 then points past it. */
static void PiecesStart(void)
{
    Cpu *c = g_cpu;
    ram8_set(0x79, ind8(0x6A, 0x79));
    ram8_set(0x7A, ind8(0x6A, 0x7A));
    ram8_set(0x7B, ind8(0x6A, 0x7B));
    ind8_set(0x6A, 0x7D, 0);
    uint8_t n = ind8(0x79, 0);
    ind8_set(0x6A, 0x7C, n);
    c->a = (c->a & 0xFF00) | n;
    c->y = 0x7C;
    uint16_t p = ram16(0x79) + 1;
    ram16_set(0x79, p);
    SetNZ16(p);
    Ret_RTL();
}


/* --- object list (the magnets live in port/game/magnet.cpp) --- */
#define ObjectList       0x7E2620   /* object pointers, $FFFF-terminated (words) */
#define ObjectCells      0x7E26A0   /* the cell of each object in ObjectList */

/* C1:7000  Zeroes the $100 bytes of the object at [$85]. */
static void ObjectClear(void)
{
    for (uint16_t y = 0; y < 0x100; y += 2) ind16_set(0x85, y, 0);
}

/* C1:AA39  Zeroes the fields every new object starts without and points
 * +$90 (a long pointer) at C2:2A00; +$C0..$CF cleared. */
static void ObjectInitFields(void)
{
    static const uint8_t zero[] = { 0x50, 0x0C, 0x0E, 0x52, 0x14, 0x16, 0x1E, 0x08, 0x6A, 0x68, 0x88, 0x2A, 0x06, 0xC0 };
    for (unsigned i = 0; i < sizeof zero; i++) ind16_set(0x85, zero[i], 0);
    ind8_set(0x85, 0x90, 0x00);
    ind8_set(0x85, 0x91, 0x2A);
    ind8_set(0x85, 0x92, 0xC2);
    for (uint16_t y = 0xC0; y < 0xD0; y += 2) ind16_set(0x85, y, 0);
}

/* --- stage setup helpers --- */
#define Scratch6000      0x7F6000
#define TileItemList     0x7FE000   /* cell lists the stage setup builds (words) */
#define NormalGameFlagDP 0xBC       /* (reused as the run marker below) */
#define BlastCellType    0x7E5BEE   /* (reused as a destination offset below) */

/* C0:1ED5  Zeroes $7E8000-$7EFFFF (the player and object slots). */
static void ClearObjectArea(void)
{
    for (uint32_t i = 0; i < 0x8000; i++) ram8_set(Player1 + i, 0);
    g_cpu->a = 0;
    g_cpu->x = 0x8000;
    g_cpu->y = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* --- animated sprites (menus, ending; bank $7F state at X) ---
 * State at $7F0000 + X: +8 long pointer to the frame table (4 bytes per
 * frame: pieces pointer (long), +3 = frames to show), +$0B frame count,
 * +$0C current frame, +$0D delay left, +$0E flags (bit 0: palette cycling,
 * bit 6: mirrored, bits 4-5 priority, bits 6-7 flips, bits 1-3 palette
 * added), +$11/+$14 screen x/y. Pieces: count byte, then 4 bytes each
 * (x, y, tile, attr + size bit 5). OAM is written at the pointer in $7F4000
 * (+4 per piece, wrapping inside a page like the original's byte increments)
 * and the high bits at $7E2400 + (cursor & $1F0) / 16. */
#define AnimBase 0x7F0000
#define OamCursor 0x7F4000

/* C0:xxxx-style helper: sign-extends the low byte (ora #$FF00 / bit #$80 / and #$FF). */
static uint16_t sext8(uint16_t v) { return (v & 0x80) ? (v | 0xFF00) : (v & 0xFF); }

/* CC:73ED  Draws the current frame of the animation at X into OAM and ticks
 * its delay; carry set when the animation wrapped round to frame 0. */
static void AnimDrawFrame(void)
{
    Cpu *c = g_cpu;
    const uint16_t x = c->x;
    uint16_t ahi = c->a & 0xFF00;
    const uint32_t st = AnimBase + x;
    ram8_set(0x75, 0x7E);
    {   /* $6A = frame table + 4 * frame (a byte add, as the original) */
        uint8_t fr = (uint8_t)(ram8(st + 0x0C) << 2);
        unsigned lo = fr + ram8(st + 0x08);
        ram8_set(0x6A, lo);
        ram8_set(0x6B, ram8(st + 0x09) + (lo > 0xFF));
        ram8_set(0x6C, ram8(st + 0x0A));
    }
    int ov = ram8(st + 0x09) == 0x7F && ((unsigned)(uint8_t)(ram8(st + 0x0C) << 2) + ram8(st + 0x08)) > 0xFF;  /* (V of the add that made $6B) */
    ram8_set(0x6D, ind8(0x6A, 0));
    ram8_set(0x6E, ind8(0x6A, 1));
    ram8_set(0x6F, ind8(0x6A, 2));
    uint8_t pieces = ind8(0x6D, 0);
    c->y = 2;
    if (pieces) {
        c->y = 3;
        ram8_set(0x4C, pieces);
        ram16_set(0x6D, ram16(0x6D) + 1);
        do {
            uint16_t cur = ram16(OamCursor);
            ram16_set(0x70, cur);
            ram16_set(0x71, ram16(OamCursor + 1));
            uint16_t flags = ram16(st + 0x0E);
            uint16_t px;
            if (flags & 0x40) {         /* mirrored: x = -x - 8 (16 for a wide piece) */
                ram16_set(0x40, 8);
                if (ind16(0x6D, 3) & 0x20) ram16_set(0x40, 16);
                px = (uint16_t)(0 - ind16(0x6D, 0) - ram16(0x40));
            } else {
                px = ind16(0x6D, 0);
            }
            px = sext8(px) + ram16(st + 0x11);
            ram16_set(0x46, px);
            ind8_set(0x70, 0, (uint8_t)px);
            ram8_set(0x70, ram8(0x70) + 1);
            ram8_set(0x4D, ram8(0x47) & 1);
            uint16_t py = sext8(ind16(0x6D, 1)) + ram16(st + 0x14);
            ram16_set(0x46, py);
            if ((uint16_t)(py + 0x20) & 0xFF00) ram8_set(0x46, 0xE0);
            ind8_set(0x70, 0, ram8(0x46));
            ram8_set(0x70, ram8(0x70) + 1);
            ind8_set(0x70, 0, ind8(0x6D, 2));              /* tile */
            ram8_set(0x70, ram8(0x70) + 1);
            ind8_set(0x70, 0, ind8(0x6D, 3) & 0xCF);       /* attribute */
            uint8_t f = ram8(st + 0x0E);
            ind8_set(0x70, 0, (uint8_t)((f & 0xC0) ^ ind8(0x70, 0)));
            ind8_set(0x70, 0, (uint8_t)((f & 0x30) | ind8(0x70, 0)));
            if ((f & 1) && (ind8(0x70, 0) & 0x0E) == 0x08) {
                ind8_set(0x70, 0, (ind8(0x70, 0) & 0xCF) | 0x08);
            } else {
                ram8_set(0x40, ((f & 0x0E) + ind8(0x70, 0)) & 0x0E);
                ind8_set(0x70, 0, (ind8(0x70, 0) & 0xF1) | ram8(0x40));
            }
            if (ind8(0x6D, 3) & 0x20) {                    /* a wide piece: size bit */
                ram8_set(0x4D, ram8(0x4D) + 1);
                ram8_set(0x4D, ram8(0x4D) + 1);
            }
            cur = ram16(OamCursor);
            ram16_set(0x73, (uint16_t)(((cur & 0x1F0) >> 4) + 0x2400));
            ram16_set(0x40, ram16(0x4D) & 3);
            uint16_t k = (uint16_t)((ram16(OamCursor) & 0x0C) + ram16(0x40));
            ind8_set(0x73, 0, (PeekLong8(0xCC75CB + k) & ind8(0x73, 0)) | PeekLong8(0xCC75DB + k));
            ram8_set(0x70, ram8(0x70) + 1);
            uint16_t next = ram16(OamCursor) + 4;
            if (next < 0x2400) ram16_set(OamCursor, next);
            {   /* (the last add of the piece sets V: $6D + 4) */
                uint16_t d = ram16(0x6D), r = d + 4;
                ov = !(d & 0x8000) && (r & 0x8000);
                ram16_set(0x6D, r);
            }
            ram8_set(0x4C, ram8(0x4C) - 1);
        } while (ram8(0x4C));
    }
    if (pieces) ahi = ram16(0x6D) & 0xFF00;
    SetM8(1);
    uint8_t delay = ram8(st + 0x0D) - 1;   /* (Y stays as the pieces left it, 3 unless there were none) */
    if (delay) {
        ram8_set(st + 0x0D, delay);
        SetFlag(FC, 0);
        SetFlag(FV, ov);
        SetNZ8(delay);
        c->a = ahi | delay;
        Ret_RTL();
        return;
    }
    uint8_t next = ram8(st + 0x0C) + 1;
    if (next >= ram8(st + 0x0B)) {                          /* wrapped: back to frame 0 */
        ram8_set(st + 0x0C, 0);
        ram8_set(0x6A, ram8(st + 0x08));
        ram8_set(0x6B, ram8(st + 0x09));
        ram8_set(0x6C, ram8(st + 0x0A));
        ram8_set(st + 0x0D, ind8(0x6A, 3));
        c->y = 3;
        SetFlag(FC, 1);
        SetFlag(FV, ov);
        SetNZ8(ind8(0x6A, 3));
        c->a = ahi | ind8(0x6A, 3);
    } else {
        ram8_set(st + 0x0C, next);
        unsigned lo = (uint8_t)(next << 2) + ram8(st + 0x08);
        ram8_set(0x6A, lo);
        ram8_set(0x6B, ram8(st + 0x09) + (lo > 0xFF));
        ram8_set(0x6C, ram8(st + 0x0A));
        ram8_set(st + 0x0D, ind8(0x6A, 3));
        c->y = 3;
        SetFlag(FC, 0);
        SetFlag(FV, ram8(st + 0x09) == 0x7F && lo > 0xFF);
        SetNZ8(ind8(0x6A, 3));
        c->a = ahi | ind8(0x6A, 3);
    }
    Ret_RTL();
}

/* C1:1A24  The HUD's three digits: tile words for a counter ($7E80E1 & $F),
 * for $7E80F2 + 1 (at most 9) and for the lives left (Lives - 1, at most
 * 9), from table C5:D432, into $60/$62/$64 and written to VRAM words
 * $5C37 ($64), $5C3E ($62) and $5C3B ($60) with palette byte $28. */
static void HudDigits(void)
{
    Cpu *c = g_cpu;
    uint16_t a, x = 0;
    a = ram8(0x7E80E1) & 0x0F;
    x = a << 1;
    uint16_t t = PeekLong16(0xC5D432 + x);
    ram16_set(0x60, t);
    a = (uint16_t)((ram8(0x7E80F2) + 1) & 0x0F);       /* (a byte + 1 whose high byte only affects bits 8+) */
    if (a >= 9) a = 9;
    x = a << 1;
    t = PeekLong16(0xC5D432 + x);
    ram16_set(0x62, t);
    a = ram16(Lives);
    if (a) {
        a--;
        if (a >= 9) a = 9;
    }
    a &= 0x0F;
    x = a << 1;
    t = PeekLong16(0xC5D432 + x);
    ram16_set(0x64, t);
    const uint32_t bank = (uint32_t)g_cpu->db << 16;
    WriteLong8(bank | 0x2116, 0x37);
    WriteLong8(bank | 0x2117, 0x5C);
    WriteLong8(bank | 0x2118, ram8(0x64));
    WriteLong8(bank | 0x2119, 0x28);
    WriteLong8(bank | 0x2116, 0x3E);
    WriteLong8(bank | 0x2117, 0x5C);
    WriteLong8(bank | 0x2118, ram8(0x62));
    WriteLong8(bank | 0x2119, 0x28);
    WriteLong8(bank | 0x2116, 0x3B);
    WriteLong8(bank | 0x2117, 0x5C);
    WriteLong8(bank | 0x2118, ram8(0x60));
    WriteLong8(bank | 0x2119, 0x28);
    SetM8(0);
    c->a = (t & 0xFF00) | 0x28;
    c->x = x;
    SetNZ8(0x28);
    SetFlag(FC, 0);
    Ret_RTL();
}

/* C1:08B8  Clears two rows of 8 VRAM words, at word addresses $5D8C and
 * $5DAC (the HUD's row under the digits). */
static void HudClearRows(void)
{
    const uint32_t bank = (uint32_t)g_cpu->db << 16;
    static const uint8_t lo[2] = { 0x8C, 0xAC };
    for (int row = 0; row < 2; row++) {
        WriteLong8(bank | 0x2116, lo[row]);
        WriteLong8(bank | 0x2117, 0x5D);
        for (int i = 0; i < 8; i++) {
            WriteLong8(bank | 0x2118, 0);
            WriteLong8(bank | 0x2119, 0);
        }
    }
    SetM8(0);
    g_cpu->a &= 0xFF00;
    SetNZ8(0);
    Ret_RTL();
}

/* --- animated tiles: 32-byte entries at [$7F] (long pointer, $FF ends) ---
 * +0 flags (bit 7: a transfer is due, bit 1: paused, bit 0: has a hook),
 * +1 the tile row, +2 frame time, +3 the time left, +4 the frame, the frame
 * table starting at +4 + frame... (+4 also reads the byte list at the entry). */
/* C1:340A  Finds the first entry with bit 7 set and sets up the DMA record
 * at $7E5EEE: +1 count/dest from the entry, +3 source ($7E5EF1/$5EF6
 * from the frame table), bank bytes $7E; the entry's bit 7 is cleared.
 * Carry set when one was found. */
static void TileAnimNextDma(void)
{
    Cpu *c = g_cpu;
    load_cv();
    ram16_set(0x7C, ram16(0x7F));
    for (;;) {
        uint8_t f = ind8(0x7C, 0);
        if (f == 0xFF) {
            c->a = (ram16(0x7C) & 0xFF00) | 0xFF;
            SetFlag(FN, 0); SetFlag(FZ, 1);
            SetFlag(FC, 0);
            SetFlag(FV, fv);
            Ret_RTL();
            return;
        }
        SetFlag(FC, 0);
        if (f & 0x80) break;
        ram16_set(0x7C, adc16(ram16(0x7C), 0x20, 0));
    }
    uint16_t a = (uint16_t)(ind8(0x7C, 1) << 4);
    ram16_set(0x7E5EEF, a);
    adc16(a, 0x100, 0);
    ram16_set(0x7E5EF4, (uint16_t)(a + 0x100));
    uint16_t y = ind8(0x7C, 4);
    a = (uint16_t)((ind8(0x7C, y) & 0x7F) << 5);
    a = adc16(a, 0x4828, 0);
    ram16_set(0x7E5EF1, a);
    a = adc16(a, 0x200, 0);
    ram16_set(0x7E5EF6, a);
    ram8_set(0x7E5EF3, 0x7E);
    ram8_set(0x7E5EF8, 0x7E);
    ram8_set(0x7E5EEE, 1);
    uint8_t f = ind8(0x7C, 0) & 0x7F;
    ind8_set(0x7C, 0, f);
    g_cpu->y = y;
    g_cpu->a = (a & 0xFF00) | f;
    SetNZ8(f);
    SetFlag(FC, 1);
    SetFlag(FV, fv);
    Ret_RTL();
}

/* C1:3367  One tick of every animated tile: an entry that is not paused
 * (bit 1) counts its time down; at 0 it starts its next frame (the time
 * from +2 to +3, the frame number +4 += 1, flag bit 7 = a transfer due), and
 * when the frame byte it points to is >= $F0 the frame number restarts at
 * $10 (an entry with bit 0 first runs C1:33CD). */
static void TileAnimTick(void)
{
    Cpu *c = g_cpu;
    load_cv();
    ram16_set(0x7C, ram16(0x7F));
    for (;;) {
        uint8_t f = ind8(0x7C, 0);
        if (f == 0xFF) {
            c->a = (ram16(0x7C) & 0xFF00) | 0xFF;
            SetFlag(FN, 0); SetFlag(FZ, 1); SetFlag(FC, 1);
            SetFlag(FV, fv);
            Ret_RTL();
            return;
        }
        SetFlag(FC, 1);   /* cmp.b #$FF / bit leave C as the cmp set it */
        if (!(f & 0x02)) {
            uint8_t t = ind8(0x7C, 3);
            int due = 1;
            c->y = 3;
            if (t) {
                t--;
                if (t) { ind8_set(0x7C, 3, t); due = 0; }
            }
            if (due) {
                ind8_set(0x7C, 3, ind8(0x7C, 2));
                ind8_set(0x7C, 0, ind8(0x7C, 0) | 0x80);
                uint8_t fr = ind8(0x7C, 4) + 1;
                ind8_set(0x7C, 4, fr);
                c->y = fr;
                if (ind8(0x7C, fr) >= 0xF0) {
                    if (ind8(0x7C, 0) & 0x01) {
                        c->a = ind8(0x7C, 0);
                        CallLong(0xC133CD);
                    }
                    c->y = 4;
                    ind8_set(0x7C, 4, 0x10);
                }
            }
        }
        SetM8(0);
        ram16_set(0x7C, adc16(ram16(0x7C), 0x20, 0));
        SetFlag(FV, fv);
    }
}

/* C1:5888  Uploads one row of the stage's tile graphics to VRAM by DMA
 * (channel 2, mode 1 to $2118, $0C0 * ... bytes = $03C0 from $7F:A000 + (the
 * scroll row & $1F0) * 4) to VRAM word $4000 + (row & $1F0) * 2, unless
 * GameModeFlags ($B9) bit 11 is set. */
static void UploadGfxRow(void)
{
    Cpu *c = g_cpu;
    const uint32_t bank = (uint32_t)c->db << 16;
    uint16_t flags = ram16(0xB9);
    c->a = flags;
    SetNZ16(flags);
    if (flags & 0x0800) {            /* (bit #$0800: Z = 0) */
        SetFlag(FZ, 0);
        Ret_RTL();
        return;
    }
    uint16_t row = ram16(StageOriginY) & 0x01F0;
    uint16_t dst = (uint16_t)((row << 1) + 0x4000);
    WriteLong8(bank | 0x2116, dst & 0xFF);
    WriteLong8(bank | 0x2117, dst >> 8);
    WriteLong8(bank | 0x4320, 0x01);
    WriteLong8(bank | 0x4321, 0x18);
    uint16_t src = (uint16_t)((row << 2) + 0xA000);
    WriteLong8(bank | 0x4322, src & 0xFF);
    WriteLong8(bank | 0x4323, src >> 8);
    WriteLong8(bank | 0x4324, 0x7F);
    WriteLong8(bank | 0x4325, 0xC0);
    WriteLong8(bank | 0x4326, 0x03);
    WriteLong8(bank | 0x420B, 0x04);
    SetM8(0);
    c->a = (uint16_t)((src & 0xFF) << 8 | 0x04);
    SetNZ8(0x04);
    SetFlag(FC, 0);
    SetFlag(FV, 0);
    Ret_RTL();
}

/* C0:9F9A  Copies x (+$82), y (+$84), tile (+$87) and attribute (+$86) of
 * the object at [$6A] to its OAM slot (+$80, 4 bytes each) unless +4 bit 6
 * (hidden) is set; an object with +$52 bits 0 and 8 set and bit 12 clear
 * gets its attribute written again with bits 4-5 (priority) cleared. Also
 * reached by a jump from C0:9E05. */
static void PieceToOamTail(void)
{
    Cpu *c = g_cpu;
    uint16_t x = (uint16_t)(ind16(0x6A, 0x80) << 2);
    SetFlag(FC, ind16(0x6A, 0x80) & 0x4000);   /* the second asl's carry */
    uint16_t a = ind16(0x6A, 0x04);
    c->y = 0x04;
    c->x = x;
    c->a = a;
    SetNZ16(a);
    if (a & 0x0040) {
        SetFlag(FZ, 0);
        Ret_RTL();
        return;
    }
    WriteLong8(OamBuffer + x, ind8(0x6A, 0x82));
    WriteLong8(OamBuffer + x + 1, ind8(0x6A, 0x84));
    WriteLong8(OamBuffer + x + 2, ind8(0x6A, 0x87));
    WriteLong8(OamBuffer + x + 3, ind8(0x6A, 0x86));
    x += 3;
    uint16_t w = ind16(0x6A, 0x52);
    c->x = x;
    c->y = 0x52;
    c->a = w;
    SetNZ16(w);
    if (!(w & 0x0001) || !(w & 0x0100)) {
        SetFlag(FZ, 1);
        Ret_RTL();
        return;
    }
    if (w & 0x1000) {
        SetFlag(FZ, 0);
        Ret_RTL();
        return;
    }
    uint8_t b = ind8(0x6A, 0x86) & 0xCF;
    WriteLong8(OamBuffer + x, b);
    c->y = 0x86;
    c->a = (w & 0xFF00) | b;
    SetNZ8(b);
    Ret_RTL();
}

/* C0:9F8E  A sprite piece to OAM: SpritePieceOffset, SpritePieceAttr and
 * SpriteHighBits, then the copy above. */
static void DrawPieceToOam(void)
{
    CallLong(0xC0A077);
    CallLong(0xC0A02D);
    CallLong(0xC0A0B8);
    PieceToOamTail();
}

/* C1:1AAE  The HUD score: unless $7E5E20 is negative or $BB nonzero, runs
 * HudDigits, then writes the five digit tiles at $7E5DFA.. to VRAM word
 * $5C24 (palette byte $28), a leading $8F (zero) shown as the blank $83
 * until the first other digit, and two more $8F. $7E5DEC is the "a digit
 * was shown" flag. */
static void HudScore(void)
{
    Cpu *c = g_cpu;
    uint16_t v = ram16(0x7E5E20);
    c->a = v;
    SetNZ16(v);
    if (v & 0x8000) { Ret_RTL(); return; }
    uint16_t b = ram8(0xBB);
    c->a = b;
    SetNZ16(b);
    if (b) { Ret_RTL(); return; }
    CallLong(0xC11A24);
    const uint32_t bank = (uint32_t)c->db << 16;
    ram16_set(0x7E5DEC, 0);
    WriteLong8(bank | 0x2116, 0x24);
    WriteLong8(bank | 0x2117, 0x5C);
    int cc = 0;
    for (uint32_t d = 0x7E5DFA; d <= 0x7E5E02; d += 2) {
        uint8_t digit = ram8(d), out = digit;
        cc = digit >= 0x8F;
        if (digit == 0x8F) {
            if (!ram8(0x7E5DEC)) out = 0x83;
        } else {
            ram8_set(0x7E5DEC, 0xFF);
        }
        WriteLong8(bank | 0x2118, out);
        WriteLong8(bank | 0x2119, 0x28);
    }
    for (int i = 0; i < 2; i++) {
        WriteLong8(bank | 0x2118, 0x8F);
        WriteLong8(bank | 0x2119, 0x28);
    }
    SetM8(0);
    c->a = 0x28;
    SetNZ8(0x28);
    SetFlag(FC, cc);
    Ret_RTL();
}

/* --- input (menus, multitap: five pads) --- */
#define PadState 0x7F4030   /* per pad (6 bytes): +0 previous, +2 newly pressed, +4 current */

/* CC:75EB  Reads the pads: for each of the five, if its status byte
 * ($CD..$D1, low 5 bits) is 1 the current word is the pad word ($C3..$CB),
 * else 0; newly pressed = current & ~previous; $7F402E = all the newly
 * pressed words ORed; $7F402C = the word at the pointer in table CC:7725
 * chosen by $7E5C3E & 3 (3 bytes each). */
static void PadEdges(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t any = 0;
    for (int i = 0; i < 5; i++) ram16_set(PadState + 4 + 6 * i, 0);
    for (int i = 0; i < 5; i++)
        if ((ram8(0xCD + i) & 0x1F) == 1) ram16_set(PadState + 4 + 6 * i, ram16(0xC3 + 2 * i));
    for (int i = 0; i < 5; i++) {
        uint16_t cur = ram16(PadState + 4 + 6 * i), prev = ram16(PadState + 6 * i);
        uint16_t edge = (cur ^ prev) & cur;
        ram16_set(PadState + 2 + 6 * i, edge);
        ram16_set(PadState + 6 * i, cur);
        any |= edge;
    }
    ram16_set(0x7F402E, any);
    uint16_t sel = ram16(0x7E5C3E) & 3;
    ram16_set(0x40, sel);
    uint16_t y = sel * 3;
    ram16_set(0x6A, 0x7725);
    ram8_set(0x6C, 0xCC);
    ram16_set(0x6D, ind16(0x6A, y));
    ram16_set(0x6E, ind16(0x6A, y + 1));
    uint16_t v = ind16(0x6D, 0);
    ram16_set(0x7F402C, v);
    c->a = v;
    c->y = y + 1;
    SetNZ16(v);
    SetFlag(FC, 0);
    SetFlag(FV, 0);
    Ret_RTL();
}

/* CC:E7AF  Walks the 16 entries of $7F1000 (8 bytes each); every entry with
 * bit 0 of +3 set is handed to CC:E7D4 (X = the entry). */
static void ScanEntries(void)
{
    Cpu *c = g_cpu;
    SetM8(1);
    c->x = 0;
    do {
        uint8_t v = ram8(0x7F1003 + c->x) & 1;
        c->a = (c->a & 0xFF00) | v;
        SetNZ8(v);
        if (v) {
            ram8_set(0x7F1003 + c->x, v);
            CallLong(0xCCE7D4);
            SetM8(1);
        }
        c->x += 8;
        SetNZ16(c->x - 0x80);
        SetFlag(FC, c->x >= 0x80);
    } while (c->x != 0x80);
    Ret_RTL();
}

/* --- NMI helpers: scroll registers and DMA setups (DB-relative like the originals) --- */
static void ppu_w(uint16_t reg, uint8_t v) { WriteLong8(((uint32_t)g_cpu->db << 16) | reg, v); }

/* CC:7731  BG scroll registers from $7F4022 (BG1 x -> $210D), $7F4024 - 1
 * (BG1 y -> $210E), $7F4026 (BG2 x -> $210F) and $7F4028 - 1 (BG2 y ->
 * $2110), low then high byte each. */
static void WriteScrollRegs(void)
{
    Cpu *c = g_cpu;
    static const struct { uint32_t src; uint16_t reg; uint16_t adj; } sc[4] = {
        { 0x7F4022, 0x210D, 0 }, { 0x7F4024, 0x210E, 1 }, { 0x7F4026, 0x210F, 0 }, { 0x7F4028, 0x2110, 1 } };
    uint16_t v = 0;
    for (int i = 0; i < 4; i++) {
        v = (uint16_t)(ram16(sc[i].src) - sc[i].adj);
        ram16_set(0x40, v);
        ppu_w(sc[i].reg, v & 0xFF);
        ppu_w(sc[i].reg, v >> 8);
    }
    SetM8(1);
    c->a = (uint16_t)((v & 0xFF00) | (v >> 8));
    SetNZ8(v >> 8);
    Ret_RTL();
}

/* CC:779A  DMA channel 0: $0220 bytes from $7E2200 to OAM ($2104) at OAM address 0. */
static void DmaOam(void)
{
    ppu_w(0x2102, 0x00);
    ppu_w(0x2103, 0x00);
    ppu_w(0x4300, 0x00);
    ppu_w(0x4302, 0x00);
    ppu_w(0x4303, 0x22);
    ppu_w(0x4304, 0x7E);
    ppu_w(0x4301, 0x04);
    ppu_w(0x4305, 0x20);
    ppu_w(0x4306, 0x02);
    ppu_w(0x420B, 0x01);
    SetM8(1);
    g_cpu->a = (g_cpu->a & 0xFF00) | 0x01;
    SetNZ8(0x01);
    Ret_RTL();
}

/* CC:77CF  DMA channel 0, fixed source: $0200 bytes from CC:7809 into WRAM
 * at $7E2200 (the OAM buffer's initial contents), by the WRAM port $2180. */
static void DmaOamInit(void)
{
    ppu_w(0x2181, 0x00);
    ppu_w(0x2182, 0x22);
    ppu_w(0x2183, 0x7E);
    ppu_w(0x4300, 0x08);
    ppu_w(0x4302, 0x09);
    ppu_w(0x4303, 0x78);
    ppu_w(0x4304, 0xCC);
    ppu_w(0x4301, 0x80);
    ppu_w(0x4305, 0x00);
    ppu_w(0x4306, 0x02);
    ppu_w(0x420B, 0x01);
    SetM8(1);
    g_cpu->a = (g_cpu->a & 0xFF00) | 0x01;
    SetNZ8(0x01);
    Ret_RTL();
}

/* C0:0F2C  DMA channel 5: $0200 bytes from $7E2420 into CGRAM from color 0
 * (the palette buffer). */
static void DmaPalette(void)
{
    ppu_w(0x2121, 0x00);
    ppu_w(0x4350, 0x00);
    ppu_w(0x4352, 0x20);
    ppu_w(0x4353, 0x24);
    ppu_w(0x4354, 0x7E);
    ppu_w(0x4351, 0x22);
    ppu_w(0x4355, 0x00);
    ppu_w(0x4356, 0x02);
    ppu_w(0x420B, 0x20);
    SetM8(0);
    g_cpu->a = (g_cpu->a & 0xFF00) | 0x20;
    SetNZ8(0x20);
    Ret_RTL();
}

/* CC:6B07  Draws a 4-entry column of 2x1 tiles (a menu's pointer frames) at
 * VRAM word $46 + table CC:6B96 (4 words): entry [$70] shows frame
 * ([$7F4006] >> 3) & 3, the others frame 4; the frame number picks two
 * tile numbers from CC:6B9E/6B9F, each a word of table CC:9575. */
static void DrawCursorColumn(void)
{
    Cpu *c = g_cpu;
    const uint16_t keepx = c->x;
    ppu_w(0x2115, 0x80);
    SetM8(0);
    ram16_set(0x42, 0);
    uint16_t sum = 0;
    do {
        uint16_t i = ram16(0x42);
        sum = adc16(PeekLong16(0xCC6B96 + i * 2), ram16(0x46), 0);
        ram16_set(0x40, sum);
        ppu_w(0x2116, sum & 0xFF);
        ppu_w(0x2117, sum >> 8);
        ram16_set(0x40, 4);
        if (i == ind16(0x70, 0)) ram16_set(0x40, (ram16(0x7F4006) >> 3) & 3);
        uint16_t fx = (ram16(0x40) & 7) << 1;
        uint16_t t = PeekLong16(0xCC9575 + ((uint16_t)PeekLong8(0xCC6B9E + fx) << 1));
        ram16_set(0x40, t);
        ppu_w(0x2118, t & 0xFF);
        ppu_w(0x2119, t >> 8);
        t = PeekLong16(0xCC9575 + ((uint16_t)PeekLong8(0xCC6B9F + fx) << 1));
        ram16_set(0x40, t);
        ppu_w(0x2118, t & 0xFF);
        ppu_w(0x2119, t >> 8);
        ram16_set(0x42, i + 1);
    } while (ram16(0x42) != 4);
    c->a = 4;
    c->x = keepx;
    SetNZ16(keepx);   /* plx */
    SetFlag(FC, 1);
    SetFlag(FV, fv);
    Ret_RTL();
}

/* CC:6A8A  Moves a menu's cursor ([$70] = the entry): $7F402E = pad bits
 * newly pressed (up $0800, down $0400): a press moves it at once and sets
 * the repeat timer $7F404E ($24); a held direction ($7F4034) repeats when
 * the timer runs out ($20); [$70] stays within $7F4020..$7F401E; every move
 * redraws (CC:6B07) and runs CC:819C (the move sound). */
static void MenuCursorMove(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t edge = ram16(0x7F402E);
    int dir;                     /* 1: down (+1), -1: up (-1), 0: none yet */
    if (edge & 0x0C00) {
        ram16_set(0x7F404E, 0x24);
        dir = (edge & 0x0800) ? -1 : 1;
    } else {
        uint16_t t = ram16(0x7F404E);
        int idle = 0;
        if (t) {
            ram16_set(0x7F404E, t - 1);
            idle = 1;
        } else {
            uint16_t held = ram16(0x7F4034);
            if (!(held & 0x0C00)) idle = 1;
            else {
                ram16_set(0x7F404E, 0x20);
                dir = (held & 0x0800) ? -1 : 1;
            }
        }
        if (idle) {
            uint16_t v = ram16(0x7F4006) & 7;
            if (v) {
                c->a = v;
                SetNZ16(v);
                Ret_RTL();
                return;
            }
            CallLong(0xCC6B07);
            Ret_RTL();
            return;
        }
    }
    uint16_t cur = ind16(0x70, 0);
    uint16_t limit = ram16(dir > 0 ? 0x7F401E : 0x7F4020);
    cmp16(cur, limit);
    if (cur == limit) {
        c->a = cur;
        SetNZ16(0);
        SetFlag(FC, 1);
        Ret_RTL();
        return;
    }
    ind16_set(0x70, 0, (uint16_t)(cur + dir));
    CallLong(0xCC6B07);
    CallLong(0xCC819C);
    Ret_RTL();
}

/* --- enemy walking (the framework most enemy types share; object at [$6A]) ---
 * Fields: +$14/+$16 and +$1C/+$1E x/y velocity (whole, fraction), +$46/+$48
 * speed, +$4A cell step (+-1, +-$80), +$4C target cell, +$4E wait,
 * +$6C direction (0 up, 2 down, 4 left, 6 right), +$A8 current cell,
 * +$C0 bit 15 = moving, +$C2..$C8 neighbour cells, +$D2..$D8 their tiles. */
static void obj_w(uint16_t off, uint16_t v) { ind16_set(0x6A, off, v); }
static uint16_t obj_r(uint16_t off) { return ind16(0x6A, off); }

/* C1:63E8  Zeroes the position fractions (+$12/+$1A). */
static void ObjClearFracXY(void)
{
    obj_w(0x12, 0); obj_w(0x1A, 0);
    g_cpu->a = 0; g_cpu->y = 0x1A;
    SetNZ16(0x1A);
    Ret_RTL();
}












/* --- object movement and enemy hurt (object at [$6A]) --- */
#define IGN_REGS (IGN_A | IGN_X | IGN_Y | IGN_NZ)

/* The 32-bit position/velocity adds: a 16-bit fraction word then the whole
 * word with the carry. add = 1: pos += vel, else pos -= vel. */
static uint16_t obj_add32(uint16_t posWhole, uint16_t posFrac, uint16_t velWhole, uint16_t velFrac, int add)  /* (the velocity as words) */
{
    uint16_t lo, hi;
    if (add) {
        lo = adc16(velFrac, obj_r(posFrac), 0);
        obj_w(posFrac, lo);
        hi = adc16(velWhole, obj_r(posWhole), fc);
    } else {
        lo = sbc16(obj_r(posFrac), velFrac, 1);
        obj_w(posFrac, lo);
        hi = sbc16(obj_r(posWhole), velWhole, fc);
    }
    obj_w(posWhole, hi);
    return hi;
}

/* C0:A3E0  x += velocity (+$14.+$16), or x -= when +0 bit 0 is set. */
static void ObjMoveX(void)
{
    load_cv();
    uint16_t hi = obj_add32(0x10, 0x12, obj_r(0x14), obj_r(0x16), !(ind16(0x6A, 0) & 1));
    store_cv();
    g_cpu->a = hi; g_cpu->y = 0x10; SetNZ16(hi);
    Ret_RTL();
}

/* C0:A39F  y += velocity (+$1C.+$1E), or y -= when +0 bit 1 is set. */
static void ObjMoveY(void)
{
    load_cv();
    uint16_t hi = obj_add32(0x18, 0x1A, obj_r(0x1C), obj_r(0x1E), !(ind16(0x6A, 0) & 2));
    store_cv();
    g_cpu->a = hi; g_cpu->y = 0x18; SetNZ16(hi);
    Ret_RTL();
}

/* C0:A380  Moves the object by its velocities. */
static void ObjMove(void)
{
    uint16_t v = obj_r(0x14) | obj_r(0x16);
    g_cpu->a = v; g_cpu->y = 0x16; SetNZ16(v);
    if (v) CallLong(0xC0A3E0);
    v = obj_r(0x1C) | obj_r(0x1E);
    g_cpu->a = v; g_cpu->y = 0x1E; SetNZ16(v);
    if (v) CallLong(0xC0A39F);
    Ret_RTL();
}

/* C1:5643  A moving platform carries the object: when +4 bit 11 is set and
 * $7E5D2A bits 8-11 say so, x (+$10.+$12) -+ $7E5D26.28 and y (+$18.+$1A)
 * -+ $7E5D22.24 (bit 8 left, 9 right, 10 up, 11 down). */
/* ldy #yf; lda [$6A],y; clc/sec; adc/sbc.l fracAddr; sta; ldy #yw; lda; adc/sbc.l wholeAddr; sta */
static void drift_op(uint16_t yf, uint16_t yw, uint32_t addrF, uint32_t addrW, int add)
{
    uint16_t lo = xl16(yf);
    lo = add ? adc16(lo, ram16(addrF), 0) : sbc16(lo, ram16(addrF), 1);
    xlda(lo); SetFlag(FC, fc); SetFlag(FV, fv);
    ind16_set(0x6A, yf, lo);
    uint16_t hi = xl16(yw);
    hi = add ? adc16(hi, ram16(addrW), fc) : sbc16(hi, ram16(addrW), fc);
    xlda(hi); SetFlag(FC, fc); SetFlag(FV, fv);
    ind16_set(0x6A, yw, hi);
}

static void ObjDrift(void)
{
    uint16_t a = xl16(0x04);
    xbit(a, 0x0800);
    if (!(a & 0x0800)) { Ret_RTL(); return; }
    a = ram16(0x7E5D2A); xlda(a); a &= 0x0F00; xlda(a);
    if (!a) { Ret_RTL(); return; }
    a = ram16(0x7E5D2A); xlda(a); xbit(a, 0x0100);
    if (a & 0x0100) drift_op(0x12, 0x10, 0x7E5D28, 0x7E5D26, 0);
    else {
        xbit(a, 0x0200);
        if (a & 0x0200) drift_op(0x12, 0x10, 0x7E5D28, 0x7E5D26, 1);
    }
    a = ram16(0x7E5D2A); xlda(a); xbit(a, 0x0400);
    if (a & 0x0400) drift_op(0x1A, 0x18, 0x7E5D24, 0x7E5D22, 0);
    else {
        xbit(a, 0x0800);
        if (a & 0x0800) drift_op(0x1A, 0x18, 0x7E5D24, 0x7E5D22, 1);
    }
    Ret_RTL();
}

/* --- per-work-item routine files (kept apart so they can be written in parallel) --- */
#include "game_enemies_a.inc"
#include "game_enemies_b.inc"
#include "game_menus.inc"
#include "game_objects.inc"
#include "game_stage.inc"
#include "game_c0a.inc"
#include "game_c0b.inc"
#include "game_c1a.inc"
#include "game_c1b.inc"
#include "game_cc.inc"
#include "game_dead.inc"

const Hook g_hooks[] = {
    { 0xC0BFE2, "MapTileAtXY",       Stage_TileAt,      FM | FX, 0, 0 },
    { 0xC14031, "PlayerTileHandler", PlayerTileHandler, FX,      0, 0 },
    { 0xC12335, "CheckGoldPanels",   Stage_CheckGoldPanels, FM | FX, 0, 0 },
    { 0xC00D20, "Mul16x16",          Mul16x16,          FM | FX, 0, 0 },
    { 0xC00D02, "Mul8x16",           Mul8x16,           FM | FX, 0, 0 },
    { 0xC00CDF, "Random",            Random,            FX,      0, 0 },
    /* port/game/bombs.cpp */
    { 0xC0323F, "BlastExtendUp",     Bombs_ExtendUp,    FM | FX, 0, 0 },
    { 0xC032E5, "BlastExtendDown",   Bombs_ExtendDown,  FM | FX, 0, 0 },
    { 0xC03386, "BlastExtendLeft",   Bombs_ExtendLeft,  FM | FX, 0, 0 },
    { 0xC03423, "BlastExtendRight",  Bombs_ExtendRight, FM | FX, 0, 0 },
    { 0xCC1926, "CheckPassword",     Scenes_CheckPassword, FX,   0, 0 },
    { 0xC0A077, "SpritePieceOffset", SpritePieceOffset, FM | FX, 0, 0 },
    { 0xC09FFB, "SpritePriority",    SpritePriority,    FM | FX, 0, 0 },
    { 0xC0A02D, "SpritePieceAttr",   SpritePieceAttr,   FX,      0, 0 },
    { 0xC0A0B8, "SpriteHighBits",    SpriteHighBits,    FM | FX, 0, 0 },
    { 0xC14E1E, "DrawObjectSprite",  DrawObjectSprite,  FM | FX, 0, 0 },
    { 0xC0A515, "TileGfxIndexAtXY",  Stage_GfxIndexAt,  FM | FX, 0, 0 },
    { 0xC037E2, "FindTileInMap",     Stage_FindTile,     FM | FX, 0, 0 },
    { 0xC03778, "FindItemInMap",     Stage_FindItem,     FM | FX, 0, 0 },
    { 0xC12558, "FindGoldPanels",    Stage_FindGoldPanels, FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC12A9C, "FindExitGate",      Stage_FindExitGate, FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC15028, "EnemyDie",          Enemy_Die,         FM | FX, 0, 0 },
    { 0xC141A8, "PlayerOnExitTile",  PlayerOnExitTile,  FM | FX, 0, 0 },
    { 0xC0A570, "ObjFlashTick",      ObjFlashTick,      FM | FX, 0, 0 },
    { 0xC11E6F, "EnemyStun",         EnemyStun,         FM | FX, 0, 0 },
    { 0xC11EE2, "EnemyHit",          EnemyHit,          FX,      0, 0 },
    { 0xC0FCA4, "StageFrame",        StageFrame,        FM | FX, 0, NO_SHADOW },
    { 0xC0FCC1, "StageFrame@call",   StageFrame,        0, 0, NO_SHADOW, 22, 4 },
    { 0xC0FD31, "StageFrame@FD31",   StageFrame,        0, 0, NO_SHADOW },
    { 0xC0FD3E, "StageFrame@FD3E",   StageFrame,        0, 0, NO_SHADOW },
    { 0xC0BEA6, "ObjTileUpdate",     Object_TileUpdate,     FM | FX, 0, 0 },
    { 0xC0A5C9, "PlayerHitCheck",    Player_HitCheck,   FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC0A675, "PlayerDie",         Player_Die,        FX,      0, IGN_V },
    /* port/game/thrown.cpp (its callers restore [$6A] and go on) */
    { 0xC0EE71, "ThrownDebris",      Thrown_Debris,     FX,      0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC0A743, "ThrownScatter",     Thrown_Scatter,    FX,      0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC0FB20, "StageFrameB",       StageFrameB,       FM | FX, 0, NO_SHADOW },
    { 0xC0FB3D, "StageFrameB@call",  StageFrameB,       0, 0, NO_SHADOW, 21, 4 },
    { 0xC0FB9A, "StageFrameB@FB9A",  StageFrameB,       0, 0, NO_SHADOW },
    { 0xCC0054, "MainLoopFrame",     MainLoopFrame,     FM | FX, 0, NO_SHADOW },
    /* MainLoopFrame continuations (return addresses of its CO_CALLs) */
    { 0xCC0066, "MainLoopFrame@66",  MainLoopFrame,     0, 0, NO_SHADOW },
    { 0xCC00E3, "MainLoopFrame@E3",  MainLoopFrame,     0, 0, NO_SHADOW },
    { 0xCC00E7, "MainLoopFrame@E7",  MainLoopFrame,     0, 0, NO_SHADOW },
    { 0xCC00FC, "MainLoopFrame@FC",  MainLoopFrame,     0, 0, NO_SHADOW },
    { 0xCC0100, "MainLoopFrame@100", MainLoopFrame,     0, 0, NO_SHADOW },
    { 0xCC0104, "MainLoopFrame@104", MainLoopFrame,     0, 0, NO_SHADOW },
    { 0xCC0119, "MainLoopFrame@119", MainLoopFrame,     0, 0, NO_SHADOW },
    { 0xCC011D, "MainLoopFrame@11D", MainLoopFrame,     0, 0, NO_SHADOW },
    { 0xCC0132, "MainLoopFrame@132", MainLoopFrame,     0, 0, NO_SHADOW },
    { 0xCC0140, "MainLoopFrame@140", MainLoopFrame,     0, 0, NO_SHADOW },
    { 0xC14ED5, "EnemyTimerDone", Enemy_TimerDone, FM | FX, 0, 0 },
    /* port/game/player.cpp: BombPlace, TooManyBombs, ObjectOnPlayerCell, BombAtPlayer and
     * BombSetRange are only reached from it */
    { 0xC03082, "BombButton",        Player_BombButton, FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC01797, "ReadJoypads",       ReadJoypads,       0,       0, 0 },
    { 0xC01862, "MultitapCheck",     MultitapCheck,     0,       0, 0 },
    { 0xC01625, "FilterPlayer1Pad",  FilterPlayer1Pad,  FX,      0, 0 },
    { 0xC01602, "InputUpdate",       InputUpdate,       0,       0, 0 },
    { 0xC11C1A, "StageTimer",        StageTimer,        FM | FX, 0, 0 },
    { 0xC11BA3, "ScoreDigits",       ScoreDigits,       FM | FX, 0, 0 },
    { 0xC020FA, "ClearOamBuffer",    ClearOamBuffer,    FM | FX, 0, 0 },
    { 0xC028A7, "SortObjList",       SortObjList,       FM | FX, 0, 0 },
    { 0xC15624, "HarmlessTypeCheck", Enemy_HarmlessType, FM | FX, 0, 0 },
    { 0xC1558E, "EnemyOnPlayerCell", Enemy_OnPlayerCell, FM | FX, 0, 0 },
    { 0xC0DE63, "FreeSlotsA",        FreeSlotsA,        FM | FX, 0, 0 },
    { 0xC0DEA5, "FreeSlotsB",        FreeSlotsB,        FX, 0, 0 },
    { 0xC1540F, "BuildObjLists",     BuildObjLists,     FM | FX, 0, 0 },
    { 0xC10F10, "DrawObjects",       DrawObjects,       FM | FX, 0, 0 },
    { 0xC164FE, "EnemyNoteCells",    Enemy_NoteCells,    FM | FX, 0, 0 },
    { 0xC1531D, "UpdateExitBlocked", UpdateExitBlocked, FM | FX, 0, 0 },
    { 0xC152C5, "ObjectsUpdate",     Enemy_ObjectsUpdate, FM | FX, 0, 0 },
    { 0xC10592, "PlayerTargetCells", PlayerTargetCells, FM | FX, 0, 0 },
    { 0xC0A146, "ObjScreenWrap",     ObjScreenWrap,     FM | FX, 0, 0 },
    { 0xC14DCF, "DrawPieces",        DrawPieces,        FM | FX, 0, 0 },
    { 0xC09D93, "PiecesStart",       PiecesStart,       FM | FX, 0, 0 },
    /* port/game/bombs.cpp: the whole bomb/blast module behind this one entry (DEE7, DEEE, DF30,
     * E0F0 and E980 are only reached from it). Its callers, the stage loops, ignore A/X/Y/flags. */
    { 0xC0E0AA, "BombsUpdate",       Bombs_BombsUpdate, FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC107CB, "BlastHitLights",    Bombs_LightSpecial, FM | FX, 0, 0 },
    { 0xC03185, "BombCellLit",       Bombs_CellLit,     FM | FX, 0, 0 },
    { 0xC144F6, "MagnetUpdate",      Magnet_Update,     FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },   /* (callers: the object AI entries, which return to the object loop) */
    /* The sun boss (bosses.cpp): the states are called by BossEngineTick (CC:EAC4, through
     * JumpThroughPtr), which enters with M16 (rep #$20) and reads only X afterwards, then resets the
     * widths itself: entry FM, exit IGN_M. (Entering with a random M made the fuzz run the draw code 8-bit.) */
#define BOSS_STATE (IGN_A | IGN_Y | IGN_NZ | IGN_C | IGN_V | IGN_M)
    { 0xCCA9EE, "DropperSetup", Dropper_Setup, 0, 0, NO_SHADOW },
    { 0xCCAAF1, "DropperSetup@CCAAF1", Dropper_Setup, FX, FM, NO_SHADOW },
    { 0xCCAB09, "DropperSetup@CCAB09", Dropper_Setup, FX, FM, NO_SHADOW },
    { 0xCCAB21, "DropperSetup@CCAB21", Dropper_Setup, FX, FM, NO_SHADOW },
    { 0xCCAB39, "DropperSetup@CCAB39", Dropper_Setup, FX, FM, NO_SHADOW },
    { 0xCCAB51, "DropperSetup@CCAB51", Dropper_Setup, FX, FM, NO_SHADOW },
    { 0xCCAB69, "DropperSetup@CCAB69", Dropper_Setup, FX, FM, NO_SHADOW },
    { 0xCCA90B, "Explosion_Start", Explosion_Start, FM | FX, 0, BOSS_STATE },
    { 0xCCA92E, "Explosion_Burst", Explosion_Burst, FM | FX, 0, BOSS_STATE },
    { 0xCCA9BE, "ExplosionSpark_Appear", ExplosionSpark_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCCA9E3, "ExplosionSpark_Burn", ExplosionSpark_Burn, FM | FX, 0, BOSS_STATE },
    { 0xCCAB9C, "Dropper_Intro", Dropper_Intro, FM | FX, 0, BOSS_STATE },
    { 0xCCABC4, "Dropper_Travel", Dropper_Travel, FM | FX, 0, BOSS_STATE },
    { 0xCCAC45, "Dropper_Drop", Dropper_Drop, FM | FX, 0, BOSS_STATE },
    { 0xCCAE84, "Dropper_Hurt", Dropper_Hurt, FM | FX, 0, BOSS_STATE },
    { 0xCCAF1D, "Dropper_Dying", Dropper_Dying, FM | FX, 0, BOSS_STATE },
    { 0xCCAF89, "Dropper_Fading", Dropper_Fading, FM | FX, 0, BOSS_STATE },
    { 0xCCB034, "DroppedBomb_Launch", DroppedBomb_Launch, FM | FX, 0, BOSS_STATE },
    { 0xCCB078, "DroppedBomb_Rise", DroppedBomb_Rise, FM | FX, 0, BOSS_STATE },
    { 0xCCB0A9, "DroppedBomb_Climb", DroppedBomb_Climb, FM | FX, 0, BOSS_STATE },
    { 0xCCB0D5, "DroppedBomb_Wait", DroppedBomb_Wait, FM | FX, 0, BOSS_STATE },
    { 0xCCB189, "DroppedBomb_Fall", DroppedBomb_Fall, FM | FX, 0, BOSS_STATE },
    { 0xCCB2BC, "DropMarker_Appear", DropMarker_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCCB2F1, "DropMarker_Blink", DropMarker_Blink, FM | FX, 0, BOSS_STATE },
    { 0xCCB286, "LaunchPuff_Appear", LaunchPuff_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCCB2B1, "LaunchPuff_Burn", LaunchPuff_Burn, FM | FX, 0, BOSS_STATE },
    { 0xCCB30B, "DropperFace_Appear", DropperFace_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCCB336, "DropperFace_Follow", DropperFace_Follow, FM | FX, 0, BOSS_STATE },
    { 0xCCAFA3, "DropperFlash_Appear", DropperFlash_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCCAFD6, "DropperFlash_First", DropperFlash_First, FM | FX, 0, BOSS_STATE },
    { 0xCCB003, "DropperFlash_Second", DropperFlash_Second, FM | FX, 0, BOSS_STATE },
    { 0xCCB33F, "BouncerSetup", Bouncer_Setup, 0, 0, NO_SHADOW },
    { 0xCCB442, "BouncerSetup@CCB442", Bouncer_Setup, FX, FM, NO_SHADOW },
    { 0xCCB45A, "BouncerSetup@CCB45A", Bouncer_Setup, FX, FM, NO_SHADOW },
    { 0xCCB472, "BouncerSetup@CCB472", Bouncer_Setup, FX, FM, NO_SHADOW },
    { 0xCCB48A, "BouncerSetup@CCB48A", Bouncer_Setup, FX, FM, NO_SHADOW },
    { 0xCCB4A2, "BouncerSetup@CCB4A2", Bouncer_Setup, FX, FM, NO_SHADOW },
    { 0xCCB4BA, "BouncerSetup@CCB4BA", Bouncer_Setup, FX, FM, NO_SHADOW },
    { 0xCCB4E9, "Bouncer_Descend", Bouncer_Descend, FM | FX, 0, BOSS_STATE },
    { 0xCCB549, "Bouncer_Bounce", Bouncer_Bounce, FM | FX, 0, BOSS_STATE },
    { 0xCCB6A4, "Bouncer_Seeker", Bouncer_Seeker, FM | FX, 0, BOSS_STATE },
    { 0xCCB6EF, "Bouncer_Ring", Bouncer_Ring, FM | FX, 0, BOSS_STATE },
    { 0xCCB76D, "Bouncer_Hold", Bouncer_Hold, FM | FX, 0, BOSS_STATE },
    { 0xCCB7E9, "Bouncer_Chase", Bouncer_Chase, FM | FX, 0, BOSS_STATE },
    { 0xCCB940, "Bouncer_Hurt", Bouncer_Hurt, FM | FX, 0, BOSS_STATE },
    { 0xCCBA1C, "Bouncer_Dying", Bouncer_Dying, FM | FX, 0, BOSS_STATE },
    { 0xCCBA83, "Bouncer_Fading", Bouncer_Fading, FM | FX, 0, BOSS_STATE },
    { 0xCCBA9D, "BouncerFlash_Appear", BouncerFlash_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCCBAD0, "BouncerFlash_First", BouncerFlash_First, FM | FX, 0, BOSS_STATE },
    { 0xCCBAFD, "BouncerFlash_Second", BouncerFlash_Second, FM | FX, 0, BOSS_STATE },
    { 0xCCBB15, "BouncerSeeker_Appear", BouncerSeeker_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCCBB56, "BouncerSeeker_Seek", BouncerSeeker_Seek, FM | FX, 0, BOSS_STATE },
    { 0xCCBC03, "BouncerSeeker_Burst", BouncerSeeker_Burst, FM | FX, 0, BOSS_STATE },
    { 0xCCBC29, "BouncerShot_Appear", BouncerShot_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCCBC5C, "BouncerShot_Fly", BouncerShot_Fly, FM | FX, 0, BOSS_STATE },
    { 0xCCBCB6, "BouncerEye_Appear", BouncerEye_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCCBCEC, "BouncerEye_Open", BouncerEye_Open, FM | FX, 0, BOSS_STATE },
    { 0xCCBD41, "BouncerEye_Watch", BouncerEye_Watch, FM | FX, 0, BOSS_STATE },
    { 0xCCBE05, "RobotSetup", Robot_Setup, 0, 0, NO_SHADOW },
    { 0xCCBEC0, "RobotSetup@CCBEC0", Robot_Setup, FX, FM, NO_SHADOW },
    { 0xCCBED8, "RobotSetup@CCBED8", Robot_Setup, FX, FM, NO_SHADOW },
    { 0xCCBEF0, "RobotSetup@CCBEF0", Robot_Setup, FX, FM, NO_SHADOW },
    { 0xCCBF08, "RobotSetup@CCBF08", Robot_Setup, FX, FM, NO_SHADOW },
    { 0xCCBF20, "RobotSetup@CCBF20", Robot_Setup, FX, FM, NO_SHADOW },
    { 0xCCBF38, "RobotSetup@CCBF38", Robot_Setup, FX, FM, NO_SHADOW },
    { 0xCCBF50, "RobotSetup@CCBF50", Robot_Setup, FX, FM, NO_SHADOW },
    { 0xCCBF68, "RobotSetup@CCBF68", Robot_Setup, FX, FM, NO_SHADOW },
    { 0xCCBF80, "RobotSetup@CCBF80", Robot_Setup, FX, FM, NO_SHADOW },
    { 0xCCBF98, "RobotSetup@CCBF98", Robot_Setup, FX, FM, NO_SHADOW },
    { 0xCCBFB0, "RobotSetup@CCBFB0", Robot_Setup, FX, FM, NO_SHADOW },
    { 0xCCBFCF, "Robot_Idle", Robot_Idle, FM | FX, 0, BOSS_STATE },
    { 0xCCBFD0, "Robot_Arrive", Robot_Arrive, FM | FX, 0, BOSS_STATE },
    { 0xCCC019, "Robot_Enter", Robot_Enter, FM | FX, 0, BOSS_STATE },
    { 0xCCC050, "Robot_Walk", Robot_Walk, FM | FX, 0, BOSS_STATE },
    { 0xCCC38B, "Robot_Dying", Robot_Dying, FM | FX, 0, BOSS_STATE },
    { 0xCCC3F5, "Robot_Fading", Robot_Fading, FM | FX, 0, BOSS_STATE },
    { 0xCCC40F, "RobotFlash_Appear", RobotFlash_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCCC43A, "RobotFlash_First", RobotFlash_First, FM | FX, 0, BOSS_STATE },
    { 0xCCC467, "RobotFlash_Second", RobotFlash_Second, FM | FX, 0, BOSS_STATE },
    { 0xCCC554, "RobotBomb_Arm", RobotBomb_Arm, FM | FX, 0, BOSS_STATE },
    { 0xCCC596, "RobotBomb_Fuse", RobotBomb_Fuse, FM | FX, 0, BOSS_STATE },
    /* The spawner types $AC-$AE (from the enemy dispatch, interpreted: exact registers). */
    { 0xCCEA4F, "BossEngineSpawnBouncer", BossEngine_SpawnBouncer, 0, 0, 0 },
    { 0xCCEA76, "BossEngineSpawnRobot", BossEngine_SpawnRobot, 0, 0, 0 },
    { 0xCCEA9D, "BossEngineSpawnFinal", BossEngine_SpawnFinal, 0, 0, 0 },
    { 0xCCC63D, "FinalBossSetup", FinalBoss_Setup, 0, 0, NO_SHADOW },
    { 0xCCC77C, "FinalBossSetup@CCC77C", FinalBoss_Setup, FX, FM, NO_SHADOW },
    { 0xCCC794, "FinalBossSetup@CCC794", FinalBoss_Setup, FX, FM, NO_SHADOW },
    { 0xCCC7AC, "FinalBossSetup@CCC7AC", FinalBoss_Setup, FX, FM, NO_SHADOW },
    { 0xCCC7C4, "FinalBossSetup@CCC7C4", FinalBoss_Setup, FX, FM, NO_SHADOW },
    { 0xCCC7DC, "FinalBossSetup@CCC7DC", FinalBoss_Setup, FX, FM, NO_SHADOW },
    { 0xCCC7F4, "FinalBossSetup@CCC7F4", FinalBoss_Setup, FX, FM, NO_SHADOW },
    { 0xCCC80C, "FinalBossSetup@CCC80C", FinalBoss_Setup, FX, FM, NO_SHADOW },
    { 0xCCC824, "FinalBossSetup@CCC824", FinalBoss_Setup, FX, FM, NO_SHADOW },
    { 0xCCC884, "FinalBoss_Appear", FinalBoss_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCCC8D6, "FinalBoss_Patrol", FinalBoss_Patrol, FM | FX, 0, BOSS_STATE },
    { 0xCCCAC4, "FinalBoss_Slam", FinalBoss_Slam, FM | FX, 0, BOSS_STATE },
    { 0xCCCB56, "FinalBoss_Volley", FinalBoss_Volley, FM | FX, 0, BOSS_STATE },
    { 0xCCCC4B, "FinalBoss_Collapse", FinalBoss_Collapse, FM | FX, 0, BOSS_STATE },
    { 0xCCCEEA, "FinalBoss_Pose", FinalBoss_Pose, FM | FX, 0, BOSS_STATE },
    { 0xCCCF14, "FinalBoss_Brighten", FinalBoss_Brighten, FM | FX, 0, BOSS_STATE },
    { 0xCCCF52, "FinalBoss_Hold", FinalBoss_Hold, FM | FX, 0, BOSS_STATE },
    { 0xCCCF82, "FinalBoss_Descend", FinalBoss_Descend, FM | FX, 0, BOSS_STATE },
    { 0xCCCFB6, "FinalBoss_Burst", FinalBoss_Burst, FM | FX, 0, BOSS_STATE },
    { 0xCCD03A, "FinalBoss_Vanish", FinalBoss_Vanish, FM | FX, 0, BOSS_STATE },
    { 0xCCD0B8, "FinalBoss_Reform", FinalBoss_Reform, FM | FX, 0, BOSS_STATE },
    { 0xCCD139, "FinalBoss_Fly", FinalBoss_Fly, FM | FX, 0, BOSS_STATE },
    { 0xCCD2E7, "FinalBoss_Hurt", FinalBoss_Hurt, FM | FX, 0, BOSS_STATE },
    { 0xCCD382, "FinalBoss_Dying", FinalBoss_Dying, FM | FX, 0, BOSS_STATE },
    { 0xCCD3DD, "FinalBoss_Silence", FinalBoss_Silence, FM | FX, 0, BOSS_STATE },
    { 0xCCD416, "FinalBoss_Escape", FinalBoss_Escape, FM | FX, 0, BOSS_STATE },
    { 0xCCD59A, "FinalBoss_Over", FinalBoss_Over, FM | FX, 0, BOSS_STATE },
    { 0xCCD5A3, "FinalBossArm_Appear", FinalBossArm_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCCD5CE, "FinalBossArm_Hang", FinalBossArm_Hang, FM | FX, 0, BOSS_STATE },
    { 0xCCD5FC, "FinalBossArm_Drop", FinalBossArm_Drop, FM | FX, 0, BOSS_STATE },
    { 0xCCD647, "FinalBossArm_Hold", FinalBossArm_Hold, FM | FX, 0, BOSS_STATE },
    { 0xCCD6CA, "FinalBossArm_Lift", FinalBossArm_Lift, FM | FX, 0, BOSS_STATE },
    { 0xCCD733, "FinalBossArm_Sink", FinalBossArm_Sink, FM | FX, 0, BOSS_STATE },
    { 0xCCD770, "FinalBossArm_Fall", FinalBossArm_Fall, FM | FX, 0, BOSS_STATE },
    { 0xCCD7A4, "FinalBossArm_Gone", FinalBossArm_Gone, FM | FX, 0, BOSS_STATE },
    { 0xCCD7C6, "FinalBall_Drop", FinalBall_Drop, FM | FX, 0, BOSS_STATE },
    { 0xCCD813, "FinalBall_Blink", FinalBall_Blink, FM | FX, 0, BOSS_STATE },
    { 0xCCD849, "FinalBall_HandOver", FinalBall_HandOver, FM | FX, 0, BOSS_STATE },
    { 0xCCDA58, "FinalBall_TakeOver", FinalBall_TakeOver, FM | FX, 0, BOSS_STATE },
    { 0xCCDAA8, "FinalBall_Roll", FinalBall_Roll, FM | FX, 0, BOSS_STATE },
    { 0xCCDCF6, "FinalBossHead_Appear", FinalBossHead_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCCDD21, "FinalBossHead_Watch", FinalBossHead_Watch, FM | FX, 0, BOSS_STATE },
    { 0xCCDD70, "FinalBossHead_Fallen", FinalBossHead_Fallen, FM | FX, 0, BOSS_STATE },
    { 0xCCDDA6, "FinalBossHead_Rise", FinalBossHead_Rise, FM | FX, 0, BOSS_STATE },
    { 0xCCDDE2, "FinalBossHead_Rest", FinalBossHead_Rest, FM | FX, 0, BOSS_STATE },
    { 0xCCDE13, "FinalBossHead_Flash", FinalBossHead_Flash, FM | FX, 0, BOSS_STATE },
    { 0xCCDE67, "FinalBossHead_Fade", FinalBossHead_Fade, FM | FX, 0, BOSS_STATE },
    { 0xCCDE83, "FinalBossBeam_Appear", FinalBossBeam_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCCDEBD, "FinalBossBeam_Fall", FinalBossBeam_Fall, FM | FX, 0, BOSS_STATE },
    { 0xCC97F0, "SunSetup",     Sun_Setup,     0, 0, NO_SHADOW },
    { 0xCC98F3, "SunSetup@CC98F3", Sun_Setup, FX, FM, NO_SHADOW },
    { 0xCC990B, "SunSetup@CC990B", Sun_Setup, FX, FM, NO_SHADOW },
    { 0xCC9923, "SunSetup@CC9923", Sun_Setup, FX, FM, NO_SHADOW },
    { 0xCC993B, "SunSetup@CC993B", Sun_Setup, FX, FM, NO_SHADOW },
    { 0xCC9953, "SunSetup@CC9953", Sun_Setup, FX, FM, NO_SHADOW },
    { 0xCC996B, "SunSetup@CC996B", Sun_Setup, FX, FM, NO_SHADOW },
    { 0xCC9983, "SunSetup@CC9983", Sun_Setup, FX, FM, NO_SHADOW },
    { 0xCC999B, "SunSetup@CC999B", Sun_Setup, FX, FM, NO_SHADOW },
    { 0xCC99B3, "SunSetup@CC99B3", Sun_Setup, FX, FM, NO_SHADOW },
    { 0xCC9A85, "SunIntro",     Sun_Intro,     FM | FX, 0, BOSS_STATE },
    { 0xCC9ABA, "SunWalk",      Sun_Walk,      FM | FX, 0, BOSS_STATE },
    { 0xCC9B54, "SunTurnPause", Sun_TurnPause, FM | FX, 0, BOSS_STATE },
    { 0xCC9BDD, "SunStrike",    Sun_Strike,    FM | FX, 0, BOSS_STATE },
    { 0xCC9CA7, "SunHurt",      Sun_Hurt,      FM | FX, 0, BOSS_STATE },
    { 0xCC9D44, "SunDying",     Sun_Dying,     FM | FX, 0, BOSS_STATE },
    { 0xCC9DB4, "SunFading",    Sun_Fading,    FM | FX, 0, BOSS_STATE },
    { 0xCC9EE4, "SunSparkAppear", SunSpark_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCC9F37, "SunSparkBurn", SunSpark_Burn, FM | FX, 0, BOSS_STATE },
    { 0xCC9F51, "SunGlowAppear", SunGlow_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCC9F7C, "SunGlowFollow", SunGlow_Follow, FM | FX, 0, BOSS_STATE },
    { 0xCC9F9E, "SunGlowFade", SunGlow_Fade, FM | FX, 0, BOSS_STATE },
    { 0xCC9FC0, "SunFlareAppear", SunFlare_Appear, FM | FX, 0, BOSS_STATE },
    { 0xCC9FF2, "SunFlareCharge", SunFlare_Charge, FM | FX, 0, BOSS_STATE },
    { 0xCCA022, "SunFlareBurst", SunFlare_Burst, FM | FX, 0, BOSS_STATE },
    { 0xCCA04C, "SunFlareHold", SunFlare_Hold, FM | FX, 0, BOSS_STATE },
    { 0xCCA055, "SunArmRight0", SunArm_Right0, FM | FX, 0, BOSS_STATE },
    { 0xCCA070, "SunArmRight1", SunArm_Right1, FM | FX, 0, BOSS_STATE },
    { 0xCCA089, "SunArmRight2", SunArm_Right2, FM | FX, 0, BOSS_STATE },
    { 0xCCA0A2, "SunArmLeft0", SunArm_Left0, FM | FX, 0, BOSS_STATE },
    { 0xCCA0BB, "SunArmLeft1", SunArm_Left1, FM | FX, 0, BOSS_STATE },
    { 0xCCA0D4, "SunArmLeft2", SunArm_Left2, FM | FX, 0, BOSS_STATE },
    { 0xCCA10B, "SunArmSway", SunArm_Sway, FM | FX, 0, BOSS_STATE },
    { 0xCCA1A2, "SunHandRight", SunHand_Right, FM | FX, 0, BOSS_STATE },
    { 0xCCA1C2, "SunHandLeft", SunHand_Left, FM | FX, 0, BOSS_STATE },
    { 0xCCA203, "SunHandStrike", SunHand_Strike, FM | FX, 0, BOSS_STATE },
    /* The routines every boss calls (bosses.cpp); the generated code of the other bosses calls them
     * through these rows. The adapters leave the registers and flags exactly as the original. */
    { 0xCCE655, "BossObjInsert",  Boss_InsertChild,  FX, 0, 0 },
    { 0xCCE64F, "BossSpawnChild", Boss_SpawnChild,   0,  0, 0 },
    { 0xCC9C62, "BossDefeated",   Boss_Defeated,     0,  0, 0 },
    { 0xCC9C76, "BossNoDieWhileP1Dies", Boss_KeepAlive, 0, 0, 0 },
    { 0xCCA6E9, "BossHurtTick2",  Boss_HurtTick2,    FX, 0, 0 },
    { 0xCCA5BC, "BossHurtTick",   Boss_HurtTick,     FX, 0, 0 },
    { 0xCCA266, "BossFlameSense", Boss_SenseFlames,  FX, 0, 0 },
    { 0xCC96D9, "BossBombObjHit", Boss_SenseThrownBombs, FX, 0, 0 },
    { 0xCCE73D, "BossMoveXFacing", Boss_MoveXFacing, 0,  0, 0 },
    { 0xCCE3A1, "CCE3A1",         Boss_AnchorSprites, 0, 0, 0 },
    { 0xCCE36E, "CCE36E",         Boss_AnchorSpritesDefault, 0, 0, 0 },
    { 0xCCA538, "BossContactP1",  Boss_TouchPlayer,  FX, 0, 0 },
    { 0xC0D843, "ArenaShrinkGate",   Stage_ArenaShrinkGate, FM | FX, 0, 0 },
    { 0xC0D5BB, "ArenaShrinkStep",   Stage_ArenaShrinkStep, FM | FX, 0, 0 },
    { 0xC0D9F0, "CellNearObject",    Stage_CellNearObject,  FM | FX, 0, 0 },
    { 0xC0D88F, "RespawnAnimStep",   Stage_RespawnAnimStep, FM | FX, 0, 0 },
    { 0xC0D98D, "RespawnPick",       Stage_RespawnPick,     FM | FX, 0, 0 },
    { 0xC0D8E8, "StageRespawnTick",  Stage_RespawnTick,     FM | FX, 0, 0 },
    { 0xC0EE1C, "CellCentreXY",      Stage_CellCentre,      FM | FX, 0, 0 },
    { 0xC01ED5, "ClearObjectArea",   ClearObjectArea,   FM | FX, 0, 0 },
    { 0xC0F5AF, "TileLayersInit",    Stage_TileLayersInit,    FM | FX, 0, 0 },
    { 0xC12139, "FindTileC2",        Stage_ListC2Tiles,        FM | FX, 0, 0 },
    { 0xC0F2A0, "DecodeCellRuns",    Stage_DecodeCellRuns,    FM | FX, 0, IGN_V },
    { 0xC0F6E5, "BuildCellMaps",     Stage_BuildCellMaps,     FX, 0, 0 },
    { 0xCC7D95, "UnpackRuns",        Stage_UnpackRuns,        FX, 0, 0 },
    { 0xC11A24, "HudDigits",         HudDigits,         FX,      0, 0 },
    { 0xC108B8, "HudClearRows",      HudClearRows,      0,       0, 0 },
    { 0xC1340A, "TileAnimNextDma",   TileAnimNextDma,   FM | FX, 0, 0 },
    { 0xC13367, "TileAnimTick",      TileAnimTick,      FM | FX, 0, 0 },
    { 0xC02024, "DecodeRunsAt7C",    Stage_DecodeRunsAt7C,    FM | FX, 0, IGN_V },
    { 0xC15888, "UploadGfxRow",      UploadGfxRow,      FM | FX, 0, 0 },
    { 0xC161E8, "EnemyDispatch",     Enemy_Dispatch,     FX,      0, 0 },
    { 0xC09F8E, "DrawPieceToOam",    DrawPieceToOam,    FM | FX, 0, 0 },
    { 0xC09F9A, "PieceToOamTail",     PieceToOamTail,    FM | FX, 0, 0 },
    { 0xC11AAE, "HudScore",          HudScore,          FM | FX, 0, 0 },
    { 0xCC75EB, "PadEdges",          PadEdges,          0,       0, 0 },
    { 0xCCE7AF, "ScanEntries",       ScanEntries,       FX,      0, 0 },
    { 0xCC7731, "WriteScrollRegs",   WriteScrollRegs,   0,       0, 0 },
    { 0xCC779A, "DmaOam",            DmaOam,            0,       0, 0 },
    { 0xCC77CF, "DmaOamInit",         DmaOamInit,        0,       0, 0 },
    { 0xC00F2C, "DmaPalette",        DmaPalette,        0,       0, 0 },
    { 0xCC6B07, "DrawCursorColumn",  DrawCursorColumn,  FX,      0, 0 },
    { 0xCC1BD7, "DrawPasswordCursor", Scenes_DrawPasswordCursor, FX, 0, 0 },
    { 0xCC6A8A, "MenuCursorMove",     MenuCursorMove,    0,       0, 0 },
    { 0xC08D52, "ObjStopY",          Object_StopY,          FM | FX, 0, 0 },
    { 0xC08D3A, "ObjStopX",          Object_StopX,          FM | FX, 0, 0 },
    { 0xC163E8, "ObjClearFracXY",    ObjClearFracXY,    FM | FX, 0, 0 },
    { 0xC16554, "EnemyCellTaken",    Enemy_CellTaken,   FM | FX, 0, 0 },
    { 0xC19BFB, "NearCellCentre",    Object_NearCellCentre, FM | FX, 0, 0 },
    { 0xC177AD, "EnemyKeepToLane",   Enemy_KeepToLane,  FM | FX, 0, 0 },
    { 0xC18074, "EnemyStopAtCentre", Enemy_StopAtCentre, FM | FX, 0, 0 },
    { 0xC16571, "EnemyReadNeighbours", Enemy_ReadNeighbours, FM | FX, 0, 0 },
    { 0xC16466, "EnemyPickRandomMove", Enemy_PickRandomMove, FM | FX, 0, 0 },
    { 0xC163F6, "EnemyStartMove",    Enemy_StartMove,   FM | FX, 0, 0 },
    { 0xC1640A, "EnemySetVelocity",  Enemy_SetVelocity, FM | FX, 0, 0 },
    { 0xC163BB, "EnemyContinueMove", Enemy_ContinueMove, FM | FX, 0, 0 },
    { 0xC16366, "EnemyMoveStep",     Enemy_MoveStep,    FM | FX, 0, 0 },
    { 0xC16315, "EnemyFinishStep",   Enemy_FinishStep,  FM | FX, 0, 0 },
    { 0xC162D7, "EnemyGeneric",      Enemy_UpdateGeneric, FM | FX, 0, 0 },
    { 0xC0A3E0, "ObjMoveX",          ObjMoveX,          FM | FX, 0, 0 },
    { 0xC0A39F, "ObjMoveY",          ObjMoveY,          FM | FX, 0, 0 },
    { 0xC0A380, "ObjMove",           ObjMove,           FM | FX, 0, 0 },
    { 0xC15643, "ObjDrift",          ObjDrift,          FM | FX, 0, 0 },
    { 0xC15177, "EnemyHurtStop",  Enemy_HurtStop, FM | FX, 0, 0 },
    { 0xC15110, "EnemyHurt",      Enemy_Hurt, FM | FX, 0, 0 },
    { 0xC14F25, "EnemyHurtDone",  Enemy_HurtDone, FM | FX, 0, 0 },
    { 0xC150A4, "EnemyFlameCheck", Enemy_FlameCheck, FM | FX, 0, 0 },
    { 0xC14FFB, "EnemyDeathAnim",    Enemy_DeathAnimation, FM | FX, 0, 0 },
    { 0xC14F6A, "EnemyDyingOver",    Enemy_DyingOver,   FM | FX, 0, 0 },
    { 0xC150EE, "EnemyDying",        Enemy_Dying,       FX,      0, 0 },
    { 0xC165D2, "EnemyCommonTick", Enemy_CommonTick, FM | FX, 0, 0 },
    { 0xC0C055, "PlayerSaveMotion",  Player_SaveMotion,  FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC0C2CE, "PlayerApplyInput",  Player_ApplyInput,  FM | FX, 0, 0 },
    { 0xC0C01C, "PlayerMotionUpdate", Player_MotionUpdate, FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    HOOKS_ENEMIES_A
    HOOKS_ENEMIES_B
    HOOKS_MENUS
    HOOKS_OBJECTS
    HOOKS_STAGE
    HOOKS_C0A
    HOOKS_C0B
    HOOKS_C1A
    HOOKS_C1B
    HOOKS_CC
    { 0xCC73ED, "AnimDrawFrame",     AnimDrawFrame,     FX,      0, 0 },
};
const int g_nhooks = sizeof g_hooks / sizeof *g_hooks;

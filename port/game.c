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
void Enemy_UpdateExtraLife(void), Enemy_UpdateBombEater(void), Enemy_UpdateIgniter(void), Enemy_UpdateShooter(void), Enemy_UpdateTeleporter(void), Enemy_UpdateRider(void), Enemy_UpdateCart(void), Enemy_UpdateShuttle(void), Enemy_UpdateTrackBlock(void), Enemy_UpdateLiftOff(void), Enemy_UpdateFurnace(void), Enemy_UpdatePushBlock(void), Enemy_UpdateSpatBomb(void), Enemy_UpdatePulledBomb(void), Enemy_UpdateKickedBomb(void), Enemy_UpdateWalkingBomb(void), Enemy_UpdateThrownBomb(void), Enemy_UpdateSunSpawner(void), Enemy_UpdateDropperSpawner(void), Enemy_UpdateBouncerSpawner(void), Enemy_UpdateRobotSpawner(void), Enemy_UpdateFinalSpawner(void);
void Enemy_CellTaken(void), Enemy_UpdateGeneric(void), Enemy_ReadNeighbours(void), Enemy_PickRandomMove(void);
void Enemy_StartMove(void), Enemy_SetVelocity(void), Enemy_ContinueMove(void), Enemy_MoveStep(void);
void Enemy_FinishStep(void), Enemy_KeepToLane(void), Enemy_StopAtCentre(void), Object_NearCellCentre(void);
void Object_SnapToCell(void), Object_StopOnCell(void);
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
void Enemy_UpdateExit(void), Enemy_UpdateShot(void), Enemy_WalkIn(void), Enemy_ThrowTick(void), Enemy_PickUp(void), Enemy_PlayBombs(void), Enemy_HuntStep(void), Enemy_ResetHunt(void), Enemy_Linger(void),
    Enemy_LookForBorder(void), Enemy_LiftContact(void),
    Enemy_IntroTick(void), Enemy_UpdateLifter(void), Enemy_UpdateJuggler(void); void Enemy_DropCarried(void), Enemy_CarriedTiles(void), Enemy_NoteCells(void), Enemy_HarmlessType(void), Enemy_OnPlayerCell(void), Enemy_PlayerContact(void), Enemy_Dispatch(void), Enemy_ObjectsUpdate(void);
/* port/game/player.cpp */
void Stage_TileAt(void), Stage_GfxIndexAt(void), Stage_CellCentre(void), Stage_FindTile(void), Stage_FindItem(void);
/* port/game/core.cpp */
void Core_VramCopy(void), Core_VramCopyBlanked(void), Core_VramClearAll(void), Core_VramClearLayer3Map(void),
    Core_VramSpriteTiles(void), Core_VramMapRows(void), Core_VramObjectTiles(void), Core_VramStageTiles(void),
    Core_VramLayer3Tiles(void), Core_VramStageMap(void), Core_VramStatusBar(void);
/* port/game/palette.cpp */
void Core_PaletteUpload(void), Core_PaletteClear(void), Core_PaletteLoadStage(void), Core_PaletteAnimate(void);
/* port/game/screen.cpp, pads.cpp, random.cpp */
void Core_ScreenMode(void), Core_ScreenShowWorld(void), Core_ScreenScroll(void), Core_ScreenOpenWindow(void),
    Core_ScreenFadeUp(void), Core_ScreenFadeOut(void);
void Core_PadsUpdate(void), Core_RandomNextFrame(void);
/* port/game/match.cpp */
void Match_Reset(void), Match_CrownLastWinner(void), Match_SwapDiseases(void), Match_CheckBattleOver(void), Match_CheckStageOver(void);
/* port/game/hud.cpp */
void Hud_PauseText(void), Hud_BattlePanels(void), Hud_BattleClock(void), Hud_StageClock(void), Hud_DrawScore(void),
    Hud_UpdateScore(void), Hud_ClockTick(void), Hud_ShowBattleLength(void);
/* port/game/sprites.cpp */
void Sprites_Clear(void), Sprites_DrawAll(void), Sprites_DrawPlayer(void), Sprites_DrawEnemy(void), Sprites_ShareOutPlayerSlots(void),
    Sprites_SortDrawList(void);
/* port/game/object_motion.cpp, object_list.cpp */
void Object_Move(void), Object_Drift(void), Object_Flash(void), Object_Wrap(void), Object_WrapOnScreen(void), Object_Heading(void), Object_UpdateCell(void), Object_TrackDirection(void), Object_ChooseAnimation(void), Object_Animate(void), Object_RestartOwnAnimation(void), Object_AnimateOwn(void);
void Object_StartFrom(void), ObjectList_CreateStageObjects(void), ObjectList_Reset(void), ObjectList_Rebuild(void), ObjectList_RebuildForBattle(void), ObjectList_NotePlayerHeadings(void), ObjectList_NoteAllHeadings(void), ObjectList_NoteFirstPlayerHeading(void);
void Blocks_UpdateDissolving(void), Blocks_UpdateAnimatedCells(void), Blocks_ListForRegrowth(void), Blocks_UpdateRegrowth(void), Blocks_UpdateClosingArena(void), Blocks_ListArena(void), Blocks_SweepArena(void);
void Stage_FindGoldPanels(void), Stage_CheckGoldPanels(void), Stage_FindExitGate(void);
void Stage_TileLayersInit(void), Stage_ListC2Tiles(void), Stage_BuildCellMaps(void), Stage_DecodeCellRuns(void), Stage_DecodeRunsAt7C(void), Stage_UnpackRuns(void);
void Stage_CellBitmapsA(void), Stage_CellBitmapsB(void);
/* The stage lookup as a value (port/game/stage.cpp): no scratch word left behind. */
typedef struct { uint16_t tile, cell; int carry; } StageTile;
StageTile Stage_TileUnder(uint16_t x, uint16_t y);
void Thrown_Scatter(void), Thrown_Debris(void);
void Bombs_ClearBlastMarks(void), Thrown_Update(void), Thrown_UpdateDebris(void), Thrown_SkipMissingFloor(void), Player_KnockDown(void), Player_ThrowOffDisease(void), Player_BombReturned(void), Player_BombButtons(void), Player_HitCheck(void), Player_Die(void);
void Object_TileUpdate(void), Object_StopX(void), Object_StopY(void);
void FieldItems_PutNext(void), ObjectKinds_Update(void), Player_Suffer(void), Player_StopInCell(void), Player_PushOff(void), Player_LeaveSolidCell(void), Player_UpdateInBattle(void), Player_UpdateInStage(void), Player_MotionUpdate(void), Player_SaveMotion(void), Player_ApplyInput(void);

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

static void xbit(uint16_t v, uint16_t m) { SetFlag(FZ, !(v & m)); }
static void xlda(uint16_t v) { g_cpu->a = v; SetNZ16(v); }
static void xldx(uint16_t v) { g_cpu->x = v; SetNZ16(v); }
static void xcmp(uint16_t a, uint16_t b) { SetNZ16(cmp16(a, b)); SetFlag(FC, fc); }


/* --- map scans (stage setup) --- */

/* --- enemies --- */

/* --- input ---
 * $C3/$C4 pad 1 ($C3 word), $C5-$C8 pads 2-4 low/high, $CD-$CF pad present
 * bits, $C9/$CB multitap pads 3/4 serial, $D0/$D1 their present bits, $C2
 * multitap flags ($80 port 1, $40 port 2). Player +$6E = filtered pad. */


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












/* --- object list (the magnets live in port/game/magnet.cpp) --- */
#define ObjectList       0x7E2620   /* object pointers, $FFFF-terminated (words) */
#define ObjectCells      0x7E26A0   /* the cell of each object in ObjectList */

/* C1:7000  Zeroes the $100 bytes of the object at [$85]. */
static void ObjectClear(void)
{
    for (uint16_t y = 0; y < 0x100; y += 2) ind16_set(0x85, y, 0);
}

/* --- stage setup helpers --- */
#define Scratch6000      0x7F6000
#define TileItemList     0x7FE000   /* cell lists the stage setup builds (words) */
#define NormalGameFlagDP 0xBC       /* (reused as the run marker below) */
#define BlastCellType    0x7E5BEE   /* (reused as a destination offset below) */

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

/* --- per-work-item routine files (kept apart so they can be written in parallel) --- */
#include "game_enemies.inc"
#include "game_menus.inc"
#include "game_objects.inc"
#include "game_stage.inc"
#include "game_c0a.inc"
#include "game_c0b.inc"
#include "game_c1a.inc"
#include "game_cc.inc"
#include "game_dead.inc"

const Hook g_hooks[] = {
    { 0xC0BFE2, "MapTileAtXY",       Stage_TileAt,      FM | FX, 0, 0 },
    { 0xC14031, "PlayerTileHandler", PlayerTileHandler, FX,      0, 0 },
    { 0xC12335, "CheckGoldPanels",   Stage_CheckGoldPanels, FM | FX, 0, 0 },
    /* port/game/bombs.cpp */
    { 0xC0323F, "BlastExtendUp",     Bombs_ExtendUp,    FM | FX, 0, 0 },
    { 0xC032E5, "BlastExtendDown",   Bombs_ExtendDown,  FM | FX, 0, 0 },
    { 0xC03386, "BlastExtendLeft",   Bombs_ExtendLeft,  FM | FX, 0, 0 },
    { 0xC03423, "BlastExtendRight",  Bombs_ExtendRight, FM | FX, 0, 0 },
    { 0xCC1926, "CheckPassword",     Scenes_CheckPassword, FX,   0, 0 },
    { 0xC0A515, "TileGfxIndexAtXY",  Stage_GfxIndexAt,  FM | FX, 0, 0 },
    /* core.cpp: VRAM uploads (exact registers) */
    { 0xC01514, "VramCopy",          Core_VramCopy,          0,       0, 0 },
    { 0xC0150B, "VramCopyBlanked",   Core_VramCopyBlanked,   0,       0, 0 },
    { 0xC0154B, "VramClearAll",      Core_VramClearAll,      0,       0, 0 },
    { 0xC0F354, "VramClearLayer3Map", Core_VramClearLayer3Map, FX,    0, 0 },
    { 0xC0211A, "VramSpriteTiles",   Core_VramSpriteTiles,   0,       0, 0 },
    { 0xC0F60E, "VramMapRows",       Core_VramMapRows,       FM | FX, 0, 0 },
    { 0xC0207C, "VramObjectTiles",   Core_VramObjectTiles,   0,       0, 0 },
    { 0xC0F2F5, "VramStageTiles",    Core_VramStageTiles,    FM | FX, 0, 0 },
    { 0xC0F314, "VramLayer3Tiles",   Core_VramLayer3Tiles,   FM | FX, 0, 0 },
    { 0xC0F64D, "VramStageMap",      Core_VramStageMap,      FM | FX, 0, 0 },
    { 0xC0F8B3, "VramStatusBar",     Core_VramStatusBar,     FM | FX, 0, 0 },
    /* palette.cpp: the last three are called by the stage loops (and the scenes' set-up), which load
     * their own registers next */
    { 0xC00F2C, "PaletteUpload",     Core_PaletteUpload,    0,       0, 0 },
    { 0xC01582, "PaletteClear",      Core_PaletteClear,     FM | FX, 0, IGN_A | IGN_Y | IGN_NZ },
    { 0xC01446, "PaletteLoadStage",  Core_PaletteLoadStage, FX,      0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC00617, "PaletteAnimate",    Core_PaletteAnimate,   FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    /* screen.cpp, pads.cpp: called by the stage loops, the stage's start and the NMI bodies, which
     * load their own registers next */
    { 0xC0F02A, "ScreenMode",        Core_ScreenMode,       FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC00000, "ScreenShowWorld",   Core_ScreenShowWorld,  FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC0159E, "ScreenScroll",      Core_ScreenScroll,     FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC0096C, "ScreenOpenWindow",  Core_ScreenOpenWindow, FX,      0, IGN_NZ | IGN_C | IGN_V },
    { 0xC00C36, "ScreenFadeUp",      Core_ScreenFadeUp,     0,       0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC00BD6, "ScreenFadeOut",     Core_ScreenFadeOut,    0,       0, NO_SHADOW },
    { 0xC00BE5, "ScreenFadeOut@1",   Core_ScreenFadeOut,    0,       0, NO_SHADOW },
    { 0xC00C04, "ScreenFadeOut@2",   Core_ScreenFadeOut,    0,       0, NO_SHADOW },
    { 0xC00C2A, "ScreenFadeOut@3",   Core_ScreenFadeOut,    0,       0, NO_SHADOW },
    { 0xC01602, "PadsUpdate",        Core_PadsUpdate,       0,       0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC00CAA, "RandomNextFrame",   Core_RandomNextFrame,  FM | FX, 0, 0 },
    /* match.cpp: called by the stage loops */
    { 0xC00D34, "MatchReset",        Match_Reset,           FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC00B8A, "MatchCrownLastWinner", Match_CrownLastWinner, FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC005EA, "MatchSwapDiseases", Match_SwapDiseases,    FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC00A38, "MatchCheckBattleOver", Match_CheckBattleOver, FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC1363E, "MatchCheckStageOver",  Match_CheckStageOver,  FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    /* sprites.cpp */
    /* hud (hud.cpp): the NMI bodies and the stage loops call them and load their own registers next */
    { 0xC107F1, "HudPauseText",     Hud_PauseText,         FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC11356, "HudBattlePanels",  Hud_BattlePanels,      FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC11D41, "HudBattleClock",   Hud_BattleClock,       FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC11D94, "HudStageClock",    Hud_StageClock,        FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC11AAE, "HudScore",         Hud_DrawScore,         FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC11BA3, "HudScoreGlyphs",   Hud_UpdateScore,       FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC11C1A, "HudClockTick",     Hud_ClockTick,         FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC119EE, "HudBattleLength",  Hud_ShowBattleLength,  FM | FX, 0, 0 },   /* (C0:0D55 leaves its X) */
    { 0xC020FA, "SpritesClear",      Sprites_Clear,         FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC10F10, "SpritesDrawAll",    Sprites_DrawAll,       FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC09C7B, "SpritesDrawPlayer", Sprites_DrawPlayer,    FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC14DBB, "SpritesDrawEnemy",  Sprites_DrawEnemy,     FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC02821, "SpritesShareOutSlots", Sprites_ShareOutPlayerSlots, FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC028A7, "SpritesSortDrawList",  Sprites_SortDrawList,  FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    /* object_motion.cpp, object_list.cpp */
    { 0xC0A380, "ObjectMove",            Object_Move,                 FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC15643, "ObjectDrift",           Object_Drift,                FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC0A570, "ObjectFlash",           Object_Flash,                FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC0A146, "ObjectWrap",            Object_Wrap,                 FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC13F90, "ObjectWrapOnScreen",    Object_WrapOnScreen,         FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC0A8D3, "ObjectHeading",         Object_Heading,              FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC0A4F7, "ObjectUpdateCell",      Object_UpdateCell,           FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC022E2, "ObjectTrackDirection",  Object_TrackDirection,       FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC0224A, "ObjectChooseAnim",      Object_ChooseAnimation,      FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC0A120, "ObjectAnimate",         Object_Animate,              FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC14E82, "ObjectRestartOwnAnim",  Object_RestartOwnAnimation,  FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC153D4, "ObjectAnimateOwn",      Object_AnimateOwn,           FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC02196, "ObjectStartFrom",       Object_StartFrom,            FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC01D91, "ObjectListCreate",      ObjectList_CreateStageObjects, FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC01EB1, "ObjectListReset",       ObjectList_Reset,            0,       0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC1540F, "ObjectListRebuild",     ObjectList_Rebuild,          FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC028F6, "ObjectListBattle",      ObjectList_RebuildForBattle, FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC10592, "ObjectListPlayers",     ObjectList_NotePlayerHeadings, FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC105F7, "ObjectListHeadings",    ObjectList_NoteAllHeadings,  FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC10652, "ObjectListFirst",       ObjectList_NoteFirstPlayerHeading, FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC0DCB4, "BlocksDissolve", Blocks_UpdateDissolving, FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC0DA42, "BlocksAnimate", Blocks_UpdateAnimatedCells, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC0F428, "BlocksListGrowing", Blocks_ListForRegrowth, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC0D8E8, "BlocksGrow", Blocks_UpdateRegrowth, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC0F4A1, "BlocksListArena", Blocks_ListArena, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC0E076, "BlocksSweepArena", Blocks_SweepArena, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC0D843, "BlocksCloseArena", Blocks_UpdateClosingArena, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC037E2, "FindTileInMap",     Stage_FindTile,     FM | FX, 0, 0 },
    { 0xC03778, "FindItemInMap",     Stage_FindItem,     FM | FX, 0, 0 },
    { 0xC12558, "FindGoldPanels",    Stage_FindGoldPanels, FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC12A9C, "FindExitGate",      Stage_FindExitGate, FM | FX, 0, IGN_A | IGN_X | IGN_Y | IGN_NZ | IGN_C | IGN_V },
    { 0xC15028, "EnemyDie",          Enemy_Die,         FM | FX, 0, 0 },
    { 0xC141A8, "PlayerOnExitTile",  PlayerOnExitTile,  FM | FX, 0, 0 },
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
    { 0xC0A474, "PlayerUpdateBattle", Player_UpdateInBattle, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC03686, "PlayerSuffers", Player_Suffer, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC0456D, "PlayerStopsInCell", Player_StopInCell, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC0838C, "PlayerPushedOff", Player_PushOff, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC13D83, "PlayerLeavesSolidCell", Player_LeaveSolidCell, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC08230, "ObjectKindUpdate", ObjectKinds_Update, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC09615, "FieldItemsNext", FieldItems_PutNext, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC15489, "PlayerUpdateStage", Player_UpdateInStage, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC02945, "BombButtons", Player_BombButtons, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC0E432, "BombReturned", Player_BombReturned, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC0E303, "BombClearMarks", Bombs_ClearBlastMarks, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC08974, "BombMoves", Thrown_Update, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC093F6, "ItemFlies", Thrown_UpdateDebris, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC12F6C, "BombSkipsHoles", Thrown_SkipMissingFloor, FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC084BB, "PlayerKnockDown", Player_KnockDown, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC0980D, "PlayerThrowsOffDisease", Player_ThrowOffDisease, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC15624, "HarmlessTypeCheck", Enemy_HarmlessType, FM | FX, 0, 0 },
    { 0xC1558E, "EnemyOnPlayerCell", Enemy_OnPlayerCell, FM | FX, 0, 0 },
    { 0xC164FE, "EnemyNoteCells",    Enemy_NoteCells,    FM | FX, 0, 0 },
    { 0xC152C5, "ObjectsUpdate",     Enemy_ObjectsUpdate, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },   /* one caller, C0:FCD5; C1:0F10, next, takes no registers */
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
    { 0xCCA266, "BossFlameSense", Boss_SenseFlames,  FX, 0, IGN_C | IGN_V },
    { 0xCC96D9, "BossBombObjHit", Boss_SenseThrownBombs, FX, 0, IGN_C | IGN_V },
    { 0xCCE73D, "BossMoveXFacing", Boss_MoveXFacing, 0,  0, 0 },
    { 0xCCE3A1, "CCE3A1",         Boss_AnchorSprites, 0, 0, 0 },
    { 0xCCE36E, "CCE36E",         Boss_AnchorSpritesDefault, 0, 0, 0 },
    { 0xCCA538, "BossContactP1",  Boss_TouchPlayer,  FX, 0, 0 },
    { 0xC0EE1C, "CellCentreXY",      Stage_CellCentre,      FM | FX, 0, 0 },
    { 0xC0F5AF, "TileLayersInit",    Stage_TileLayersInit,    FM | FX, 0, 0 },
    { 0xC12139, "FindTileC2",        Stage_ListC2Tiles,        FM | FX, 0, 0 },
    { 0xC0F2A0, "DecodeCellRuns",    Stage_DecodeCellRuns,    FM | FX, 0, IGN_V },
    { 0xC0F6E5, "BuildCellMaps",     Stage_BuildCellMaps,     FX, 0, 0 },
    { 0xCC7D95, "UnpackRuns",        Stage_UnpackRuns,        FX, 0, 0 },
    { 0xC1340A, "TileAnimNextDma",   TileAnimNextDma,   FM | FX, 0, 0 },
    { 0xC13367, "TileAnimTick",      TileAnimTick,      FM | FX, 0, 0 },
    { 0xC02024, "DecodeRunsAt7C",    Stage_DecodeRunsAt7C,    FM | FX, 0, IGN_V },
    { 0xC15888, "UploadGfxRow",      UploadGfxRow,      FM | FX, 0, 0 },
    { 0xC161E8, "EnemyDispatch",     Enemy_Dispatch,     FX,      0, IGN_REGS | IGN_C | IGN_V },
    { 0xCC75EB, "PadEdges",          PadEdges,          0,       0, 0 },
    { 0xCCE7AF, "ScanEntries",       ScanEntries,       FX,      0, 0 },
    { 0xCC7731, "WriteScrollRegs",   WriteScrollRegs,   0,       0, 0 },
    { 0xCC779A, "DmaOam",            DmaOam,            0,       0, 0 },
    { 0xCC77CF, "DmaOamInit",         DmaOamInit,        0,       0, 0 },
    { 0xCC6B07, "DrawCursorColumn",  DrawCursorColumn,  FX,      0, 0 },
    { 0xCC1BD7, "DrawPasswordCursor", Scenes_DrawPasswordCursor, FX, 0, 0 },
    { 0xCC6A8A, "MenuCursorMove",     MenuCursorMove,    0,       0, 0 },
    { 0xC08D52, "ObjStopY",          Object_StopY,          FM | FX, 0, 0 },
    { 0xC08D3A, "ObjStopX",          Object_StopX,          FM | FX, 0, 0 },
    { 0xC163E8, "ObjClearFracXY",    ObjClearFracXY,    FM | FX, 0, 0 },
    { 0xC16554, "EnemyCellTaken",    Enemy_CellTaken,   FM | FX, 0, 0 },
    { 0xC19BFB, "NearCellCentre",    Object_NearCellCentre, FM | FX, 0, 0 },
    { 0xC1C6D6, "ObjSnapToCell",     Object_SnapToCell,     FM | FX, 0, IGN_C | IGN_V },
    { 0xC1C6CE, "ObjStopAndSnap",    Object_StopOnCell,     FM | FX, 0, IGN_C | IGN_V },
    { 0xC177AD, "EnemyKeepToLane",   Enemy_KeepToLane,  FM | FX, 0, 0 },
    { 0xC18074, "EnemyStopAtCentre", Enemy_StopAtCentre, FM | FX, 0, 0 },
    { 0xC16571, "EnemyReadNeighbours", Enemy_ReadNeighbours, FM | FX, 0, 0 },
    { 0xC16466, "EnemyPickRandomMove", Enemy_PickRandomMove, FM | FX, 0, 0 },
    { 0xC163F6, "EnemyStartMove",    Enemy_StartMove,   FM | FX, 0, 0 },
    { 0xC1640A, "EnemySetVelocity",  Enemy_SetVelocity, FM | FX, 0, 0 },
    { 0xC163BB, "EnemyContinueMove", Enemy_ContinueMove, FM | FX, 0, 0 },
    { 0xC16366, "EnemyMoveStep",     Enemy_MoveStep,    FM | FX, 0, 0 },
    { 0xC16315, "EnemyFinishStep",   Enemy_FinishStep,  FM | FX, 0, 0 },
    /* the enemy types that report nothing: only the type dispatch (native) enters them */
    { 0xC1CA78, "Enemy96", Enemy_UpdateExtraLife, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC1B347, "Enemy95", Enemy_UpdateBombEater, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC1BA6B, "Enemy91", Enemy_UpdateIgniter, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC1C091, "Enemy90", Enemy_UpdateShooter, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC1C473, "Enemy98", Enemy_UpdateTeleporter, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC196FA, "Enemy99", Enemy_UpdateRider, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC1989E, "Enemy9A", Enemy_UpdateCart, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC19C66, "Enemy9C", Enemy_UpdateShuttle, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC1A1ED, "Enemy9D", Enemy_UpdateTrackBlock, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC1A43F, "Enemy9E", Enemy_UpdateLiftOff, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC1A8CE, "Enemy9F", Enemy_UpdateFurnace, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC1A6F3, "EnemyA2", Enemy_UpdatePushBlock, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC1AAC0, "EnemyA3", Enemy_UpdateSpatBomb, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC1AB52, "EnemyA9", Enemy_UpdatePulledBomb, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC1B0E0, "EnemyAF", Enemy_UpdateKickedBomb, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC1B07D, "EnemyB0", Enemy_UpdateWalkingBomb, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC1B1AE, "EnemyB1", Enemy_UpdateThrownBomb, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xCCEA01, "EnemyAA", Enemy_UpdateSunSpawner, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xCCEA28, "EnemyAB", Enemy_UpdateDropperSpawner, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xCCEA4F, "EnemyAC", Enemy_UpdateBouncerSpawner, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xCCEA76, "EnemyAD", Enemy_UpdateRobotSpawner, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xCCEA9D, "EnemyAE", Enemy_UpdateFinalSpawner, FM | FX, 0, IGN_REGS | IGN_C | IGN_V },
    { 0xC162D7, "EnemyGeneric",      Enemy_UpdateGeneric, FM | FX, 0, 0 },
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
    HOOKS_ENEMIES
    HOOKS_MENUS
    HOOKS_OBJECTS
    HOOKS_STAGE
    HOOKS_C0A
    HOOKS_C0B
    HOOKS_C1A
    HOOKS_CC
    { 0xCC73ED, "AnimDrawFrame",     AnimDrawFrame,     FX,      0, 0 },
};
const int g_nhooks = sizeof g_hooks / sizeof *g_hooks;

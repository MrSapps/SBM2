#!/bin/bash
# Fuzzes every hook adapter of the port/game modules against the interpreter (hybrid --fuzz):
# forced calls on random object records / scratch / registers at points of a replay.
#   tools/fuzz_modules.sh [SEEDS [CALLS [RUN...]]]      default 3 seeds, 60 calls, the battle scripts
# Exit status 0 = every forced call matched. A failure prints the hook, the seed and call and the
# first differing byte; repeat just that call with  hybrid ROM RUN --fuzz HOOK --fuzz-only S:C.
cd "$(dirname "$0")/.." || exit 2
SEEDS=${1:-3}; CALLS=${2:-60}; shift 2 2>/dev/null
RUNS=("$@"); [ ${#RUNS[@]} -eq 0 ] && RUNS=(bot/test/battle/battle1.txt bot/test/battle/battle2.txt)
ROM=${ROM:-baserom.sfc}
HYB=build/port/hybrid
# Adapters that take an object in [$6A] get the full treatment (random record, scratch, registers).
# The bomb ones read pointers the game sets up (the bomb in [$7C]), so
# they run with --fuzz-light: the game state stays as the replay has it, only registers and flags
# are random. Names as in the hook table (port/game.c); module in the comment.
LIGHT=(
  BlastExtendUp,BlastExtendDown,BlastExtendLeft,BlastExtendRight   # bombs
  BombsUpdate,BombCellLit,BlastHitLights                           # bombs
)
HOOKS=(
  BombButtons,BombReturned,BombClearMarks,BombMoves,ItemFlies,BombSkipsHoles,PlayerKnockDown,PlayerThrowsOffDisease,PlayerHitCheck,PlayerDie                              # player
  PlayerMotionUpdate,PlayerSaveMotion,PlayerApplyInput             # player_motion
  ObjTileUpdate,ObjStopX,ObjStopY                                  # objects
  NearCellCentre,EnemyCellTaken,EnemyReadNeighbours                # enemies
  EnemyPickRandomMove,EnemyStartMove,EnemySetVelocity              # enemies
  EnemyContinueMove,EnemyMoveStep,EnemyFinishStep                  # enemies
  EnemyKeepToLane,EnemyStopAtCentre,EnemyGeneric                   # enemies
  EnemyFlameCheck,EnemyHurt,EnemyHurtStop                          # enemies
  EnemyHurtDone,EnemyDying,EnemyTimerDone                          # enemies
  EnemyDie,EnemyDeathAnim,EnemyDyingOver,EnemyCommonTick             # enemies
  EnemyNoteCells,HarmlessTypeCheck,EnemyOnPlayerCell,PlayerEnemyContact  # enemies
  SightScanVert,SightScanHoriz,SightScanHorizTarget,SightScanVertTarget,SeesP1,SeesP1XRay   # enemies (sight)
  ChaseDirToP1,ChaseStartLeg,ChaseStartHoriz,ChaseStartVert,ChaseDetour,ChaseStep,ChaseUpdate  # enemies (chase)
  CarriedDrop,CarriedCopyTiles                                     # enemies (carriers)
  Enemy85,Enemy82,EnemyFaceDirB                                    # enemies (the chaser types)
  Enemy89,Enemy88,Enemy89Attack,Enemy88Attack,EnemySpawnBlast,EnemyBlastWait,EnemyAttackStart,EnemyResetAI,ChaseFaceDir,ObjGfxCellUpdate   # enemies (the blasters)
  Enemy93,Enemy93ChaseAnim,Enemy93SpeedUp                          # enemies ($93)
  Enemy8A,Enemy97,Enemy8ASwitchMode,Enemy97SwitchMode,ChaseAnimFromDir   # enemies ($8A, $97)
  Enemy86,Enemy86Wait,Enemy86Move,Enemy86PickDir                   # enemies ($86)
  Enemy8B,Enemy8BPose,Enemy8BStep                                  # enemies ($8B)
  Enemy87,Enemy87DropBlock                                         # enemies ($87)
  Enemy8E,Enemy8ETryStep,Enemy8EMoveStep,Enemy8EPickDir            # enemies ($8E)
  JumpPad,JumpPadLand,JumpPadThrow,PlayerGrab                      # enemies (the jump pads $A0 / $E0)
  Enemy92,Enemy92Pre,Enemy92Attack,Enemy92AttackHit,Enemy92StartAttack   # enemies ($92)
  EnemyType0                                                       # enemies (the exit $80)
  Enemy96,Enemy95,Enemy91                                          # enemies_hunters
  EnemyShotB2                                                      # enemies (the shot $B2)
  EnemyWalkIn,EnemyThrowTick,EnemyPickUp,EnemyPlayBombs,EnemyHuntStep,EnemyResetHunt,EnemyLinger,EnemyLookForBorder,EnemyLiftContact,EnemyIntroTick,EnemyLifter,EnemyJuggler                          # enemies (the mini-bosses $A4-$A8)
  EnemyType1,ChargeStep,ChargeCheck,ChargeSight,ChargeHoriz,ChargeVert   # enemies ($81)
  Enemy8C,ChaseTick,ChaseKeep,ChaseLook,ChaseClaim,ChaseStart,ChaseTrackWords,ChaseRelease,ChaseGiveUp,EnemyFaceDir   # enemies ($8C)
  SunIntro,SunWalk,SunTurnPause,SunStrike,SunHurt,SunDying,SunFading   # bosses (the sun)
  SunSparkAppear,SunSparkBurn                                      # bosses (its sparks)
  SunGlowAppear,SunGlowFollow,SunGlowFade,SunFlareAppear           # bosses (the sun's parts)
  SunFlareCharge,SunFlareBurst,SunFlareHold,SunArmSway             # bosses (the sun's parts)
  SunArmRight0,SunArmRight1,SunArmRight2,SunArmLeft0,SunArmLeft1,SunArmLeft2   # bosses (its arms)
  SunHandRight,SunHandLeft,SunHandStrike                           # bosses (its hands)
  SunFlash_Appear,SunFlash_First,SunFlash_Second,TouchMarker_Gone   # bosses
  FadesStep,FadesStart,FadesReset,SceneRandom,SceneRandomBelow      # palette_fades, scene_random
  BossObjInsert,BossSpawnChild,BossDefeated,BossNoDieWhileP1Dies    # bosses (every boss)
  BossHurtTick2,BossHurtTick,BossFlameSense,BossBombObjHit          # bosses (every boss)
  BossMoveXFacing,CCE3A1,CCE36E,BossContactP1                       # bosses (every boss)
  FinalBoss_Appear,FinalBoss_Patrol,FinalBoss_Slam,FinalBoss_Volley,FinalBoss_Collapse,FinalBoss_Pose,FinalBoss_Brighten,FinalBoss_Hold,FinalBoss_Descend,FinalBoss_Burst,FinalBoss_Vanish,FinalBoss_Reform,FinalBoss_Fly,FinalBoss_Hurt,FinalBoss_Dying,FinalBoss_Silence,FinalBoss_Escape,FinalBoss_Over   # bosses (the 5-8 final boss)
  FinalBossArm_Appear,FinalBossArm_Hang,FinalBossArm_Drop,FinalBossArm_Hold,FinalBossArm_Lift,FinalBossArm_Sink,FinalBossArm_Fall,FinalBossArm_Gone,FinalBossHead_Appear,FinalBossHead_Watch,FinalBossHead_Fallen,FinalBossHead_Rise,FinalBossHead_Rest,FinalBossHead_Flash,FinalBossHead_Fade,FinalBossBeam_Appear,FinalBossBeam_Fall   # bosses (the final boss's arms, head, beam)
  FinalBall_Drop,FinalBall_Blink,FinalBall_HandOver,FinalBall_TakeOver,FinalBall_Roll   # bosses (the final boss's balls)
  EnemyAA,EnemyAB,EnemyAC,EnemyAD,EnemyAE                          # enemies (the boss spawners)
  Enemy90,Enemy98,Enemy99                                          # enemies (world 3: mounts and riders)
  Enemy9A,Enemy9C,Enemy9D,Enemy9E,Enemy9F,EnemyA2,EnemyA3          # enemies (the machines)
  EnemyA9,EnemyAF,EnemyB0,EnemyB1                                  # enemies (bombs on the move)
  ObjSnapToCell,ObjStopAndSnap                                     # objects
  Bouncer_Descend,Bouncer_Bounce,Bouncer_Seeker,Bouncer_Ring,Bouncer_Hold,Bouncer_Chase,Bouncer_Hurt,Bouncer_Dying,Bouncer_Fading,BouncerFlash_Appear,BouncerFlash_First,BouncerFlash_Second   # bosses (the 3-8 bouncer)
  BouncerShot_Appear,BouncerShot_Fly,BouncerSeeker_Appear,BouncerSeeker_Seek,BouncerSeeker_Burst,BouncerEye_Appear,BouncerEye_Open,BouncerEye_Watch   # bosses (its shots, seekers and eye)
  ThrownScatter,ThrownDebris                                       # thrown
  MapTileAtXY,TileGfxIndexAtXY,CellCentreXY                        # stage
  FindTileInMap,FindItemInMap                                      # stage
  TileLayersInit,BuildCellMaps,DecodeCellRuns,UnpackRuns                 # stage (setup decoders; not DecodeRunsAt7C: a row count of 0 runs 65536 rows)
  FindGoldPanels,CheckGoldPanels,FindExitGate                      # stage (the exit)
  SoundQueuePush,SoundCmd,SoundCmdRaw,SoundCmdVol,SoundCmdFade     # sound
  VramCopy,VramCopyBlanked,VramClearAll,VramClearLayer3Map,VramSpriteTiles,VramMapRows   # core (VRAM uploads)
  VramObjectTiles,VramStageTiles,VramLayer3Tiles,VramStageMap,VramStatusBar   # core (the stage's uploads)
  PaletteUpload,PaletteClear,PaletteLoadStage,PaletteAnimate       # palette
  ScreenMode,ScreenShowWorld,ScreenScroll,ScreenOpenWindow,ScreenFadeUp,PadsUpdate,RandomNextFrame   # screen, pads, random
  SpritesClear,SpritesDrawAll,SpritesDrawPlayer,SpritesDrawEnemy,SpritesShareOutSlots,SpritesSortDrawList   # sprites
  ObjectMove,ObjectDrift,ObjectFlash,ObjectWrap,ObjectWrapOnScreen,ObjectHeading,ObjectUpdateCell,ObjectTrackDirection,ObjectChooseAnim,ObjectAnimate,ObjectRestartOwnAnim,ObjectAnimateOwn,ObjectStartFrom,ObjectListCreate,ObjectListReset,ObjectListRebuild,ObjectListBattle,ObjectListPlayers,ObjectListHeadings,ObjectListFirst   # objects
  PlayerSuffers,PlayerStopsInCell,PlayerPushedOff,PlayerLeavesSolidCell,ObjectKindUpdate   # player (its disease, thrown off a cell), the dispatch by kind
  BattleArena,PlayerOnArenaFloor,PlayerInArena,PlayerJumps         # battle_arena, player_arena, crowd
  ComputerPlayer,BattleFrame                                       # computer_player, battle_frame
  StageLoadTiles,StageIntroTiles,StageLoadBackground,StageBuildField   # stage_setup, tile_runs
  StageSpawnObjects,StageExitGate,StageFindCells,StageClearBlastMap   # stage_objects, special_cells
  StageThinBlocks,StageHideItems                                   # stage_items
  StageReset,BattleReset,StageWindow,StagePlacePlayer,BattlePlacePlayers,StageKeepKit   # stage_reset, stage_window, player_start
  StagePlayerFrame,PlayerOnSpring,PlayerOffSpring,PlayerMindsBelts # stage_frame, stage_world, player (the floor, springs, belts)
  PlayerUpdateBattle,PlayerUpdateStage,FieldItemsNext              # player (the walls, the items), field items
  HudPauseText,HudBattlePanels,HudBattleClock,HudStageClock,HudScore,HudScoreGlyphs,HudClockTick,HudBattleLength   # hud
  MenuOptionFirst,MenuOptionSecond,MenuOptionThird,MenuOptionPointers,MenuPads,MenuListPlain,MenuListSmall,MenuMoveX,MenuMoveY,MenuMoveXMirrored,AnimStart,AnimDrawPieces,FindRecord,ClearRecords,RecInsert,RecInsertDefault,ScenePalettes,SceneBanks,SceneBankUpload,SceneClearScroll,SceneRegisters,SceneNibbles,SceneRows   # menu, scenes, scene_tasks, scene_graphics
  MatchReset,MatchCrownLastWinner,MatchSwapDiseases,MatchCheckBattleOver,MatchCheckStageOver   # match
  Sound11,Sound12,Sound1B,Sound1C,Sound1D,Sound0C,Sound2F,Sound13,Sound30
  CellMapsA,CellMapsB                                # stage (cell bit maps)
  IntroBannerHold,IntroBannerOpen,IntroBannerZoom,IntroEmblemOpen,IntroEmblemRun,IntroEmblemSecond,IntroFade,IntroOpen,IntroReturnA,IntroReturnB,IntroReturnC,IntroSecondFade,IntroSecondOpen,IntroSecondRun,IntroSecondSprite1,IntroSecondSprite2,IntroSecondSprite3,IntroSecondSprite4,IntroSecondSprite5,IntroSkip,IntroSkipHold,IntroSprite1,IntroSprite2,IntroSprite3,IntroSprite4,IntroSprite5,IntroSpriteDrift,IntroSpriteShow,IntroSpriteWait,IntroWait   # scenes
  BlocksDissolve,BlocksAnimate,BlocksListGrowing,BlocksGrow,BlocksCloseArena,BlocksListArena,BlocksSweepArena   # blocks
  TitleOpen,TitleOpenWaited,TitleRestart,TitleReopen,TitleSettle,TitleHold,TitleHoldWaited,TitleReady,TitleBackSprite1,TitleBackSprite2,TitleBackRun,TitleLogo1,TitleLogo2,TitleLogo3,TitleLogo4,TitleLogo5,TitleLogoRun,TitleMenu,TitleDemo,TitleLeave,TitleSecretCode,TitleCursorOpen,TitleCursor,TitleCursorMove,TitleCursorMoving   # scenes
  StageSelectOpen,StageSelectChoose,StageSelectConfirm,StageSelectFlash,StageSelectLeave,StageSelectArrowsAppear,StageSelectArrows,StageSelectDrawFrame,ArrowAStart,ArrowAShown,ArrowBStart,ArrowBShown,AnimDrawFrame   # scenes
  StageStart,StageRestart,StageRestartSetup   # scenes (stage start)
  ContinueOpen,ContinueChoose,ContinueFade,ContinueLeave,ChoiceDraw,ContinueTitle,ContinueTitleWait,ContinueAnswerEnd,ContinueAnswer,ContinueRise   # scenes (continue screen)
  SceneFadeIn,SceneFadeOut,PasswordOpen,PasswordBegin,PasswordEnter,PasswordAccepted,PasswordSecret,PasswordLeave,PasswordSign1,PasswordSign2,PasswordSign3,PasswordSign4,PasswordSign,PasswordSignWrong,PasswordSignRight,PasswordSignStays   # scene, password_screen
  BattleMenuOpen,BattleMenuDrawPointers,BattleMenuDrawPlayers,BattleMenuDrawTeams,BattleMenuDrawRules,BattleMenuMatch,BattleMenuShowTeams,BattleMenuTeams,BattleMenuShowPlayers,BattleMenuPlayers,BattleMenuOpenRules,BattleMenuShowRules,BattleMenuRules   # battle_menu
  StoryMapOpenFirst,StoryMapWatchFirst,StoryMapLeaveFirst,StoryMapOpenAfterWorld1,StoryMapOpenAfterWorld2,StoryMapOpenAfterWorld3,StoryMapOpenAfterWorld4,StoryMapWatch,StoryMapLeave,StoryMapCastle1Burns,StoryMapCastle1,StoryMapCastle2Burns,StoryMapCastle2,StoryMapCastle3Burns,StoryMapCastle3,StoryMapCastle4Burns,StoryMapCastle4,StoryMapCastle5Burns,StoryMapCastle5,StoryMapCastle,StoryMapWayTo1,StoryMapWayTo2,StoryMapWayTo3,StoryMapWayTo4,StoryMapWayTo5,StoryMapWay,StoryMapFire,StoryMapBlastStart,StoryMapBlast,StoryMapCastle1Lights,StoryMapCastle2Lights,StoryMapCastle5Lights   # story_map
  TieOpen,TieWait,TieLeave,TieBomber1,TieBomber2,TieBomber3,TieBomber4,TieBomberTurn,TieBomberFly   # scenes (a battle without a winner)
  ResultsOpenTeam,ResultsOpen,ResultsTally,TallyPair,CountAllTrophies,ResultsWait,ResultsLeave,WinnerOpen,WinnerRise,WinnerFall,WinnerLanded,TrophiesOpen,TrophiesTeam,TrophiesSingle,TrophiesDraw,SparkOpen,SparkRun1,SparkRun2,SparkLast,Panel1,Panel2,Panel3,Panel4,PanelRun,Accelerate   # scenes (battle results)
  ChampionOpen,ChampionPlay,ChampionShow,ChampionLeave,BannerStep,BackdropScriptStep,CopyTileRows,ChampionCheer,ChampionBomber1,ChampionBomber2,ChampionBomber3,ChampionBomber4,ChampionBomberRun,ChampionTeamRun,ConfettiOpen,ConfettiFall   # scenes (champion)
  LotteryOpen,LotterySpin,LotteryStop,LotteryWait,LotteryRoll,LotteryRolled,LotteryBlink,LotteryLeave,LotteryArrow,LotteryArrowRun,LotteryButtonsOpen,LotteryButtons,PrizeOpen,PrizeLit   # scenes (lottery)
  TileAnimUpdate,TileAnimTick,TileAnimNextDma,TileAnimClear,TileAnimSend   # tile_animation
  StageIntroPlace,StageIntroPalette,StageIntroSlide,StageIntroDraw   # stage_intro
  HurryUpCheck,HurryUpTick,ExtraObjectsList,ExtraObjectsRun,LastingThrowKeepFuse,NextStageAdvance,EnemyStunBegin,EnemyStunBeginUnlink,EnemyStunStrikePartner   # hurry_up, extra_objects, lasting_throw, next_stage, enemy_stun
  SwitchPanelsCheck,SwitchPanelsCheckLit,SwitchPanelsFinish,SwitchPanelsStrikeAll   # switch_panels
  CameraFollow,CameraFollowX,CameraFollowY,CameraDrift,CameraApplyStep   # scroll
  BackdropScroll,EndingOpen,EndingPictureHold,EndingPictureShimmer,EndingWheelOpen,EndingEmblemOpen,EndingEmblem,EndingWheelSpin,EndingWheelFade,EndingCreditsOpen,EndingCreditsWait,EndingCreditsType,EndingCreditsZoom,EndingCreditsFade,EndingCastOpen,EndingCast,EndingCastLaunch,EndingCastFly,EndingPhotoOpen,EndingPhotoHold,EndingPhotoFade,EndingEpilogueOpen,EndingEpilogue,EndingMarkOpen,EndingMark   # scenes (the ending)
  PreviewChange,PreviewBlur,PreviewPalette,PreviewScroll,PreviewSharpen   # scenes (stage preview; not PreviewUpload: it waits for a frame)
)
fail=0
for run in "${RUNS[@]}"; do
  for h in "${HOOKS[@]%% *}"; do
    out=$($HYB "$ROM" "$run" --fuzz "$h" --seeds "$SEEDS" --calls "$CALLS" 2>&1 | grep -E "^hook|^FUZZ|no hook")
    echo "$run: $out"
    echo "$out" | grep -q "^FUZZ" || fail=1
  done
  for h in "${LIGHT[@]%% *}"; do
    out=$($HYB "$ROM" "$run" --fuzz "$h" --fuzz-light --seeds "$SEEDS" --calls "$CALLS" 2>&1 | grep -E "^hook|^FUZZ|no hook")
    echo "$run (light): $out"
    echo "$out" | grep -q "^FUZZ" || fail=1
  done
  # the eased stage (CurrentStage == 1) is not in the replays: force it
  out=$($HYB "$ROM" "$run" --fuzz PlayerMotionUpdate,PlayerApplyInput --seeds "$SEEDS" --calls "$CALLS" --set 1A=1 2>&1 | grep -E "^hook|^FUZZ")
  echo "$run (stage 1): $out"
  echo "$out" | grep -q "^FUZZ" || fail=1
done
exit $fail

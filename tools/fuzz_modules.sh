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
# The bomb and magnet ones read pointers the game sets up (the bomb in [$7C], the slot in [$97]), so
# they run with --fuzz-light: the game state stays as the replay has it, only registers and flags
# are random. Names as in the hook table (port/game.c); module in the comment.
LIGHT=(
  BlastExtendUp,BlastExtendDown,BlastExtendLeft,BlastExtendRight   # bombs
  BombsUpdate,BombCellLit,BlastHitLights                           # bombs
  MagnetUpdate                                                     # magnet
  MenuCursorStep,PasswordCursorStep,CursorStepUnique,DrawPasswordCursor   # scenes (cursor words come through pointers)
)
HOOKS=(
  BombButton,PlayerHitCheck,PlayerDie                              # player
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
  Enemy8C,ChaseTick,ChaseKeep,ChaseLook,ChaseClaim,ChaseStart,ChaseTrackWords,ChaseRelease,ChaseGiveUp,EnemyFaceDir   # enemies ($8C)
  SunIntro,SunWalk,SunTurnPause,SunStrike,SunHurt,SunDying,SunFading   # bosses (the sun)
  SunSparkAppear,SunSparkBurn                                      # bosses (its sparks)
  SunGlowAppear,SunGlowFollow,SunGlowFade,SunFlareAppear           # bosses (the sun's parts)
  SunFlareCharge,SunFlareBurst,SunFlareHold,SunArmSway             # bosses (the sun's parts)
  SunArmRight0,SunArmRight1,SunArmRight2,SunArmLeft0,SunArmLeft1,SunArmLeft2   # bosses (its arms)
  SunHandRight,SunHandLeft,SunHandStrike                           # bosses (its hands)
  BossObjInsert,BossSpawnChild,BossDefeated,BossNoDieWhileP1Dies    # bosses (every boss)
  BossHurtTick2,BossHurtTick,BossFlameSense,BossBombObjHit          # bosses (every boss)
  BossMoveXFacing,CCE3A1,CCE36E,BossContactP1                       # bosses (every boss)
  ThrownScatter,ThrownDebris                                       # thrown
  MapTileAtXY,TileGfxIndexAtXY,CellCentreXY                        # stage
  FindTileInMap,FindItemInMap                                      # stage
  TileLayersInit,BuildCellMaps,DecodeCellRuns,UnpackRuns                 # stage (setup decoders; not DecodeRunsAt7C: a row count of 0 runs 65536 rows)
  FindGoldPanels,CheckGoldPanels,FindExitGate                      # stage (the exit)
  SoundQueuePush,SoundCmd,SoundCmdRaw,SoundCmdVol,SoundCmdFade     # sound
  Sound11,Sound12,Sound1B,Sound1C,Sound1D,Sound0C,Sound2F,Sound13,Sound30
  CheckPassword,PasswordDigitStep,PasswordRedrawMove,DrawPasswordDigits,DrawDigitRow   # scenes
  ListCursorStepHorizontal,ListCursorStepVertical,OptionRowStep,OptionRowStepFloor,OptionRowStepFloorB,RecordCountStep   # scenes
  CellMapsA,CellMapsB                                # stage (cell bit maps)
  IntroBannerHold,IntroBannerOpen,IntroBannerZoom,IntroEmblemOpen,IntroEmblemRun,IntroEmblemSecond,IntroFade,IntroOpen,IntroReturnA,IntroReturnB,IntroReturnC,IntroSecondFade,IntroSecondOpen,IntroSecondRun,IntroSecondSprite1,IntroSecondSprite2,IntroSecondSprite3,IntroSecondSprite4,IntroSecondSprite5,IntroSkip,IntroSkipHold,IntroSprite1,IntroSprite2,IntroSprite3,IntroSprite4,IntroSprite5,IntroSpriteDrift,IntroSpriteShow,IntroSpriteWait,IntroWait   # scenes
  TitleOpen,TitleOpenWaited,TitleRestart,TitleReopen,TitleSettle,TitleHold,TitleHoldWaited,TitleReady,TitleBackSprite1,TitleBackSprite2,TitleBackRun,TitleLogo1,TitleLogo2,TitleLogo3,TitleLogo4,TitleLogo5,TitleLogoRun,TitleMenu,TitleDemo,TitleLeave,TitleSecretCode,TitleCursorOpen,TitleCursor,TitleCursorMove,TitleCursorMoving   # scenes
  StageSelectOpen,StageSelectChoose,StageSelectConfirm,StageSelectFlash,StageSelectLeave,StageSelectArrowsAppear,StageSelectArrows,StageSelectDrawFrame,ArrowAStart,ArrowAShown,ArrowBStart,ArrowBShown,AnimDrawFrame   # scenes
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

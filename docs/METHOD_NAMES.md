# Method names by class family

A name applies to the root class and everything derived from it. The names are this project's own: **confirmed** = well established, **likely** = probably right.

## TCondition

| Slot | Name | Confidence |
|---|---|---|
| 4 | Refresh | confirmed |
| 5 | Evaluate | confirmed |

## TActionIA

| Slot | Name | Confidence |
|---|---|---|
| 4 | Update | confirmed |
| 8 | Restart | likely |
| 9 | GetUnits | confirmed |
| 10 | Tick | confirmed |
| 11 | Start | confirmed |
| 14 | OnSubTreeEnded | likely |

## TTreeGenerator

| Slot | Name | Confidence |
|---|---|---|
| 4 | Generate | confirmed |
| 9 | BuildMoveSubTree | confirmed |
| 10 | BuildActSubTree | confirmed |

## TMacroAction_Common

| Slot | Name | Confidence |
|---|---|---|
| 4 | Initialize | confirmed |
| 6 | Cancel | confirmed |
| 7 | GetLocation | likely |
| 8 | GetProductionRequest | likely |
| 9 | Cleanup | likely |
| 11 | Prepare | confirmed |
| 12 | BeginProduction | confirmed |
| 13 | UpdateProduction | likely |
| 14 | Launch | confirmed |
| 15 | UpdateRunning | confirmed |
| 16 | OnFinished | confirmed |
| 20 | Reset | likely |
| 21 | Abort | likely |

## TMacroActionSettingHolder

| Slot | Name | Confidence |
|---|---|---|
| 9 | CreateHandler | confirmed |

## TMacroActionDescriptor

| Slot | Name | Confidence |
|---|---|---|
| 9 | CreateMission | confirmed |

## TSequenceConditionDescriptor

| Slot | Name | Confidence |
|---|---|---|
| 9 | Evaluate | confirmed |
| 10 | CreateInstance | confirmed |

## TSequenceConditionInstance

| Slot | Name | Confidence |
|---|---|---|
| 4 | Evaluate | confirmed |

## TOrderEvaluator

| Slot | Name | Confidence |
|---|---|---|
| 9 | EvaluateOrder | likely |
| 10 | IsUnitCapable | likely |
| 12 | FilterUnits | likely |

## TIAStratEngine

| Slot | Name | Confidence |
|---|---|---|
| 5 | CreateManagers | confirmed |
| 6 | ProcessWorldEvents | likely |
| 7 | CreateBrain | confirmed |
| 8 | CreateUnitStateMachineList | confirmed |

## TStrategeIA_Common

| Slot | Name | Confidence |
|---|---|---|
| 3 | Start | likely |
| 4 | HandleRequests | confirmed |
| 5 | OnUnitsRemoved | likely |
| 6 | RunGenerators | confirmed |
| 7 | CountSpecial | confirmed |
| 8 | UpdateMissions | confirmed |
| 9 | AddMission | confirmed |
| 10 | AttachProduction | likely |

## TIAStratManager

| Slot | Name | Confidence |
|---|---|---|
| 5 | Update | likely |
| 6 | PostUpdate | likely |
| 7 | LateUpdate | likely |

## TProductionChooser

| Slot | Name | Confidence |
|---|---|---|
| 4 | GetAvailableCount | likely |
| 5 | Commit | likely |
| 6 | RefreshCatalog | likely |
| 7 | Choose | likely |

## TProductionHandler

| Slot | Name | Confidence |
|---|---|---|
| 5 | CreateChooser | confirmed |
| 6 | GetRemainingCount | likely |

## TLocationFinderRequest

| Slot | Name | Confidence |
|---|---|---|
| 3 | IsPositionValid | likely |
| 4 | IsCellValid | likely |

## TCostComputerWithForestCover

| Slot | Name | Confidence |
|---|---|---|
| 1 | CellCost | confirmed |

## TCostComputerWithNearForestCover

| Slot | Name | Confidence |
|---|---|---|
| 1 | CellCost | confirmed |

## TCostComputerWithGroundModification

| Slot | Name | Confidence |
|---|---|---|
| 1 | CellCost | confirmed |

## TUnitStateMachineList

| Slot | Name | Confidence |
|---|---|---|
| 4 | CreateStateMachine | likely |

## TTransportsToReleaseSelector

| Slot | Name | Confidence |
|---|---|---|
| 4 | Select | likely |

#include "FlightPilot.h"
#include "PilotAccount.h"

const TCHAR* AFlightHUD::StationReply(const AFlightPilot& P) const
{
    const auto& Fight = P.Combat.View;
    const auto& Drive = P.Drive;
    const auto& Assault = Fight.assault;
    using DorbitFlight::StationResult;
    const TCHAR* Message = TEXT("Request declined");
    switch (StationResult(Fight.result))
    {
    case StationResult::Ok: Message = TEXT("Confirmed"); break;
    case StationResult::ShipOwned: Message = TEXT("You already own this ship"); break;
    case StationResult::ShipMissing: Message = TEXT("Buy this hull before switching"); break;
    case StationResult::ShipActive: Message = TEXT("Already flying this ship"); break;
    case StationResult::Duplicate: Message = TEXT("Already processed"); break;
    case StationResult::Busy: Message = TEXT("Please try again"); break;
    case StationResult::OutOfRange: Message = TEXT("Approach within 50 m of the gate"); break;
    case StationResult::Stabilizing: Message = TEXT("Wait two seconds between jumps"); break;
    case StationResult::RelayOffline: Message = TEXT("Commission the local facility in the campaign"); break;
    case StationResult::RelayJammed: Message = !Drive.Ship.map && Assault.jam ?
        TEXT("Relay jammed. Repair the three emitters") : TEXT("Relay jammed. Hold within 42 m of the local beacon"); break;
    case StationResult::RelayRange: Message = TEXT("Approach within 65 m of the facility or local beacon"); break;
    case StationResult::OutOfService: Message = TEXT("Move closer, stop and wait 5 s after a hit"); break;
    case StationResult::NoStoredLaser: Message = TEXT("No laser in storage"); break;
    case StationResult::SlotsFull: Message = TEXT("No open laser slot"); break;
    case StationResult::InsufficientCredits: Message = TEXT("Insufficient credits"); break;
    case StationResult::CatchingUp: Message = TEXT("Foundry catching up, try again shortly"); break;
    case StationResult::SkillMax: Message = TEXT("Skill complete"); break;
    case StationResult::SkillLocked: Message = TEXT("Complete the preceding skill first"); break;
    case StationResult::ResearchCap: Message = TEXT("30 levels spent. Reset to specialize differently."); break;
    case StationResult::NeedPoint: Message = TEXT("Complete a hunt to earn research points"); break;
    case StationResult::CopyChanged: Message = TEXT("Item or level changed. Review the copy."); break;
    case StationResult::PathLocked: Message = TEXT("This copy already has a specialization"); break;
    case StationResult::GradeMax: Message = TEXT("Maximum equipment level reached"); break;
    case StationResult::NeedSurveys: Message = TEXT("Survey three hidden sites to unlock +6 and above"); break;
    case StationResult::NeedStock: Message = TEXT("Insufficient Foundry materials"); break;
    case StationResult::NoSkills: Message = TEXT("Nothing researched yet"); break;
    case StationResult::InTransit: Message = TEXT("Wait for the shipment to arrive"); break;
    case StationResult::NoShipment: Message = TEXT("No active shipment"); break;
    case StationResult::NoTransport: Message = TEXT("Transport must be enabled and powered"); break;
    case StationResult::NoManifest: Message = TEXT("Select resources to send"); break;
    case StationResult::NoSpace: Message = TEXT("Not enough free cargo space"); break;
    case StationResult::QueueFull: Message = TEXT("Collector robot queue full"); break;
    case StationResult::NeedCargo: Message = TEXT("Not enough of this resource in cargo"); break;
    case StationResult::IncompatibleBoost: Message = TEXT("Select a compatible resource"); break;
    case StationResult::ConfirmBoost: Message = TEXT("Hold Shift with the group key to discard the current reserve"); break;
    case StationResult::ReserveFull: Message = TEXT("Boost reserve limit reached"); break;
    case StationResult::NoRecipe: Message = TEXT("This resource cannot be refined aboard ship"); break;
    case StationResult::NeedIngredients: Message = TEXT("Not enough ingredients in cargo"); break;
    case StationResult::RewardLaser: Message = TEXT("Tern V is a gate reward"); break;
    case StationResult::UnavailableGenerator: Message = TEXT("Unavailable in the shop"); break;
    case StationResult::SlotOccupied: Message = TEXT("Store the installed item first"); break;
    case StationResult::NoGenerator: Message = TEXT("None of this model in storage"); break;
    case StationResult::EmptySlot: Message = TEXT("That slot is empty"); break;
    case StationResult::MissingExtra: Message = TEXT("Equipment unavailable. Check your fitting."); break;
    case StationResult::ExtraFitted: Message = TEXT("Already fitted"); break;
    case StationResult::RobotStarted: Message = TEXT("Manual repair requested"); break;
    case StationResult::RobotStopped: Message = TEXT("Manual repair stopped"); break;
    case StationResult::Repaired: Message = TEXT("Hull is already repaired"); break;
    case StationResult::CombatLock: Message = TEXT("Wait five seconds outside combat"); break;
    case StationResult::HoldFull: Message = TEXT("Sell excess cargo before reducing hold capacity"); break;
    case StationResult::FixedModule: Message = TEXT("Fixed module"); break;
    case StationResult::Building: Message = TEXT("Upgrade in progress"); break;
    case StationResult::MaxLevel: Message = TEXT("Maximum module level"); break;
    case StationResult::NeedBasic: Message = TEXT("Upgrade Basic first"); break;
    case StationResult::NeedOre: Message = TEXT("Insufficient raw ore"); break;
    case StationResult::NoJob: Message = TEXT("No active upgrade"); break;
    case StationResult::Unbuilt: Message = TEXT("Build this module first"); break;
    case StationResult::RackFitted: Message = TEXT("Already fitted"); break;
    case StationResult::MissingRack: Message = TEXT("No launcher of this model in storage"); break;
    case StationResult::HuntActive: Message = TEXT("Hunt already active"); break;
    case StationResult::NoHunt: Message = TEXT("No active hunt for that target"); break;
    case StationResult::HuntsFull: Message = TEXT("Complete or abandon one of your three hunts first"); break;
    case StationResult::HuntChanged: Message = TEXT("Hunt changed. Check the board for the current run."); break;
    case StationResult::Docked: Message = TEXT("Launch before requesting repairs"); break;
    case StationResult::Empty: Message = TEXT("Cargo hold empty"); break;
    case StationResult::StoryChanged: Message = TEXT("Campaign objective changed. Check L for orders."); break;
    case StationResult::JobChanged: Message = TEXT("Check Roll Call for the current job status."); break;
    case StationResult::RewardFull: Message = TEXT("Make room for both credits and research points before deciding."); break;
    case StationResult::SignalActive: Message = TEXT("Operation already active"); break;
    case StationResult::SignalDone: Message = TEXT("Operation complete. Assemble the gate to repeat it."); break;
    case StationResult::GateBusy: Message = Assault.phase != DorbitFlight::Assault::Phase::Idle ?
        TEXT("Wait for the Outpost assault to end") : TEXT("Another gate run is still active"); break;
    case StationResult::NeedParts: Message = TEXT("Collect more gate parts"); break;
    case StationResult::GateClosed: Message = TEXT("This gate is closed"); break;
    case StationResult::NoLives: Message = TEXT("No lives left in this run"); break;
    case StationResult::Sealed: Message = TEXT("Clear the wave to unlock the exit"); break;
    case StationResult::WalletFull: Message = TEXT("Credit limit reached"); break;
    case StationResult::AmmoFull: Message = TEXT("Ammunition limit reached"); break;
    case StationResult::Dead: Message = TEXT("Wait for rescue"); break;
    default: break;
    }
    return P.Action ? TEXT("Sending request") : Message;
}

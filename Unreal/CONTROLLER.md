# Xbox-style controls

Press a button or move a stick to switch to the controller. A key, click or
deliberate mouse movement restores the cursor. **D-pad** or **LS** moves the
highlight, **A** selects and **B** goes back. Choose **Fly offline**, then
**Launch** in Preflight.

For **Private multiplayer**, use an [operator-issued pilot](README.md#operator-issued-pilots).
Select IPv4 or TCP port with up or down. Left and right change the digit
shown below the form. Press **X** to enter it, **RB** for a dot in the
address, and **Y** to erase the last character. The first digit replaces
the field unless you started by erasing. Press **A** to advance, then
choose **Connect**. A rejected address or port returns focus to that field.

## Flight

| Button | Normal | Hold LB first |
| --- | --- | --- |
| LS | Thrust, reverse and strafe | |
| RS | Steer | |
| A / B | Climb / descend | Gate / relay |
| X / Y | Rocket / load or fire launcher | Repair / autopilot |
| RB | Lock nearest the nose, repeat to cycle | Select at reticle |
| LT / RT | Hold to boost / toggle automatic fire | Slots 9 / 10 |
| D-pad up, right, down, left | Slots 1–4 | Slots 5–8 |
| L3 / R3 | Toggle cruise / evade along strafe | |
| View | Sector chart | Discoveries |
| Start | Flight menu | |

Cruise is unavailable inside gate arenas. Click L3 again, stop thrusting or engage automatic fire to cancel cruise.
Repeated RB presses within three seconds walk outward through visible
contacts. Locking a different contact replaces the plotted destination
and stops autopilot. Press **LB+Y** to approach within about 20 m.
Repeating a lock or firing keeps the current destination.
Both jump buttons use Unreal's existing proximity check. A gate
takes priority over a relay. The introductory quickslot bar only accepts
the slots it has unlocked. Editing it reveals the full set.

In the chart, **LB / RB** change views, **RS** rotates the local map,
**LT / RT** zoom and **R3** resets the view. Choose a destination with
the D-pad, press A to plot, then use LB+Y in flight to approach.

## Flight menu

Open with **Start**. Release the controls and centre the sticks before
returning to flight. The online simulation continues while the menu is open.

| Button in the menu | Action |
| --- | --- |
| X | Controller settings |
| View | Main menu, when available |
| Y | Station services |
| LB | Request docking or launch |
| L3 / R3 | Follow the campaign or tracked job |
| LT | Toggle the offline wingman or open private trade |
| RB / RT | Edit quickslots or HUD layout |

In **Controller settings** use left and right for steering sensitivity
(25–300%) and the radial dead zone (5–40%). A toggles inverted vertical
steering. Select a binding with A, then press a button alone or with the
modifier held. Occupied buttons swap. Moving the modifier moves conflicting
chords too. Start or Esc cancels capture. Reset controller defaults is the
last row. Keyboard users can enter this page with **F6**, then **Tab**.
The game stores these choices in `Flight.pad.ini` beside `Flight.ini`.
Keyboard bindings stay separate. Scripted checks skip device settings.

In **Quickslots**, up and down select a slot, left and right assign an
action, and X clears it. Select the last row to rotate the bar. In **HUD
layout**, select a panel with D-pad up or down, move it with LS and
resize it with RS up or down. The reticle stays centred. X toggles
snapping and A toggles visibility. LB / RB change pages. Y restores the current
page's defaults on Quickslots, HUD layout or Graphics. B saves and closes.

In **Services**, LB / RB change pages. Use **LT / RT** to choose the
number shown beside an order and **A** to submit it. For example, on
Services choose 7 for Shipyard, 8 for Hunts, 9 for Gates or 0 for
Engineering. The footer shows the selected number. Hold L3 for Shift
orders. X and Y perform Home and End. On Extras, X cycles stored Watchdog
settings on the repairs page or the selected controller on the utilities page. On Lasers and Generators, select a
model and slot with the D-pad, then press X to store the fitted item or
fit the selected model in an empty slot. For a purchase, move RS left
or right to change quantity by one, down or up by ten. R3 resets to one.
Y selects the affordable maximum up to 999, or one when funds are short.
Check the quoted total and select order 1 with LT / RT, then press A.
In Armory, RS left, right, up
and down cycle Pulse, cycle Kite, change Rook and unload respectively.
In Journal and Roll Call, RS left and right change radio volume.
View submits a dock or launch request.

While docked on the connected **Preflight** screen, choose **Player trade**
or press **LT**. The same row shows incoming invitations. Press **B** to
return to Preflight without launching.

In **Trade**, A invites, accepts or sends your offer. Review both saved
offers before pressing **Y** to confirm. D-pad left and right adjust
amounts, LB and RB increase credit steps, LT clears, RT selects all
credits and X reverts. B requests cancellation.

## Evidence and limits

The reference is [Dorbit b2c22a9b](https://github.com/Timerk/Dorbit/blob/b2c22a9b/docs/PLAYING.md#playing-with-a-controller).
The Unreal client shapes both sticks and chooses legal v33 thrust commands
at 60 Hz using predicted velocity. Guest and network flight share this
step. Straight and diagonal speeds approximate the requested movement.
Cruise keeps thrust engaged, so partial deflection can reach full cruise
speed. The authority still validates and simulates each command.
In a standalone C++17 check of the starter ship without boosts, sample
headings every 3 degrees and speeds at 5% intervals through 100%. For each
case, begin at rest and compare the requested velocity with the mean of
ticks 121–180. The largest vector error across those 2,400 cases was 8.12%
of the ship's normal speed. Network correction and equipment bonuses can
change the result.

The [bounded editor check](README.md#first-setup) includes
`Dorbit.Flight.Gamepad`. It exercises button layers, release handling,
stick response, trigger thresholds, rebinding, isolated persistence,
partial thrust, evade direction and editing a private address. It also
simulates focus loss and reconnection with buttons held. The menu check
enters an invalid port with **X** and checks that login stays blocked.
Check drift, steering feel, trigger travel, focus loss, disconnect recovery
and controller-only progression on a physical pad.

After focus loss or disconnection, release the buttons and triggers and
centre the sticks. When switching to a replacement pad, press and release
a button once to wake it. The next press should work normally.
Some contextual hints still show keyboard shortcuts, especially the
numbered station orders and story
text. The controller uses Xbox labels and the standard buttons, without
optional paddles or Share.

The Unreal interface differs from the reference in a few places. Services
use numbered orders and the quickslot editor cycles through assignments.
The controller editor lists the default flight actions. Keyboard-only
shortcuts include the tour stops, orbit camera, global HUD toggle,
radar range, off-screen contact browsing and following a lock with Shift+P.
Use the chart to select a route. Controller settings reset independently
of keyboard settings. Controller loss opens the regular flight settings
overlay, which blocks local input while the simulation continues.

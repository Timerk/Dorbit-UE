# Offline guest recovery

The packaged Windows game keeps the guest under
%LOCALAPPDATA%/DorbitUE/Offline/guest.profile. In the editor the path is
Unreal/Saved/DorbitUE/Offline/guest.profile. Keep this folder private. Back
it up with the game closed before upgrading. Keep the matching game build
with your backup.

## When progress is not saved

* **Read-only guest.** Another copy may own the guest, or this copy may lack
  write access. You can play from the saved balance in memory. This session
  never takes over. Its changes disappear when you quit. Close every copy,
  check folder access and launch once to resume saving.
* **Invalid guest.** The game could not validate the save as an offline
  profile. It leaves the original intact and starts a temporary pilot.
  Close the game and restore a trusted backup before continuing.
* **Save unavailable.** Check free space, account permissions and whether
  the folder is accessible. An unreadable profile stays untouched. A new
  temporary pilot cannot save.
* **Save failed in flight.** Flight stops. Quit, preserve the folder, fix
  access and reopen. Recent progress may be missing.

The first writer keeps ownership while paused and while playing online.
The operating system releases it when the process exits, including after
a crash. The empty guest.profile.lock file stays in place. Never delete
or move it to force access. Older builds do not honor this lock. Close
them before starting a newer version.

## Start over or restore

While flying a writable guest, press F7 and choose **Reset guest progress**.
Select **Start new guest** within five seconds to confirm. Escape cancels.
The game flushes progress, preserves the previous profile beside it as
guest.profile.before-reset.1 (then .2, .3 and so on) and returns the new
guest to Outpost 01 preflight. Existing backups stay intact. If all 100
names exist, the file has changed, or the filesystem cannot make a hard
link, the reset stops. Private server pilots and device settings are separate.

To restore, close every copy and make a private copy of the entire Offline
folder first. Move the current guest.profile to a separate safe location.
Copy the chosen known-good offline backup into Offline as guest.profile.
Launch its matching game build and check your ship, credits and equipment.
Starting without a guest.profile creates a new pilot. Never substitute a
server profile or an anonymous server import.

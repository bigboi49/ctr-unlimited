# Controls

The **Controls** screen decides which device each of the four
players uses, and lets you rebind every button and stick direction on it.
The game saves bindings, device assignments, deadzones, vibration and Auto
Accelerate in `controls.ini`. Changes take effect immediately.

## Opening the screen

Open **Options → System → Controls**. The title reads `CONTROLS P1` through
`CONTROLS P4`, so you always know whose controls you are looking at.
The same screen is available through **Options** in pause menus. Returning to
the pause menu keeps the game paused until you resume it.

![The Controls screen for player 1: L1 and R1 hints flank the CONTROLS P1 title, a DEVICE row
shows the assigned controller, one row per button lists its current binding, and Restore Defaults
sits at the bottom](images/controls-menu.jpg)

## Auto Accelerate

Opening Controls selects the slot of the player who pressed Confirm.
Check the player number in the title before making changes. Highlight
**AUTO ACCELERATE** under **VIBRATION** and press `Cross` to switch it on or
off. Each player slot starts with the option off. The choice follows the slot
when you change controllers or profiles.

Automatic acceleration starts at the green light and pauses during a rescue.
For a boost, press the accelerator yourself just before the light turns green
or the mask sets your kart back on the track. You can also leave the button
alone and let automatic acceleration resume when you land.

On the Nitro Kart HUD, watch the curved gauge beside your kart during both
windows and while powersliding. The short outside line follows the fill.
Aim for orange or red, past the fixed divider, when you launch or land.
A quick burst confirms success. During a slide the burst also shows how
many boosts you have earned. The arc disappears as soon as the last
attempt is spent. The short bar below your kart shows remaining reserves
and pulses when you boost. You can hide it independently of the arc.

Brake or reverse to interrupt the assist, then release the control to accelerate
again. Manual throttle on the right stick also takes priority. The assist leaves
the Adventure hub and AI drivers alone.

## Choosing a device for each player

By default, every player is on **Automatic**: player 1 takes the first gamepad
plugged in, players 2 to 4 follow in order, and the keyboard is the last
fallback. You do not need to touch this for most setups — plug a controller in
and whoever was waiting for one gets it. Assignment is re-sorted whenever a
controller is plugged in or unplugged, including in the middle of a race.

To take control of the assignment yourself, open **DEVICE** with `Cross`. A **SELECT DEVICE** popup lists:

1. every device no other player is using
2. **Automatic** — resolve against whatever is free
3. **Disabled** — players 2 to 4 only

A controller already assigned to another player is not offered in your list.

Player 1 can never be disabled. If player 1's controller disappears mid-session,
the keyboard moves to player 1 and the player who had it drops back to
**Automatic**.

## Rebinding a control

Press `Cross` on any binding row to start listening. That row turns red and shows
`...`, and the control stops working while you decide.

1. Let go of everything on that device first. The game waits for it to go idle,
   so the press that opened the row is never taken as the new binding.
2. Press the key or button you want instead. The proposed binding appears in red.
3. Let go of it, then press `Cross` to confirm. The prompt shows the Cross icon
   for this step.

`Triangle` or `Start` gives up on it: the previous binding comes back and the screen
goes back to the section list. Doing nothing for a few seconds reverts the row as
well. While a row is listening, that device stops  driving the menu, so a press meant 
for one control cannot leak into another.

The screen only listens to the device you are editing: rebinding on the keyboard
ignores your gamepad, and the other way round. A confirmed change is saved
straight away.

Bindings belong to the device, not to the player: rebinding `L1` on a controller
changes it for whoever that controller is assigned to. **Restore Defaults** puts
every binding on that device back to the shipped layout — the keyboard's
`C`/`V`/`Z`/`X` face buttons, arrows, `Enter` and `Space`, or the standard gamepad
layout for a controller.

Two identical controllers share one layout, because the game identifies them the
same way. Restoring defaults on one of them restores both.

Nothing stops you putting the same key on two controls. If a press then does two
things at once, that is the cause — reassign one of them.

## Stick deadzone

An analog stick that rests off centre steers on its own, and
**DEADZONE** is the answer to that: `Left`/`Right` change it in steps of 5
percent.

The figure is how much of the stick's travel to ignore around centre, from 0 to 90. **0 is the console's own behaviour** and trims nothing, so leave it there
unless your stick actually drifts. 

Like the bindings, the figure belongs to the device rather than the player, so
it is shared by two identical controllers, and `Restore Defaults` puts it back to 0. The keyboard has no axes, so the row is not shown for it.

## Shared menus and editing another player's controls

Any connected local controller can navigate the main menu. During a race,
each local participant can pause, select an option and resume. The menu
uses one controller's input at a time. A new press takes priority over a
held direction. Character selection and driving stay independent.

Use `L1` and `R1` on either controller to switch slots in Controls. The
cursor returns to the top of the list. This also lets you select a
**Disabled** slot and give it a device again.

## `controls.ini`

Your bindings, deadzones, player assignment and vibration are kept in `controls.ini`, next to
`config.ini`, and rewritten after every change. Values are readable names rather
than numbers, so the file can be edited by hand:

```ini
[Assignment]
player1 = auto
player2 = auto

[AutoAccelerate]
player1 = false
player2 = true
player3 = false
player4 = false

[device keyboard]
name = Keyboard
cross = C
l2 = Left Ctrl

[device 03000000c0400000e11000011010000]
name = Xbox 360 Controller
cross = A
l2 = Left Trigger
deadzone = 15
```

Keyboard values are key names such as `C`, `Space` or `Left Shift`. Controller
values are button and axis names as your driver reports them, and `none` clears a
control. A key or value the loader does not recognize is skipped, leaving that
one control at its default rather than breaking the rest of the file.

`auto` lets a player resolve itself, `disabled` takes a player out, and any other
value pins that player to the named device for as long as it stays plugged in.
Controllers are matched by their hardware ID, so a pad keeps its layout across
replugs and USB ports.

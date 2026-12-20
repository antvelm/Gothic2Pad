# Gothic2Pad

Play Gothic II Classic on Windows with an Xbox or other XInput controller.
The default layout is for the 1.30 (fix) executable with Gothic I combat,
WASD strafing and mouse input enabled.

## Install

1. Close the game. If there is already a `dinput.dll` next to `Gothic2.exe`,
   check which other mod uses it before installing. This build cannot chain
   multiple DirectInput wrappers.
2. Copy the **32-bit** `dinput.dll` and `Gothic2Pad.ini` from your build into
   the game's `System` directory beside `Gothic2.exe`.
3. Start the game normally and focus its window. Use the D-pad and A in
   menus. If the controller was off, the mod will pick it up after connection.

No separate launcher is needed. The mod leaves saves and game data alone.
Remove those two files to uninstall. You can also remove `Gothic2Pad.log`.

## Controls

| Xbox input | Action | Default key |
|---|---|---|
| Left stick | Move and strafe | Up, Down, A, D |
| Right stick | Turn and look | Relative mouse motion |
| D-pad up / down | Navigate menus | Up / Down |
| D-pad left | Draw or sheathe the equipped melee weapon | 1 |
| D-pad right | Draw or put away the equipped ranged weapon | 2 |
| LB + D-pad left / right | Navigate horizontally or adjust sliders | Left / Right |
| A | Confirm menu choice or lock target | Enter |
| B or Menu | Back or pause | Esc |
| RB or LT | Interact, take an item or hold an enemy in focus | Ctrl |
| RT | Forward attack with a weapon drawn | Ctrl + Up |
| LT + left stick | Directional attack or parry | Ctrl + arrows |
| X | Draw or sheathe the current weapon. Hold to keep Space down for the hotkey display | Space |
| Y | Jump, climb or dive | Alt |
| View | Inventory | Tab |
| LB | Walk | Shift |
| Left / right stick click | Sneak / first person | X / F |
| LB + D-pad up / down | Map / heal | M / H |
| LB + X / Y | Journal / status | N / B |

Tap left or right directly for weapons. To adjust a slider, hold LB
first, then press left or right. Either release order works.
The game controls what appears when you press Space.
With a melee weapon drawn, hold LT and push left or right to swing, or
down to parry. Quick heal needs the game's potion hotkeys enabled. The
game still displays its own keyboard prompts.

## Settings and troubleshooting

Edit `Gothic2Pad.ini` while the game is closed.

- Adjust `LookX` and `LookY` for camera speed. Set `InvertY=1` for inverted
  look. Increase the deadzones if a stick drifts.
- For Gothic II combat, try `RTExtra=0` to remove the forward key. Bindings
  use DirectInput scan codes. Use 0 to disable an individual binding.
- `Slot=-1` picks the first available XInput device. Use 0 through 3 to
  select a specific controller. Disable duplicate keyboard mappings from
  Steam Input or another mapper if one press triggers two actions.
- `CenterWindow=1` centers a framed game window once. Set it to 0 to
  leave placement to the game. Screen mode and resolution are separate
  game or renderer settings.
- Check `Gothic2Pad.log` beside the game for device, window and connection
  status. It contains no button history. No log can mean the game cannot
  write there or uses a different input API.

## How input works

The local DLL implements the DirectInput 7 ANSI entry point used by
Gothic II. It forwards calls to Windows and merges controller input
into the game's keyboard and mouse reads. It never sends system-wide
keystrokes. The mod samples an active controller on demand. Only the
scan for a disconnected controller has a 750 ms retry interval.

Movement uses digital keys. Camera motion uses a radial deadzone and
elapsed time with fractional mouse counts retained between reads.
Game frame time, display latency and controller transport still affect
response. No end-to-end latency benchmark is claimed.

## Build and test

Use Visual Studio 2022 with Desktop development with C++, CMake and
a Windows SDK. Run from the repository root.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
ctest --test-dir build -C Release -V
cmake --install build --config Release --prefix dist
```

The `dist` directory contains the mod files and this guide. Tests cover
the default INI, simulated stick and button states, buffered key edges,
camera travel at several frame rates and live DirectInput device creation.
To check the physical connection, look for an available XInput slot in
the verbose test output.

This is an unofficial mod. No game files or renderer libraries are included.

# Keyboard shortcuts

Default keys from the Windows install's `F18KEYS.INI` (`[Default]`). The
flight manual uses the same function names, such as `LANDING_GEAR` and
`THROTTLE_MIL`. Rebind them on the in-game custom mapping screen.

`Num` means the numeric keypad. Arrow keys are the main keyboard arrows.

Where the file lists two names on one line, both are shown.

## Flight

| Key | Action |
| --- | --- |
| `-` | Throttle down (`THROTTLE_DWN`) |
| `Shift+-` | Throttle to idle (`THROTTLE_IDLE`) |
| `=` | Throttle up (`THROTTLE_UP`) |
| `Shift+=` | Military power (`THROTTLE_MIL`) |
| `/` | Afterburner on/off (`THROTTLE_AB`) |
| `Shift+L` | Left engine on/off (`MASTER_LFT_ENGINE`) |
| `Shift+R` | Right engine on/off (`MASTER_RGT_ENGINE`) |
| `,` | Left rudder (`RUDDER_LFT`) |
| `.` | Right rudder (`RUDDER_RGT`) |
| `B` | Wheel brakes on/off (`WHEEL_BRAKES`) |
| `F` | Cycle flaps auto / half / full (`FLAPS`) |
| `G` | Landing gear (`LANDING_GEAR`) |
| `T` | Tailhook (`TAILHOOK`) |
| `S` | Speed brake (`SPEED_BRAKE`) |
| `D` | Dump fuel (`DUMP_FUEL`) |
| `Q` | Refueling probe (`REFUELING_PROBE`) |
| `K` | Anti-collision lights (`LIGHTS_ANTICOLLISION`) |
| `Shift+K` | Formation lights (`LIGHTS_FORMATION`) |
| `Y` | G-limiter override (`G_LIMIT_OVERRIDE`) |
| `A` | Autopilot (`AUTOPILOT`) |

## Avionics and radar

| Key | Action |
| --- | --- |
| `M` | Cycle master mode NAV / A/A / A/G (`MASTER_MODE_CYCLE`) |
| `L` | ILS on/off (`ILS_TOGGLE`) |
| `W` | Next waypoint (`WAYPOINT_NEXT`) |
| `Shift+W` | Previous waypoint (`WAYPOINT_PREVIOUS`) |
| `[` | Cycle steering mode (`STEERING_CYCLE`) |
| `H` | HUD color (`HUD_COLOR`) |
| `N` | NAVFLIR off / white hot / black hot (`NAVFLIR_MODE`) |
| `C` | Reset master caution (`MASTER_CAUTION`) |
| `I` | IFF interrogate (`IFF_INTERROGATE`) |
| `R` | Radar silent (`RADAR_SILENT`) |
| `E` | EMCON (`EMCON`) |
| `Shift+8` | Radar antenna up (`RADAR_ANT_UP`) |
| `Shift+9` | Radar antenna to the horizon (`RADAR_ANT_CENTER`) |
| `Shift+0` | Radar antenna down (`RADAR_ANT_DWN`) |
| `Z` | Radar range in (`RANGE_DECREASE`) |
| `X` | Radar range out (`RANGE_INCREASE`) |
| `7` | Wide acquisition (`ACQ_WIDE`) |
| `8` | Boresight acquisition (`ACQ_BST`) |
| `9` | Vertical acquisition (`ACQ_VERTICAL`) |
| `0` | Auto acquisition (`ACQ_AUTO`) |

## Target designation (TDC)

| Key | Action |
| --- | --- |
| `Enter` | Designate (`TARGET_DESIGNATE`) |
| `Backspace` | Undesignate (`TARGET_UNDESIGNATE`) |
| `]` | Cycle which display owns the TDC (`TDC_CYCLE`) |
| `Shift+arrows` | Slew the TDC (`TDC_UP` / `DOWN` / `LEFT` / `RIGHT`) |
| `\` or `Num /` | Slew the TDC with the joystick (`TDC_JOYSTICK`) |
| `;` | First mission target (`FIRST_MISSION_TGT`) |
| `'` | Next mission target (`NEXT_MISSION_TGT`) |
| `Shift+'` | Previous mission target (`PREV_MISSION_TGT`) |

## Weapons and defense

| Key | Action |
| --- | --- |
| `Shift+1` | Master arm (`MASTER_ARM`) |
| `1` | Cycle weapon (`CYCLE_WEAPON`) |
| `2` | Select gun (`GUN_SELECT`) |
| `Shift+2` | Gun rate (`GUN_RATE`) |
| Joystick 1 | Fire gun (`GUN_TRIGGER`) |
| `3` | AIM-9 (`AIM9_SELECT`) |
| `4` | AIM-7 (`AIM7_SELECT`) |
| `5` | AIM-120 (`AIM120_SELECT`) |
| `6` | Next station of the selected type (`WEAPON_STEP`) |
| `U` | Cage / uncage seeker (`CAGE_UNCAGE`) |
| `` ` `` | Cycle the A/G program (`AGARM_PROGRAM`) |
| `O` | HARM override (`HARM_OVERRIDE`) |
| `Caps Lock` | Laser designator (`LASER_TOGGLE`) |
| `Space` | Release weapon (`WEAPON_PICKLE`). Joystick button 2 is the same function. |
| `Shift+A` | Jettison all stores except wingtip AIM-9s (`JETTISON_ALL`) |
| `Shift+S` | Jettison selected stations (`JETTISON_SELECTED`) |
| `Insert` | Flare (`FLARE`) |
| `Delete` | Chaff (`CHAFF`) |
| `Home` | Run the countermeasures program (`CMDS_PROGRAM_INITIATE`) |
| `End` | ALE-50 decoy transmit (`DECOY_XMIT`) |
| `Shift+End` | Deploy / retract the ALE-50 (`DECOY_DEPLOY`) |
| `J` | Jammer (`JAMMER`) |

## Radios and flight orders

`Tab` opens the menu for your wingman, element, division, and flight
(`RADIO1_AI_TRANSMIT`). `Shift+Tab` opens AWACS, JSTARS, FAC, tanker, and
ground control (`RADIO2_AI_TRANSMIT`). `Ctrl+M` steps back through messages
(`MSG_HISTORY_TOGGLE`). `Ctrl+1` and `Ctrl+2` transmit on radio 1 and 2.

| Key | Action |
| --- | --- |
| `Ctrl+E` | Flight, engage bandits (`FLT_ENGAGE`) |
| `Ctrl+G` | Flight, attack the primary ground target (`FLT_ATK_PRIMARY`) |
| `Ctrl+W` | Flight, attack air defenses (`FLT_ATK_AIR_DEF`) |
| `Ctrl+Y` | Flight, attack ground targets of opportunity (`FLT_ATK_ANY_GRND`) |
| `Ctrl+S` | Flight status (`FLT_STATUS`) |
| `Ctrl+I` | Flight weapons check (`FLT_WEAPON_CHK`) |
| `Ctrl+A` | Wingman, attack my target (`WM_ATK_MY_TARGET`) |
| `Ctrl+V` | Wingman, cover me (`WM_COVER`) |
| `Ctrl+H` | Wingman, help me (`WM_HELP`) |
| `Ctrl+D` | AWACS, bogey dope (`AWACS_BOGEY_DOPE`) |
| `Ctrl+P` | AWACS, picture (`AWACS_PICTURE`) |
| `Ctrl+B` | Call the ball (`CALL_BALL`). The same line also names `TOGGLE_IFLOLS`. |
| `Ctrl+C` | Call Clara (`CALL_CLARA`) |
| `Shift+B` | Toggle the IFLOLS ball (`TOGGLE_IFLOLS`) |

## Views

| Key | Action |
| --- | --- |
| `F1` | Cockpit (`VIEW_VR_COCKPIT`) |
| `Shift+F1` | Pilot view without the cockpit (`VIEW_PILOT_NO_CKPT`) |
| `Shift+F3` | Virtual-cockpit lift line (`VC_LIFT_LINE`) |
| `F5` | Zoom left MDI (`ZOOM_LEFT_MDI`) |
| `Shift+F5` | Zoom UFC (`ZOOM_UFC`) |
| `F6` | Zoom right MDI (`ZOOM_RIGHT_MDI`) |
| `Shift+F6` | Zoom MPCD (`ZOOM_MPCD`) |
| `Num *` | Popup MDI windows (`VIEW_POPUP_MDI`) |
| `Shift+F2` | Popup IFLOLS ball (`POPUP_IFLOLS`) |
| `F2` | Padlock the object nearest the view center (`PDLK_CENTER`) |
| `F3` | Padlock the threat your wingman called (`PDLK_THREAT`) |
| `F4` | Padlock the designated target (`PDLK_DESIGNATED`) |
| `Shift+F4` | Padlock the escorted package (`PDLK_PACKAGE`) |
| `Num 0` | Glance forward while padlocked (`VIEW_VR_LOOK_FWD`) |
| `F7` | External view toward the target (`VIEW_TACTL`) |
| `Shift+F7` | External view from the target toward you (`VIEW_REV_TACTL`) |
| `F8` | Fixed chase (`VIEW_FIXED_CHASE`) |
| `Shift+F8` | Chase camera that follows the subject (`VIEW_CHASE`) |
| `F9` | `VIEW_FIXED_CHASE` and `WATCH_PLAYER_WPN` (cycle your launched weapons) |
| `F10` | Cycle wingmen (`WATCH_WINGMAN`) |
| `Shift+F10` | Cycle friendlies (`WATCH_FRIENDLIES`) |
| `Ctrl+F10` | Cycle tankers (`WATCH_TANKERS`) |
| `F11` | Cycle stationary ground objects (`WATCH_GROUND_OBJS`) |
| `Shift+F11` | Cycle enemy aircraft (`WATCH_ENEMIES`) |
| `Ctrl+F11` | Cycle mobile ground targets (`WATCH_VEHICLES`) |
| `F12` | Free camera (`VIEW_UNLIMITED_CAM`) |
| `Shift+F12` | Flyby (`VIEW_FLYBY`) |
| `V` | Switch to the target just before impact (`DESTRUCTO_CAM`) |

Watch keys pick the subject of the external cameras. From another view they
drop you into the fixed chase camera.

Numpad look (air-combat views):

| Key | Look |
| --- | --- |
| `Num 8` | Ahead (`ACM_FWD`) |
| `Num 7` / `Num 9` | Ahead left / ahead right |
| `Num 4` / `Num 6` | Left / right |
| `Num 2` | Back (`ACM_BACK_MODIFIER`) |
| `Num 1` / `Num 3` | Back left / back right |
| `Num 5` | Straight up (`ACM_UP`) |
| `Num .` | Down; toggles the cockpit and HUD (`ACM_DWN_MODIFIER`) |

External camera: arrows rotate, `Ctrl+arrows` slide and climb, `Num +` zooms
in, `Num -` zooms out. `Alt+=` and `Alt+-` change the look-pan speed.

## Simulation

| Key | Action |
| --- | --- |
| `P` or `Alt+P` | Pause |
| `Page Up` / `Page Down` | Time compression up / down, to 8× (`INC_TIME` / `DEC_TIME`) |
| `Shift+Page Up` / `Shift+Page Down` | Sun angle |
| `Shift+E` | Eject |
| `Alt+F` | Refuel (`AUTO_REFUEL`) |
| `Alt+R` | Rearm (`REARM`) |
| `Alt+J` | Recenter the joystick |
| `Alt+S` | Screenshot (`SCREEN_CAPTURE`) |
| `Alt+A` | Aircraft labels, A/G master mode (`LABELS_AIRCRAFT`) |
| `Alt+G` | Ground-target labels, A/G master mode (`LABELS_GROUND_TARGET`) |
| `Alt+Backspace` | Weapons on other aircraft (`WEAPONS_ON_PLANES`) |
| `Alt+/` | Virtual cockpit detail (`VR_CPIT_DETAIL`) |

`Alt+F1` through `Alt+F12` toggle display features, in order: volumetric
explosions, volumetric clouds, terrain texturing, texture transition, terrain
distance, sparkling water, roads, shadows, object number, object detail,
canopy reflections, point lights.

## Joystick defaults

Hat switch rotates the camera. Buttons: 1 gun, 2 pickle, 3 master mode,
4 cycle weapon, 5 reverse tactical view, 6 padlock designated target,
7 flight engage, 8 attack primary, 9 wingman help, 10 AWACS bogey dope.

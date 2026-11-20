# Testing (beta)

The same steps before every release, then `tools\check_log.ps1` reads the log. Covers bugs fixed during development so they don't
come back unseen. Save first; one game run; no restart in between (after a crash: restart, then run the script with
`-Old`).

Names from the developer's game: **Vicky** = a UBE Lazy Follower, **Ciel** = an Erin Lazy Follower, **Lina** /
**Ciel_Erin** = RaceMenu presets for another race. Use your own followers and presets.

| # | Steps | Expect (on screen) |
|---|---|---|
| 1 | ShowRaceMenu NPC on **Vicky** (UBE LF). Wait 2 s. | normal UBE face (no white / silver) |
| 2 | Race -> **Nord**. Load **Lina_Nord_CBBE 3BA**. Drag **Weight** both ways. | Lina look; no neck gap |
| 3 | Change **Brow Type** and **Eye Color** a few times. | one brow, clean eyes (no doubles / split) |
| 4 | Press **RaceMenu Reset Look**. Press it again. | Vicky's Nord look back, makeup not moved (no red band) |
| 5 | Race -> **Nord UBE**, wait 2 s. Load **Ciel_Erin _CBBE 3BA**. Press **RaceMenu Leave**. | back to Nord UBE + her look, menu closes |
| 6 | ShowRaceMenu NPC on **Ciel** (Erin LF). Race -> Nord UBE, wait 2 s, Done. Reopen, race -> **Erin**. | Erin skin, eyes, parts right |
| 7 | **Reset Lazy Follower** on Ciel and on Vicky. | own looks back; Vicky's UBE face normal |
| 8 | **Your RaceMenu** (player). Load **Ciel_Erin _CBBE 3BA** on your race. | no crash; no Erin head on a non-Erin race |
| 9 | Still in your RaceMenu: **RaceMenu Reset Look**, then **RaceMenu Leave**. | your look back, menu closes |
| 10 | Logging page -> **Plugin status**. | "Everything on - no warnings" |
| 11 | Save, reload that save. Look at Ciel, Vicky, yourself. | same looks as before the save |
| 12 | (0.4.171) Save A. Change Vicky (race + preset), Done, save B. Load A, then load B. | A = her look in A, B = her look in B |

Then in PowerShell:

```powershell
& "<path to this folder>\tools\check_log.ps1"
```

"What happened" should show every step's count above 0 (menus, changes, preset loads, resets, Done). "Needs a look"
lists warnings / errors / known bad lines - send that list (and the log) when something is off.

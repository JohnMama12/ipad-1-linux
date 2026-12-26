# iPad 1 DFU Mode — Manual Entry Instructions

> **You** control DFU entry. **I** control the exploit and boot tooling.
> Never enter DFU until I tell you to. I will say: **"Please put iPad in DFU now."**

## What DFU looks like

- **Screen stays completely black** (no Apple logo, no iTunes/connect screen).
- The host sees a USB device with VID:PID `05ac:1227`.

## Manual DFU entry (Hold method)

1. Plug the iPad into the build box USB cable.
2. Press **Power + Home** together and hold for **10 seconds**. The screen goes black.
3. **Release Power only.** Keep holding **Home**.
4. Continue holding **Home** for **10 more seconds**.
5. Release Home. The iPad is now in DFU.

## When to do it

- **Boot attempt**: I start `tools/exploit.py` → it prints the DFU prompt → you enter DFU → I run the exploit automatically.

## Timeout / recovery

- If the exploit can't find the device in ~60 s, I'll say "try again." Press Power+Home to force restart, then repeat.
- To exit DFU and return to iOS: hold **Power + Home** together for 10 s. Device reboots to iOS.
- If iOS boots instead of staying dark, you released too early — redo the sequence.

## ⚠️ Critical notes

- Do **NOT** let it sit plugged in idle — it may auto-boot to recovery (iTunes logo). That's fine; re-enter DFU is always possible.
- Building and flashing openiBoot to NOR is **out of scope** — we run everything from RAM, no NAND/NOR writes. Your iPad's iOS stays fully intact.
- If you have never restored this iPad, DFU + limera1n will simply run unsigned code from RAM. Nothing persistent is modified.
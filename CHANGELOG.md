# Patch notes

## 1.0.3

**Fixes RDP Wrapper loading but doing nothing after a Windows update** ("The number of connections to this computer is limited").

### Fixed

- One of the config lists uses Linux line breaks. RDP Wrapper can't read that format, so it loaded without patching anything and Home still said "All set". The app now always saves the config in the Windows format, and fixes configs that were saved the wrong way
- **Repair** and **Check for updates** now check in the memory of the RDP service that the patch is really active. If it isn't, they restart the RDP service and check again. No need to restart the PC

### Improved

- **Home** shows "RDP Wrapper isn't active" when the patch didn't take, instead of "All set"
- With **Update automatically** on, the app fixes this by itself when it opens
- Scripts are sent to PowerShell another way, so they no longer hit the Windows command-line size limit

## 1.0.2

**Fixes the app not finding the RDP config for some Windows versions.**

### Fixed

- If GitHub couldn't be reached (bad connection, DNS, proxy, antivirus or VPN), the app said your Windows wasn't supported. Now it says it couldn't reach GitHub
- An error page or a Wi-Fi login page could be read as "no support". Now the app checks that it really downloaded a config list

### Improved

- Looks in 3 config lists instead of 2 (sebaxakerhtc, affinityv and asmtron)
- Every list has a backup address (jsDelivr) and is tried twice before giving up
- **Home** shows the RDP version the app looks for (the version of `termsrv.dll`, which is not the same as the Windows build), so it's easy to compare with the lists
- The **Log** says which list and address the config came from

## 1.0.1

**The app now speaks English.**

### Added

- Full English translation: every screen, the profile window, the tray menu and the log
- Automatic language: Portuguese if your Windows is in Portuguese, English for everyone else
- A language option in **Settings**, if you want to pick it yourself

### Good to know

- Some code, comments and file names are still in Portuguese. This was made by a Brazilian, with help from an AI assistant.
- Coming from an older version? Use **Quit and close everything** (or **Sair e fechar tudo**) on the icon near the clock before opening the new one. Your profiles, passwords and settings stay the same.

## 1.0

- First version on GitHub

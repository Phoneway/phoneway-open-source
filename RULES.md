# Phoneway tool rules

These rules apply to Electronics Toolkit, File Unpacker, Digital Whiteboard, Download Manager, Shop Management, and every tool or function added later.

1. Build native Windows x64 apps that run on Windows 10, Windows 11, and later Windows without administrator rights.
2. Declare PerMonitorV2 DPI, long-path support, and the Windows 10 compatibility manifest. Later Windows versions use that same compatibility path.
3. Use documented Windows APIs, with a runtime fallback when an optional API is unavailable.
4. Keep the window responsive. Listing, extraction, download, hashing, PDF, and disk saves must not freeze typing or drawing.
5. Every visible control must perform its labeled action. Print, save, payment, labour, cancel, and open actions must complete.
6. Save records atomically and keep a backup. Switching a data drive must load an existing shop file instead of silently overwriting it.
7. Keep UI text in English, the shared dark theme, and a Light toggle.
8. Rebuild, run the tool tests, and open the new executable after a change.

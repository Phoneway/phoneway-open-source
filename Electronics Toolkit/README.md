# Phoneway Electronics Toolkit 1.4.0

PHONEWAY TECHNICAL INSTITUTE

Native offline Windows x64 development build. Runs on Windows 10 x64, Windows 11 x64, and later Windows. The portable executable uses only Windows system DLLs and has a statically linked C++ runtime. No installation or network connection is required. Open `PhonewayElectronicsToolkit.exe`, select a calculator and enter values. The result updates as fields change; use the unit selectors to enter engineering units. Scientific notation and decimal points are accepted. Blank fields are permitted when solving for an unknown or omitting an optional network component. Select the output text to copy it.

## Calculators

| Calculator | Inputs | Output / formula |
|---|---|---|
| Ohm's Law | Any two of voltage, current and resistance | All three and P=VI |
| Resistor Color Code | Four color bands | Resistance and tolerance %, with live band preview |
| Voltage Divider | Input voltage, R1 and R2 | Unloaded Vout=Vin×R2/(R1+R2) |
| LED Resistor | Supply voltage, forward voltage, LED current | R=(Vs−Vf)/I and resistor power (Vs−Vf)×I |
| Resistor Networks | Two to four resistances | Series sum and parallel reciprocal sum |
| Electrical Power | Any two of P, V, I, R | All four DC quantities |
| Capacitor Networks | Two to four capacitances | Series reciprocal sum and parallel sum |
| Battery Estimator | Nominal voltage, rated capacity, constant load current | Nominal energy (Wh), ideal runtime (h), load power (W) |

The searchable calculator library also provides the following engineering categories. Select a category or search across titles, formulas and assumptions. Use Copy result, Reset, History (last 30 valid calculations, persisted locally), Export report (UTF-8 text or A4 PDF), Print and the light/dark theme control. The report contains the calculator formula, supplied inputs and results. Ctrl+F focuses search, Ctrl+R resets the mode, Ctrl+S exports the calculation, Ctrl+P opens the standard printer dialog, and F1 opens help and version information.

| Category | Added calculations |
|---|---|
| Basic electrical | Energy and consumption, resistive voltage drop, conductance, efficiency and power loss |
| Resistors | 3-, 5- and 6-band marking (4-band retained), SMD numeric/R-decimal markings, EIA-96 YAGEO convention, tolerance and rating utilization, pull-resistor sizing with a specified current |
| Capacitors and filters | Charge and stored energy, RC time constant and cutoff, RC charging/discharging and capacitive reactance |
| Inductors and AC | Inductive reactance, series RLC impedance, LC resonance, frequency/wavelength, sine RMS/peak/peak-to-peak and apparent/real/reactive power magnitude |
| Semiconductors | Diode/transistor static dissipation, zener operating-point series resistor, BJT base resistor with supplied gain, MOSFET average gate drive, approximate bridge peak and linear regulator dissipation |
| Batteries | Identical-cell series/parallel configuration, constant-current charge-time estimate with supplied efficiency, measured-capacity percentage |
| PCB | Resistive trace estimate and width from user-supplied current density |

Version 1.2.0 added seven calculators to the original 40: loaded voltage divider, measured BJT DC gain, forward Shockley diode model, MOSFET conduction and transition losses, rectifier ripple/reservoir capacitor, calibrated battery capacity interpolation, and a legacy IPC-2221 PCB trace-sizing estimate. The models use device values provided by the operator. The calibration calculator interpolates between two measured points and rejects extrapolation; no generic cell voltage curve is assumed. The thermal estimate uses the documented IPC-2221 empirical relation and rejects currents above 40 A or rises above 100 °C. It does not establish IPC-2152 compliance or production thermal safety. Specific hardware still needs verified device specifications and measured board conditions. The EIA-96 decoder explicitly follows the documented YAGEO letters Y, X and A–F; alternatives require the manufacturer marking table. The PDF export renders the complete report to an A4 page, including engineering symbols. It is readable and printable; the text export remains available for selectable text. The portable application retains the latest 30 reports under %LOCALAPPDATA%\Phoneway\ElectronicsToolkit\history.pth by default. The PHONEWAY_ET_HISTORY_FILE environment variable selects a separate history file for isolated test sessions. Stored values remain on the device. Unreadable history is preserved and session history remains available. Physical printer output and manual save-dialog acceptance remain pending.

Additional formula references: [TI MOSFET switching losses](https://www.ti.com/lit/an/snva282b/snva282b.pdf), [forward diode model](https://www.allaboutcircuits.com/tools/ideal-diode-current-and-voltage-calculator), [exact SI constants](https://www.nist.gov/pml/special-publication-330/sp-330-section-2), [rectifier ripple](https://www.electronics-tutorials.ws/diode/diode_6.html), [Qorvo legacy PCB estimate](https://www.qorvo.com/design-hub/design-tools/interactive/pcb-trace-power-handling-calculator).

Original engineering references: [OpenStax DC circuit and resistivity equations](https://openstax.org/books/university-physics-volume-2/pages/9-key-equations), [RC circuits](https://openstax.org/books/university-physics-volume-2/pages/10-5-rc-circuits), [AC circuit equations](https://openstax.org/books/university-physics-volume-2/pages/15-key-equations), [energy stored in capacitors](https://openstax.org/books/college-physics-2e/pages/19-section-summary), [Vishay resistor markings](https://www.vishay.com/docs/20020/smdmark.pdf), [Vishay tolerance chart](https://www.vishay.com/docs/20143/colorcod.pdf), [YAGEO EIA-96 marking table](https://yageogroup.com/content/Resource%2520Library/Product%2520Guide-Catalog/yageo_PYu-R_Marking_3_19050818_924.pdf), [TI gate-drive power reference](https://www.ti.com/document-viewer/lit/html/SSZTBF1/GUID-8A226686-9939-4ACF-9D60-E1FDB594412B), [TI linear regulator dissipation](https://www.ti.com/lit/an/sbva027/sbva027.pdf).

The original four calculators retain their default inputs, positive-input rules, formulas, live recalculation and six significant digits. Engineering output automatically chooses a convenient supported unit, including mA and mW. The original web implementation and its behavior are unchanged. This is an ideal-component calculator; the battery result uses nominal capacity and constant load. Voltage divider results assume negligible load.

## Build and verification

Requires Windows x64, CMake 3.25 or later and Visual Studio with the C++ desktop workload and Windows SDK. Run `powershell -File .\build.ps1` from the source directory. The build script configures x64, builds Release and runs CTest. The executable is in `build\Release\PhonewayElectronicsToolkit.exe`. For integration tests run `powershell -File .\tests\ui-smoke.ps1`. Direct execution of `build\Release\calculation_tests.exe` prints each reference case.

Local build: MSVC 19.51.36260.0, Windows SDK 10.0.26100.0, CMake 4.4.4, Release x64. Final automated run: 155 engine cases, 31 native UI cases and one independent PDF render passed, 0 failures. PE imports include Windows common controls, common dialogs and native UI/system libraries. ASLR, high-entropy VA, DEP and CFG are enabled. No third-party application runtime is used. The report PDF was independently rendered by Poppler at 595×842 and inspected; the report image retains Ω and µ symbols.

This local development executable is unsigned. A trusted code-signing identity and clean Windows 10 and Windows 11 machine acceptance remain release prerequisites. No installation, update or signing credentials are included.

The suite now has 51 modes. Battery Load Test estimates internal resistance from voltage sag under load. Current Sense Shunt sizes a resistor for a target voltage drop. DC Rail Leakage estimates current and power from rail voltage and resistance to ground. These estimates depend on the measured operating point.

USB Cable Load Test calculates loop resistance, cable loss and delivered power using a steady load current and simultaneous voltage readings at the source and device.

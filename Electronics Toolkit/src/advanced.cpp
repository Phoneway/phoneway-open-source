#include "advanced.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace toolkit {
namespace {
using Q = Quantity;
constexpr double pi = std::numbers::pi_v<double>;

Field zero(std::wstring label, std::wstring initial, Q quantity, size_t unit = 0) {
    return {std::move(label), std::move(initial), quantity, unit, {}, true};
}
Field choice(std::wstring label, std::wstring initial, std::vector<std::wstring> options) {
    return {std::move(label), std::move(initial), Q::Number, 0, std::move(options)};
}
const std::vector<std::wstring> digits = {L"Black", L"Brown", L"Red",    L"Orange", L"Yellow",
                                          L"Green", L"Blue",  L"Violet", L"Grey",   L"White"};
const std::vector<std::wstring> firstDigits(digits.begin() + 1, digits.end());
const std::vector<std::wstring> multipliers = {L"Black", L"Brown",  L"Red",  L"Orange", L"Yellow", L"Green",
                                               L"Blue",  L"Violet", L"Grey", L"White",  L"Gold",   L"Silver"};
const std::vector<std::wstring> tolerance = {L"Brown",  L"Red",  L"Green", L"Blue",
                                             L"Violet", L"Grey", L"Gold",  L"Silver"};
const std::vector<std::wstring> coefficients = {L"Brown (100)", L"Red (50)",  L"Orange (15)",
                                                L"Yellow (25)", L"Blue (10)", L"Violet (5)"};
std::vector<Field> bands(bool third, bool withTolerance, bool tcr) {
    std::vector<Field> fields = {choice(L"First digit", L"3", firstDigits),
                                 choice(L"Second digit", L"7", digits)};
    if (third)
        fields.push_back(choice(L"Third digit", L"0", digits));
    fields.push_back(choice(L"Multiplier", third ? L"1" : L"2", multipliers));
    if (withTolerance)
        fields.push_back(choice(L"Tolerance", L"0", tolerance));
    if (tcr)
        fields.push_back(choice(L"Temperature coefficient", L"0", coefficients));
    return fields;
}

const std::array<Calculator, static_cast<size_t>(Mode::Count) - 8> specs = {
    {{L"Energy and Consumption",
      L"Energy = electrical power × operating time. Assumes constant average power.",
      {{L"Power", L"100", Q::Power}, {L"Operating time", L"24", Q::Time}}},
     {L"Voltage Drop",
      L"For a resistive path, Vdrop = I × R and loss = I²R. Enter the complete path resistance.",
      {{L"Path resistance", L"0.25", Q::Resistance}, {L"Current", L"2", Q::Current}}},
     {L"Conductance",
      L"Conductance G = 1/R for a positive resistance.",
      {{L"Resistance", L"1", Q::Resistance, 1}}},
     {L"Efficiency",
      L"Efficiency = 100 × output power / input power. Loss is the difference.",
      {{L"Input power", L"100", Q::Power}, zero(L"Output power", L"85", Q::Power)}},
     {L"3-Band Resistor",
      L"Two significant digits and one multiplier. Without a tolerance band, the nominal tolerance is ±20%.",
      bands(false, false, false)},
     {L"5-Band Resistor",
      L"Three significant digits, multiplier and tolerance. Verify the manufacturer's marking convention.",
      bands(true, true, false)},
     {L"6-Band Resistor",
      L"Three significant digits, multiplier, tolerance and supported Vishay temperature coefficient bands.",
      bands(true, true, true)},
     {L"SMD Resistor Code",
      L"Enter a three/four-digit marking or decimal R code such as 103, 4701, 4R7 or R22. The result is "
      L"nominal resistance.",
      {{L"Marking code", L"103", Q::Number, 0, {}, false, true}}},
     {L"EIA-96 Resistor",
      L"Select the 01–96 index and YAGEO multiplier convention. Check the part datasheet for alternative "
      L"markings.",
      {{L"Two-digit index", L"68", Q::Number},
       choice(L"Multiplier", L"4",
              {L"Y (×0.01)", L"X (×0.1)", L"A (×1)", L"B (×10)", L"C (×100)", L"D (×1000)", L"E (×10000)",
               L"F (×100000)"})}},
     {L"Resistor Tolerance and Rating",
      L"Derive resistance range; compare worst-case V²/Rmin with the supplied rating. Rating is not a "
      L"thermal safety guarantee.",
      {{L"Nominal resistance", L"1", Q::Resistance, 1},
       zero(L"Tolerance", L"5", Q::Scalar),
       zero(L"Applied voltage", L"5", Q::Voltage),
       {L"Rated power", L"0.25", Q::Power}}},
     {L"Pull-up / Pull-down Resistor",
      L"R = voltage across the resistor / permitted current. Enter the actual logic-pin voltage and current "
      L"limits from its datasheet.",
      {{L"Voltage across resistor", L"3.3", Q::Voltage}, {L"Permitted current", L"1", Q::Current, 1}}},
     {L"Capacitor Charge and Energy",
      L"Charge Q = CV; stored energy E = ½CV² for an ideal capacitor.",
      {{L"Capacitance", L"100", Q::Capacitance, 2}, zero(L"Voltage", L"12", Q::Voltage)}},
     {L"RC Time and Filter Cutoff",
      L"Time constant τ = RC; unloaded first-order cutoff frequency fc = 1/(2πRC).",
      {{L"Resistance", L"1", Q::Resistance, 1}, {L"Capacitance", L"100", Q::Capacitance, 2}}},
     {L"RC Charging / Discharging",
      L"Ideal series RC: Vcharge = V(1 − exp(−t/RC)); Vdischarge = V exp(−t/RC).",
      {{L"Resistance", L"1", Q::Resistance, 1},
       {L"Capacitance", L"100", Q::Capacitance, 2},
       {L"Initial / supply voltage", L"5", Q::Voltage},
       zero(L"Elapsed time", L"100", Q::Seconds, 1)}},
     {L"Capacitive Reactance",
      L"Magnitude XC = 1/(2πfC) for an ideal capacitor at positive frequency.",
      {{L"Frequency", L"1", Q::Frequency, 1}, {L"Capacitance", L"1", Q::Capacitance, 2}}},
     {L"Inductive Reactance",
      L"Magnitude XL = 2πfL for an ideal inductor.",
      {{L"Frequency", L"1", Q::Frequency, 1}, {L"Inductance", L"10", Q::Inductance, 1}}},
     {L"Series RLC Impedance",
      L"Z = sqrt(R² + (XL − XC)²). The ideal circuit power factor is R/Z.",
      {zero(L"Series resistance", L"100", Q::Resistance),
       {L"Frequency", L"1", Q::Frequency, 1},
       {L"Inductance", L"10", Q::Inductance, 1},
       {L"Capacitance", L"1", Q::Capacitance, 2}}},
     {L"LC Resonance",
      L"Ideal resonance frequency f0 = 1/(2π√(LC)).",
      {{L"Inductance", L"10", Q::Inductance, 1}, {L"Capacitance", L"100", Q::Capacitance, 3}}},
     {L"Frequency and Wavelength",
      L"Wavelength = propagation speed / frequency. Supply the speed appropriate to the medium.",
      {{L"Frequency", L"100", Q::Frequency, 2}, {L"Propagation speed", L"299792458", Q::Speed}}},
     {L"Sine RMS / Peak",
      L"For a zero-offset sine wave, Vrms = Vpeak/√2 and Vpp = 2Vpeak.",
      {zero(L"Reference voltage", L"12", Q::Voltage),
       choice(L"Reference type", L"0", {L"RMS", L"Peak", L"Peak-to-peak"})}},
     {L"AC Power and Power Factor",
      L"Sinusoidal single-phase load: S = Vrms × Irms, P = S × PF, |Q| = sqrt(S² − P²). Enter PF as a "
      L"percentage.",
      {{L"RMS voltage", L"230", Q::Voltage},
       {L"RMS current", L"2", Q::Current},
       zero(L"Power factor", L"80", Q::Scalar)}},
     {L"Diode / Transistor Dissipation",
      L"At the supplied operating point, P = voltage drop × current. Does not include switching or thermal "
      L"behavior.",
      {zero(L"Device voltage drop", L"0.7", Q::Voltage), zero(L"Device current", L"100", Q::Current, 1)}},
     {L"Zener Series Resistor",
      L"R = (Vin − Vz)/(Iz + Iload). Uses user-specified zener and load currents at one operating point.",
      {{L"Supply voltage", L"12", Q::Voltage},
       {L"Zener voltage", L"5.1", Q::Voltage},
       {L"Zener current", L"5", Q::Current, 1},
       zero(L"Load current", L"10", Q::Current, 1)}},
     {L"BJT Base Resistor",
      L"Ib = Ic / selected forced gain; Rb = (Vdrive − Vbe)/Ib. Supply gain and Vbe from the actual design.",
      {{L"Drive voltage", L"3.3", Q::Voltage},
       {L"Base-emitter voltage", L"0.7", Q::Voltage},
       {L"Collector current", L"100", Q::Current, 1},
       {L"Selected gain", L"10", Q::Number}}},
     {L"MOSFET Gate Drive",
      L"Average gate current = Qg × f, driver energy per cycle = Qg × Vg. Enter gate charge at the actual "
      L"drive conditions.",
      {{L"Gate charge", L"20", Q::Charge, 3},
       {L"Switching frequency", L"100", Q::Frequency, 1},
       {L"Gate drive voltage", L"10", Q::Voltage}}},
     {L"Bridge Rectifier Peak",
      L"Approximate unloaded reservoir peak for a sine input: √2 × Vrms − 2Vf. Excludes ripple and source "
      L"impedance.",
      {{L"AC RMS voltage", L"12", Q::Voltage}, zero(L"Drop per diode", L"0.7", Q::Voltage)}},
     {L"Linear Regulator Dissipation",
      L"Pheat = (Vin − Vout) × Iout + Vin × Iq. Enter quiescent current from the regulator data.",
      {{L"Input voltage", L"12", Q::Voltage},
       {L"Output voltage", L"5", Q::Voltage},
       {L"Output current", L"100", Q::Current, 1},
       zero(L"Quiescent current", L"0", Q::Current, 1)}},
     {L"Battery Pack Configuration",
      L"Identical cells only: series count increases voltage; parallel count increases capacity. Nominal "
      L"values only.",
      {{L"Cell voltage", L"3.7", Q::Voltage},
       {L"Cell capacity", L"3000", Q::Capacity, 1},
       {L"Cells in series", L"2", Q::Number},
       {L"Parallel groups", L"2", Q::Number}}},
     {L"Battery Charge Time",
      L"Ideal estimate: time = required capacity / (charge current × efficiency). Actual charging depends on "
      L"chemistry and controller.",
      {{L"Capacity to replenish", L"2000", Q::Capacity, 1},
       {L"Charge current", L"500", Q::Current, 1},
       {L"Assumed efficiency", L"80", Q::Scalar}}},
     {L"Battery Capacity Percentage",
      L"Remaining capacity percentage = 100 × measured remaining capacity / reference full capacity. "
      L"Requires measured capacity, not voltage alone.",
      {zero(L"Remaining capacity", L"1500", Q::Capacity, 1),
       {L"Full reference capacity", L"3000", Q::Capacity, 1}}},
     {L"PCB Trace Resistance",
      L"R = ρL/(width × thickness), plus voltage drop and I²R. Resistivity and dimensions must match the "
      L"actual conductor.",
      {{L"Resistivity", L"17.2", Q::Resistivity, 1},
       {L"Trace length", L"100", Q::Distance, 2},
       {L"Trace width", L"1", Q::Distance, 2},
       {L"Copper thickness", L"35", Q::Distance, 3},
       zero(L"Current", L"1", Q::Current)}},
     {L"Trace Width by Current Density",
      L"Width = current/(specified current density × thickness). Current density is a design input; this is "
      L"not a thermal ampacity model.",
      {{L"Current", L"1", Q::Current},
       {L"Selected current density", L"10", Q::CurrentDensity, 1},
       {L"Copper thickness", L"35", Q::Distance, 3}}},
     {L"Loaded Voltage Divider",
      L"Rbottom = R2 || load. Vout = Vin × Rbottom/(R1 + Rbottom). Assumes an ideal DC source.",
      {{L"Input voltage", L"12", Q::Voltage},{L"R1",L"1000",Q::Resistance},
       {L"R2",L"2000",Q::Resistance},{L"Load resistance",L"2000",Q::Resistance}}},
     {L"Measured BJT DC Gain",
      L"DC current gain = Ic/Ib. Emitter current = Ic + Ib. Use measured currents at the same operating point.",
      {{L"Collector current",L"100",Q::Current,1},{L"Base current",L"2",Q::Current,1}}},
     {L"Shockley Diode Model",
      L"Forward current = Is × expm1(Vf/(n × kT/q)). Enter measured or specified saturation current, ideality and junction temperature. Excludes series resistance and breakdown.",
      {zero(L"Forward voltage",L"0.6",Q::Voltage),{L"Saturation current",L"1e-12",Q::Current},
       {L"Ideality factor",L"2",Q::Number},{L"Junction temperature (K)",L"300",Q::Number}}},
     {L"MOSFET Conduction and Switching Loss",
      L"Conduction = Irms² × Rds(on). Overlap loss ≈ Vds × Iswitch × (tr+tf) × f/2. Use RMS device current including duty cycle; excludes Coss, recovery and driver losses.",
      {{L"RDS(on)",L"10",Q::Resistance,3},{L"RMS device current",L"5",Q::Current},
       {L"Switching drain voltage",L"48",Q::Voltage},{L"Transition current",L"5",Q::Current},
       zero(L"Total rise + fall time",L"100",Q::Seconds,3),{L"Switching frequency",L"100",Q::Frequency,1}}},
     {L"Rectifier Ripple and Reservoir",
      L"Approximate ripple = I/(fpulse × C). Full-wave uses twice the line frequency. Ideal constant current; select real capacitor voltage, ripple-current and ESR ratings separately.",
      {{L"Line frequency",L"50",Q::Frequency},choice(L"Rectification",L"1",{L"Half-wave",L"Full-wave"}),
       {L"DC load current",L"500",Q::Current,1},{L"Installed capacitance",L"2200",Q::Capacitance,2},
       {L"Target ripple voltage",L"0.5",Q::Voltage}}},
     {L"Battery Calibration Interpolation",
      L"Interpolates between two user-supplied voltage/capacity calibration points. Values must come from the actual cell at comparable load and temperature. No generic battery chemistry curve.",
      {{L"Measured voltage",L"3.7",Q::Voltage},{L"Low calibration voltage",L"3.5",Q::Voltage},
       zero(L"Low capacity (%)",L"20",Q::Scalar),{L"High calibration voltage",L"3.9",Q::Voltage},
       {L"High capacity (%)",L"80",Q::Scalar}}},
     {L"PCB Thermal Trace Estimate",
      L"Legacy IPC-2221: I = k × ΔT^0.44 × A(mil²)^0.725. Limit: 40 A, 100 °C rise. Validate cooling and PCB stack-up independently.",
      {{L"Design current",L"2",Q::Current},{L"Allowed rise (°C)",L"10",Q::Number},
       {L"Copper thickness",L"35",Q::Distance,3},{L"Existing trace width",L"1",Q::Distance,2},
       choice(L"PCB layer",L"0",{L"External",L"Internal"})}},
     {L"Battery Load Test",
      L"R = (Vopen - Vload) / I. Includes contact and lead resistance. Compare readings at the same state of charge.",
      {{L"Open voltage",L"4.1",Q::Voltage},{L"Loaded voltage",L"3.9",Q::Voltage},{L"Load current",L"2",Q::Current}}},
     {L"Current Sense Shunt",
      L"R = Vsense / Imax. P = Imax x Vsense. Output assumes a linear amplifier with zero offset.",
      {{L"Full-scale current",L"5",Q::Current},{L"Sense voltage",L"0.05",Q::Voltage},{L"Amplifier gain",L"20",Q::Number}}},
     {L"DC Rail Leakage",
      L"I = V / R. P = V x I. Steady resistive load only. Capacitors and active devices can affect measured resistance.",
      {{L"Rail voltage",L"1.8",Q::Voltage},{L"Resistance to ground",L"900",Q::Resistance}}},
     {L"USB Cable Load Test",
      L"Rloop = (Vsource - Vdevice) / I. Loss = I x voltage drop. Measure both ends at the same steady load. Includes connector losses.",
      {{L"Source voltage",L"5",Q::Voltage},{L"Device voltage",L"4.8",Q::Voltage},{L"Load current",L"2",Q::Current}}}}};

Result invalid(std::wstring message) {
    return {{}, std::move(message)};
}
Result checked(std::initializer_list<Reading> readings) {
    for (const auto &reading : readings)
        if (!std::isfinite(reading.value) || (reading.value < std::numeric_limits<double>::min() &&
                                              !(reading.value == 0 && reading.allowZero)))
            return invalid(L"Values out of range.");
    return {std::vector<Reading>(readings), {}};
}
double multiplier(int index) {
    return std::pow(10.0, index == 10 ? -1 : index == 11 ? -2 : index);
}
bool integer(double value) {
    return std::floor(value) == value;
}
constexpr std::array<int, 96> e96 = {
    100, 102, 105, 107, 110, 113, 115, 118, 121, 124, 127, 130, 133, 137, 140, 143, 147, 150, 154, 158,
    162, 165, 169, 174, 178, 182, 187, 191, 196, 200, 205, 210, 215, 221, 226, 232, 237, 243, 249, 255,
    261, 267, 274, 280, 287, 294, 301, 309, 316, 324, 332, 340, 348, 357, 365, 374, 383, 392, 402, 412,
    422, 432, 442, 453, 464, 475, 487, 499, 511, 523, 536, 549, 562, 576, 590, 604, 619, 634, 649, 665,
    681, 698, 715, 732, 750, 768, 787, 806, 825, 845, 866, 887, 909, 931, 953, 976};
} // namespace

const Calculator &advancedCalculator(Mode mode) {
    return specs.at(static_cast<size_t>(mode) - 8);
}

std::wstring_view category(Mode mode) {
    switch (mode) {
    case Mode::Ohm:
    case Mode::Power:
    case Mode::EnergyUse:
    case Mode::VoltageDrop:
    case Mode::Efficiency:
    case Mode::Conductance:
        return L"Basic electrical";
    case Mode::Bands:
    case Mode::Bands3:
    case Mode::Bands5:
    case Mode::Bands6:
    case Mode::Smd:
    case Mode::Eia96:
    case Mode::Resistors:
    case Mode::Divider:
    case Mode::LoadedDivider:
    case Mode::Led:
    case Mode::ResistorTolerance:
    case Mode::PullResistor:
        return L"Resistor engineering";
    case Mode::Capacitors:
    case Mode::CapacitorEnergy:
    case Mode::RcTime:
    case Mode::RcCharge:
    case Mode::CapacitiveReactance:
        return L"Capacitors and filters";
    case Mode::InductiveReactance:
    case Mode::Rlc:
    case Mode::Resonance:
    case Mode::Wavelength:
    case Mode::Rms:
    case Mode::AcPower:
        return L"Inductors and AC";
    case Mode::DiodePower:
    case Mode::Zener:
    case Mode::Bjt:
    case Mode::MosfetGate:
    case Mode::Bridge:
    case Mode::Regulator:
    case Mode::BjtGain:
    case Mode::ShockleyDiode:
    case Mode::MosfetLoss:
    case Mode::RectifierRipple:
        return L"Semiconductors";
    case Mode::Battery:
    case Mode::BatteryPack:
    case Mode::BatteryCharge:
    case Mode::BatteryPercent:
    case Mode::BatterySag:
    case Mode::BatteryCalibration:
        return L"Batteries and charging";
    case Mode::ShuntSense:
    case Mode::RailLeakage:
    case Mode::CableLoss:
    case Mode::TraceResistance:
    case Mode::TraceWidth:
    case Mode::PcbThermalTrace:
        return L"PCB engineering";
    default:
        return L"";
    }
}

Result calculateSmd(std::wstring_view code) {
    if (code.empty() || code.size() > 4)
        return invalid(L"Enter a three/four-digit or R-decimal marking.");
    const auto marker = code.find_first_of(L"Rr");
    if (marker != code.npos) {
        if (code.size() < 2 || marker == code.size() - 1 ||
            code.find_first_of(L"Rr", marker + 1) != code.npos)
            return invalid(L"Invalid R-decimal resistor code.");
        double value = 0, place = 1;
        for (size_t i = 0; i < code.size(); ++i) {
            if (i == marker)
                continue;
            if (code[i] < L'0' || code[i] > L'9')
                return invalid(L"Invalid resistor marking.");
            if (i < marker)
                value = value * 10 + (code[i] - L'0');
            else {
                place *= 10;
                value += (code[i] - L'0') / place;
            }
        }
        return checked({{L"Nominal resistance", value, Q::Resistance, true}});
    }
    if (code.size() != 3 && code.size() != 4)
        return invalid(L"Use a three- or four-digit marking.");
    int significant = 0;
    for (wchar_t digit : code) {
        if (digit < L'0' || digit > L'9')
            return invalid(L"Invalid resistor marking.");
    }
    for (size_t i = 0; i + 1 < code.size(); ++i)
        significant = significant * 10 + (code[i] - L'0');
    return checked(
        {{L"Nominal resistance", significant * std::pow(10.0, code.back() - L'0'), Q::Resistance, true}});
}

Result calculateAdvanced(Mode mode, const std::vector<Value> &values) {
    if (mode == Mode::Smd)
        return invalid(L"Enter the resistor marking as text.");
    const auto &fields = advancedCalculator(mode).fields;
    if (values.size() != fields.size())
        return invalid(L"Invalid number of inputs.");
    std::array<double, 6> v{};
    for (size_t i = 0; i < fields.size(); ++i) {
        if (!values[i] || !std::isfinite(*values[i]))
            return invalid(L"Enter valid values in every field.");
        v[i] = *values[i];
        if (!fields[i].choices.empty()) {
            if (v[i] < 0 || v[i] >= fields[i].choices.size() || !integer(v[i]))
                return invalid(L"Select a valid option.");
        } else if (v[i] < 0 || (v[i] == 0 && !fields[i].allowZero))
            return invalid(L"Enter positive values in required fields.");
        else if (v[i] > 0 && v[i] < std::numeric_limits<double>::min())
            return invalid(L"Values out of range.");
    }
    const auto [a, b, c, d, e, f] = v;
    switch (mode) {
    case Mode::BatterySag:
        if (b > a) return invalid(L"Loaded voltage exceeds the open-circuit voltage.");
        return checked({{L"Voltage sag",a-b,Q::Voltage,true},
                        {L"Effective resistance",(a-b)/c,Q::Resistance,true},
                        {L"Internal loss",(a-b)*c,Q::Power,true}});
    case Mode::ShuntSense:
        return checked({{L"Shunt resistance",b/a,Q::Resistance},
                        {L"Full-scale dissipation",a*b,Q::Power},
                        {L"Amplifier output",b*c,Q::Voltage}});
    case Mode::CableLoss:
        if(b>a)return invalid(L"Device voltage exceeds the source voltage. Check the measurement points.");
        return checked({{L"Loop resistance",(a-b)/c,Q::Resistance,true},
                        {L"Cable loss",(a-b)*c,Q::Power,true},
                        {L"Delivered power",b*c,Q::Power}});
    case Mode::RailLeakage:
        return checked({{L"Leakage current",a/b,Q::Current},{L"Power loss",a*(a/b),Q::Power}});
    case Mode::EnergyUse:
        return checked({{L"Energy", a * b, Q::Energy}, {L"Energy in joules", a * b * 3600, Q::Joules}});
    case Mode::VoltageDrop:
        return checked({{L"Voltage drop", a * b, Q::Voltage}, {L"Power loss", a * b * b, Q::Power}});
    case Mode::Conductance:
        return checked({{L"Conductance", 1 / a, Q::Conductance}});
    case Mode::Efficiency:
        if (b > a)
            return invalid(L"Output power cannot exceed input power.");
        return checked(
            {{L"Efficiency", 100 * (b / a), Q::Scalar, b == 0}, {L"Power loss", a - b, Q::Power, a == b}});
    case Mode::Bands3:
        return checked({{L"Resistance", (10 * (a + 1) + b) * multiplier(static_cast<int>(c)), Q::Resistance},
                        {L"Tolerance (±)", 20, Q::Scalar}});
    case Mode::Bands5:
    case Mode::Bands6: {
        constexpr double tol[] = {1, 2, .5, .25, .1, .05, 5, 10}, tcr[] = {100, 50, 15, 25, 10, 5};
        auto result = checked(
            {{L"Resistance", (100 * (a + 1) + 10 * b + c) * multiplier(static_cast<int>(d)), Q::Resistance},
             {L"Tolerance (±)", tol[static_cast<int>(e)], Q::Scalar}});
        if (mode == Mode::Bands6 && result.error.empty())
            result.readings.push_back({L"Temperature coefficient (±)", tcr[static_cast<int>(f)], Q::Tcr});
        return result;
    }
    case Mode::Eia96:
        if (a < 1 || a > 96 || !integer(a))
            return invalid(L"EIA-96 index must be an integer from 01 to 96.");
        return checked({{L"Nominal resistance", e96[static_cast<size_t>(a) - 1] * std::pow(10.0, b - 2),
                         Q::Resistance}});
    case Mode::ResistorTolerance: {
        if (b >= 100)
            return invalid(L"Tolerance must be less than 100%.");
        const double minimum = a * (1 - b / 100), loss = c / minimum * c;
        return checked({{L"Minimum resistance", minimum, Q::Resistance},
                        {L"Maximum resistance", a * (1 + b / 100), Q::Resistance},
                        {L"Worst-case dissipation", loss, Q::Power, c == 0},
                        {L"Rated power utilization", 100 * loss / d, Q::Scalar, c == 0}});
    }
    case Mode::PullResistor:
        return checked({{L"Resistance", a / b, Q::Resistance}, {L"Resistor power", a * b, Q::Power}});
    case Mode::CapacitorEnergy:
        return checked(
            {{L"Charge", a * b, Q::Charge, b == 0}, {L"Stored energy", a * b * b / 2, Q::Joules, b == 0}});
    case Mode::RcTime:
        return checked({{L"Time constant", a * b, Q::Seconds},
                        {L"Cutoff frequency", 1 / (2 * pi * a * b), Q::Frequency}});
    case Mode::RcCharge: {
        const double tau = a * b;
        if (!std::isfinite(tau) || tau <= 0)
            return invalid(L"Time constant out of range.");
        return checked({{L"Charging voltage", -c * std::expm1(-d / tau), Q::Voltage, d == 0},
                        {L"Discharging voltage", c * std::exp(-d / tau), Q::Voltage, true},
                        {L"Time constant", tau, Q::Seconds}});
    }
    case Mode::CapacitiveReactance:
        return checked({{L"Capacitive reactance", 1 / (2 * pi * a * b), Q::Resistance}});
    case Mode::InductiveReactance:
        return checked({{L"Inductive reactance", 2 * pi * a * b, Q::Resistance}});
    case Mode::Rlc: {
        const double xl = 2 * pi * b * c, xc = 1 / (2 * pi * b * d), z = std::hypot(a, xl - xc);
        if (z == 0)
            return invalid(L"Ideal zero impedance at resonance.");
        return checked({{L"Inductive reactance", xl, Q::Resistance},
                        {L"Capacitive reactance", xc, Q::Resistance},
                        {L"Impedance magnitude", z, Q::Resistance},
                        {L"Power factor", 100 * a / z, Q::Scalar, a == 0}});
    }
    case Mode::Resonance:
        return checked({{L"Resonant frequency", 1 / (2 * pi * std::sqrt(a) * std::sqrt(b)), Q::Frequency}});
    case Mode::Wavelength:
        return checked({{L"Wavelength", b / a, Q::Distance}, {L"Period", 1 / a, Q::Seconds}});
    case Mode::Rms: {
        const double peak = b == 0 ? a * std::sqrt(2.0) : b == 1 ? a : a / 2;
        return checked({{L"RMS voltage", peak / std::sqrt(2.0), Q::Voltage, a == 0},
                        {L"Peak voltage", peak, Q::Voltage, a == 0},
                        {L"Peak-to-peak voltage", 2 * peak, Q::Voltage, a == 0}});
    }
    case Mode::AcPower: {
        if (c > 100)
            return invalid(L"Power factor must be from 0 to 100%.");
        const double s = a * b, pf = c / 100;
        return checked(
            {{L"Apparent power", s, Q::ApparentPower},
             {L"Real power", s * pf, Q::Power, c == 0},
             {L"Reactive power magnitude", s * std::sqrt((1 - pf) * (1 + pf)), Q::ReactivePower, c == 100}});
    }
    case Mode::DiodePower:
        return checked({{L"Device power", a * b, Q::Power, a == 0 || b == 0}});
    case Mode::Zener:
        if (a <= b)
            return invalid(L"Supply voltage must exceed the zener voltage.");
        return checked({{L"Series resistor", (a - b) / (c + d), Q::Resistance},
                        {L"Resistor dissipation", (a - b) * (c + d), Q::Power},
                        {L"Zener dissipation", b * c, Q::Power}});
    case Mode::Bjt:
        if (a <= b)
            return invalid(L"Drive voltage must exceed the base-emitter voltage.");
        return checked(
            {{L"Base current", c / d, Q::Current}, {L"Base resistor", (a - b) / (c / d), Q::Resistance}});
    case Mode::MosfetGate:
        return checked({{L"Average gate current", a * b, Q::Current},
                        {L"Gate-drive energy", a * c, Q::Joules},
                        {L"Average gate-drive power", a * b * c, Q::Power}});
    case Mode::Bridge:
        if (a * std::sqrt(2.0) < 2 * b)
            return invalid(L"Input peak is below the two diode drops.");
        return checked({{L"Approximate peak output", a * std::sqrt(2.0) - 2 * b, Q::Voltage, true}});
    case Mode::Regulator:
        if (a < b)
            return invalid(L"Input voltage must be at least the output voltage.");
        return checked({{L"Heat dissipation", (a - b) * c + a * d, Q::Power, a == b && d == 0},
                        {L"Output power", b * c, Q::Power}});
    case Mode::BatteryPack:
        if (!integer(c) || !integer(d))
            return invalid(L"Cell counts must be whole numbers.");
        return checked({{L"Pack voltage", a * c, Q::Voltage},
                        {L"Pack capacity", b * d, Q::Capacity},
                        {L"Nominal pack energy", a * c * b * d, Q::Energy}});
    case Mode::BatteryCharge:
        if (c > 100)
            return invalid(L"Efficiency must be from 0 to 100%.");
        return checked({{L"Estimated charge time", a / (b * (c / 100)), Q::Time}});
    case Mode::BatteryPercent:
        if (a > b)
            return invalid(L"Remaining capacity cannot exceed reference capacity.");
        return checked({{L"Capacity percentage", 100 * (a / b), Q::Scalar, a == 0}});
    case Mode::TraceResistance: {
        const double r = a * b / (c * d);
        return checked({{L"Trace resistance", r, Q::Resistance},
                        {L"Voltage drop", r * e, Q::Voltage, e == 0},
                        {L"Trace power loss", r * e * e, Q::Power, e == 0}});
    }
    case Mode::TraceWidth:
        return checked({{L"Required width", a / (b * c), Q::Distance}});
    case Mode::LoadedDivider: {
        const double lower=std::min(c,d)/(1+std::min(c,d)/std::max(c,d));
        const double output=lower>=b?a/(1+b/lower):(a*(lower/b))/(1+lower/b);
        return checked({{L"Effective lower resistance",lower,Q::Resistance},{L"Loaded voltage",output,Q::Voltage},
                        {L"Load current",output/d,Q::Current}});
    }
    case Mode::BjtGain:
        return checked({{L"Measured DC gain",a/b,Q::Number},{L"Emitter current",a+b,Q::Current}});
    case Mode::ShockleyDiode: {
        constexpr double k=1.380649e-23,q=1.602176634e-19;
        const double thermalVoltage=(k/q)*d;
        if(c<1||!std::isfinite(thermalVoltage)||thermalVoltage<=0)
            return invalid(L"Use an ideality factor of at least 1 and a positive temperature.");
        const double exponent=(a/c)/thermalVoltage;
        const double current=a==0?0:(exponent<700?b*std::expm1(exponent):std::exp(std::log(b)+exponent));
        return checked({{L"Thermal voltage",thermalVoltage,Q::Voltage},
                        {L"Model forward current",current,Q::Current,a==0},{L"Device power",a*current,Q::Power,a==0}});
    }
    case Mode::MosfetLoss: {
        if(e*f>1) return invalid(L"Combined transition duration exceeds one switching period.");
        const double conduction=b*b*a, switching=.5*c*d*e*f;
        return checked({{L"Conduction loss",conduction,Q::Power},{L"Estimated switching loss",switching,Q::Power,e==0},
                        {L"Combined loss",conduction+switching,Q::Power}});
    }
    case Mode::RectifierRipple: {
        const double pulses=b==0?a:2*a;
        return checked({{L"Ripple frequency",pulses,Q::Frequency},{L"Approximate ripple (peak-to-peak)",(c/pulses)/d,Q::Voltage},
                        {L"Required reservoir capacitance",(c/pulses)/e,Q::Capacitance}});
    }
    case Mode::BatteryCalibration: {
        if(d<=b||e<=c||e>100||a<b||a>d) return invalid(L"Use ascending calibration points from 0 to 100% and a voltage within them.");
        double percentage=c+(e-c)*((a-b)/(d-b));
        return checked({{L"Interpolated capacity",percentage,Q::Scalar,percentage==0}});
    }
    case Mode::PcbThermalTrace: {
        if(a>40||b>100) return invalid(L"Legacy model is limited to 40 A and 100 °C rise.");
        constexpr double mil=25.4e-6;
        const double k=e==0?.048:.024;
        const double coefficient=k*std::pow(b,.44);
        const double required=std::pow(a/coefficient,1/.725)*mil*mil/c;
        const double predicted=coefficient*std::pow((c/mil)*(d/mil),.725);
        if(predicted>40)return invalid(L"Predicted current exceeds the legacy model range of 40 A.");
        return checked({{L"Estimated required width",required,Q::Distance},{L"Estimated current at existing width",predicted,Q::Current}});
    }
    default:
        return invalid(L"Unknown calculator.");
    }
}
} // namespace toolkit

#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace toolkit {

using Value = std::optional<double>;

enum class Mode {
    Ohm,
    Bands,
    Divider,
    Led,
    Resistors,
    Power,
    Capacitors,
    Battery,
    EnergyUse,
    VoltageDrop,
    Conductance,
    Efficiency,
    Bands3,
    Bands5,
    Bands6,
    Smd,
    Eia96,
    ResistorTolerance,
    PullResistor,
    CapacitorEnergy,
    RcTime,
    RcCharge,
    CapacitiveReactance,
    InductiveReactance,
    Rlc,
    Resonance,
    Wavelength,
    Rms,
    AcPower,
    DiodePower,
    Zener,
    Bjt,
    MosfetGate,
    Bridge,
    Regulator,
    BatteryPack,
    BatteryCharge,
    BatteryPercent,
    TraceResistance,
    TraceWidth,
    LoadedDivider,
    BjtGain,
    ShockleyDiode,
    MosfetLoss,
    RectifierRipple,
    BatteryCalibration,
    PcbThermalTrace,
    BatterySag,
    ShuntSense,
    RailLeakage,
    CableLoss,
    Count
};
enum class Quantity {
    Voltage,
    Current,
    Resistance,
    Power,
    Capacitance,
    Capacity,
    Time,
    Energy,
    Scalar,
    Number,
    Frequency,
    Inductance,
    Charge,
    Joules,
    Seconds,
    Conductance,
    Distance,
    Resistivity,
    Speed,
    ApparentPower,
    ReactivePower,
    Tcr,
    CurrentDensity
};

struct Unit {
    std::wstring_view label;
    double factor;
};

struct Field {
    std::wstring label;
    std::wstring initial;
    Quantity quantity;
    size_t initialUnit = 0;
    std::vector<std::wstring> choices;
    bool allowZero = false;
    bool textCode = false;
};

struct Calculator {
    std::wstring title;
    std::wstring help;
    std::vector<Field> fields;
};

struct Reading {
    std::wstring label;
    double value;
    Quantity quantity;
    bool allowZero = false;
};

struct Result {
    std::vector<Reading> readings;
    std::wstring error;
};

const std::vector<Unit> &units(Quantity quantity);
const Calculator &calculator(Mode mode);
const std::array<unsigned long, 12> &bandColors();
Value parseInput(std::wstring_view input, double factor, bool allowZero = false);
Result calculate(Mode mode, const std::vector<Value> &input);
Result calculateSmd(std::wstring_view code);
std::wstring_view category(Mode mode);
std::wstring formatReading(const Reading &reading);

} // namespace toolkit

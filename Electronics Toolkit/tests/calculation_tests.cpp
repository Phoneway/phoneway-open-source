#include "calculations.h"
#include "history.h"
#include "report.h"
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace toolkit;
namespace {
int passed = 0, failed = 0;

void check(const char *id, bool success) {
    std::cout << id << (success ? " PASS\n" : " FAIL\n");
    success ? ++passed : ++failed;
}

bool close(double actual, double expected) {
    return std::abs(actual - expected) <= std::abs(expected) * 1e-12;
}

void reference(const char *id, Mode mode, std::vector<Value> input, std::vector<double> expected) {
    const auto result = calculate(mode, input);
    bool success = result.error.empty() && result.readings.size() == expected.size();
    for (size_t n = 0; success && n < expected.size(); ++n)
        success = close(result.readings[n].value, expected[n]);
    check(id, success);
    if (!success) {
        for (const auto &reading : result.readings)
            std::wcout << reading.label << L" = " << reading.value << L'\n';
        std::wcout << result.error << L'\n';
    }
}

void rejected(const char *id, Mode mode, std::vector<Value> input) {
    check(id, !calculate(mode, input).error.empty());
}

void invalid(const char *id, std::wstring_view input, double factor = 1) {
    bool rejected = false;
    try {
        (void)parseInput(input, factor);
    } catch (const std::exception &) {
        rejected = true;
    }
    check(id, rejected);
}
} // namespace

int main() {
    const Value blank{};
    reference("ET-01 ohm current", Mode::Ohm, {5, blank, 1000}, {5, .005, 1000, .025});
    reference("ET-02 ohm voltage", Mode::Ohm, {blank, 2, 6}, {12, 2, 6, 24});
    reference("ET-03 ohm resistance", Mode::Ohm, {12, 2, blank}, {12, 2, 6, 24});
    rejected("ET-04 ohm too many", Mode::Ohm, {5, 1, 5});
    rejected("ET-05 ohm too few", Mode::Ohm, {5, blank, blank});
    rejected("ET-06 ohm zero", Mode::Ohm, {0, blank, 1000});
    reference("ET-07 bands default", Mode::Bands, {3, 7, 2, 6}, {4700, 5});
    reference("ET-08 bands gold", Mode::Bands, {0, 0, 10, 0}, {1, 1});
    reference("ET-09 bands silver", Mode::Bands, {8, 9, 11, 7}, {.99, 10});
    reference("ET-10 bands highest", Mode::Bands, {8, 9, 9, 5}, {99e9, .05});
    rejected("ET-11 invalid band", Mode::Bands, {9, 0, 2, 1});
    rejected("ET-12 fractional band", Mode::Bands, {1.5, 0, 2, 1});
    reference("ET-13 divider", Mode::Divider, {12, 1000, 2000}, {8});
    reference("ET-14 divider equal huge", Mode::Divider, {12, 1e308, 1e308}, {6});
    rejected("ET-15 divider zero", Mode::Divider, {12, 0, 1000});
    rejected("ET-16 divider missing", Mode::Divider, {12, blank, 1000});
    reference("ET-17 LED", Mode::Led, {5, 2, .01}, {300, .03});
    rejected("ET-18 LED equal voltage", Mode::Led, {2, 2, .01});
    rejected("ET-19 LED lower supply", Mode::Led, {1, 2, .01});
    rejected("ET-20 LED zero current", Mode::Led, {5, 2, 0});
    reference("ET-21 resistor pair", Mode::Resistors, {100, 220, blank, blank}, {320, 68.75});
    reference("ET-22 resistor four", Mode::Resistors, {100, 100, 100, 100}, {400, 25});
    rejected("ET-23 resistor negative", Mode::Resistors, {100, -2, blank, blank});
    rejected("ET-24 resistor missing", Mode::Resistors, {100, blank, blank, blank});
    reference("ET-25 power VI", Mode::Power, {blank, 12, 2, blank}, {24, 12, 2, 6});
    reference("ET-26 power VR", Mode::Power, {blank, 12, blank, 6}, {24, 12, 2, 6});
    reference("ET-27 power IR", Mode::Power, {blank, blank, 2, 6}, {24, 12, 2, 6});
    reference("ET-28 power PV", Mode::Power, {24, 12, blank, blank}, {24, 12, 2, 6});
    reference("ET-29 power PI", Mode::Power, {24, blank, 2, blank}, {24, 12, 2, 6});
    reference("ET-30 power PR", Mode::Power, {24, blank, blank, 6}, {24, 12, 2, 6});
    rejected("ET-31 power inconsistent count", Mode::Power, {24, 12, 2, blank});
    reference("ET-32 capacitor pair", Mode::Capacitors, {100e-6, 220e-6, blank, blank}, {68.75e-6, 320e-6});
    reference("ET-33 capacitor four", Mode::Capacitors, {1e-9, 1e-9, 1e-9, 1e-9}, {.25e-9, 4e-9});
    rejected("ET-34 capacitor zero", Mode::Capacitors, {1e-6, 0, blank, blank});
    reference("ET-35 battery", Mode::Battery, {3.7, 3, .5}, {11.1, 6, 1.85});
    rejected("ET-36 battery zero load", Mode::Battery, {3.7, 3, 0});
    rejected("ET-37 overflow", Mode::Ohm, {blank, 1e308, 1e308});
    rejected("ET-38 underflow", Mode::Ohm, {blank, 1e-300, 1e-300});
    rejected("ET-39 infinity", Mode::Divider, {std::numeric_limits<double>::infinity(), 1, 2});
    rejected("ET-40 NaN", Mode::Divider, {std::numeric_limits<double>::quiet_NaN(), 1, 2});
    check("ET-41 blank", !parseInput(L"  ", 1));
    check("ET-42 kilo-ohm", close(*parseInput(L"4.7", 1000), 4700));
    check("ET-43 milliamp", close(*parseInput(L"10", .001), .01));
    check("ET-44 microfarad", close(*parseInput(L"+220", 1e-6), .00022));
    check("ET-45 scientific notation", close(*parseInput(L"  1.25e-3  ", 1), .00125));
    check("ET-46 milliamp-hour", close(*parseInput(L"3000", .001), 3));
    invalid("ET-47 text", L"seven");
    invalid("ET-48 trailing text", L"5V");
    invalid("ET-49 decimal comma", L"1,2");
    invalid("ET-50 zero", L"0");
    invalid("ET-51 negative", L"-1");
    invalid("ET-52 infinity", L"inf");
    invalid("ET-53 NaN", L"nan");
    invalid("ET-54 input overflow", L"1e999");
    invalid("ET-55 conversion overflow", L"1e308", 1e6);
    invalid("ET-56 underflow", L"1e-308", .001);
    invalid("ET-57 invalid hex", L"0x10");
    check("ET-58 six significant digits",
          formatReading({L"Resistance", 1234.567, Quantity::Resistance}) == L"1.23457 kΩ");
    check("ET-59 LED result unit", formatReading({L"Power", .03, Quantity::Power}) == L"30 mW");
    check("ET-60 capacitance display",
          formatReading({L"Capacitance", .00022, Quantity::Capacitance}) == L"220 µF");
    reference("ET-61 divider extreme representable ratio", Mode::Divider, {1e308, 1e308, 1e-300}, {1e-300});
    reference("EA-01 energy consumption", Mode::EnergyUse, {100, 24}, {2400, 8640000});
    reference("EA-02 voltage drop", Mode::VoltageDrop, {.25, 2}, {.5, 1});
    reference("EA-03 conductance", Mode::Conductance, {1000}, {.001});
    reference("EA-04 efficiency", Mode::Efficiency, {100, 85}, {85, 15});
    reference("EA-05 efficiency zero", Mode::Efficiency, {100, 0}, {0, 100});
    rejected("EA-06 invalid efficiency", Mode::Efficiency, {100, 110});
    reference("EA-07 three bands", Mode::Bands3, {3, 7, 2}, {4700, 20});
    reference("EA-08 five bands", Mode::Bands5, {3, 7, 0, 1, 0}, {4700, 1});
    reference("EA-09 six bands", Mode::Bands6, {3, 7, 0, 1, 0, 2}, {4700, 1, 15});
    rejected("EA-10 invalid six band", Mode::Bands6, {3, 7, 0, 1, 0, 6});
    auto smd = calculateSmd(L"103");
    check("EA-11 SMD three digits", smd.error.empty() && smd.readings[0].value == 10000);
    smd = calculateSmd(L"4701");
    check("EA-12 SMD four digits", smd.error.empty() && smd.readings[0].value == 4700);
    smd = calculateSmd(L"4R7");
    check("EA-13 SMD decimal marking", smd.error.empty() && close(smd.readings[0].value, 4.7));
    smd = calculateSmd(L"R22");
    check("EA-14 SMD fractional marking", smd.error.empty() && close(smd.readings[0].value, .22));
    smd = calculateSmd(L"000");
    check("EA-15 zero ohm marking", smd.error.empty() && smd.readings[0].value == 0);
    check("EA-16 invalid SMD", !calculateSmd(L"1Q2").error.empty());
    reference("EA-17 EIA-96 68C", Mode::Eia96, {68, 4}, {49900});
    reference("EA-18 EIA-96 01Y", Mode::Eia96, {1, 0}, {1});
    reference("EA-19 EIA-96 96F", Mode::Eia96, {96, 7}, {97600000});
    rejected("EA-20 EIA-96 boundary", Mode::Eia96, {97, 2});
    reference("EA-21 tolerance and power", Mode::ResistorTolerance, {1000, 5, 5, .25},
              {950, 1050, .02631578947368421, 10.526315789473685});
    rejected("EA-22 tolerance boundary", Mode::ResistorTolerance, {1000, 100, 5, .25});
    reference("EA-23 pull resistor", Mode::PullResistor, {3.3, .001}, {3300, .0033});
    reference("EA-24 capacitor energy", Mode::CapacitorEnergy, {.0001, 12}, {.0012, .0072});
    reference("EA-25 capacitor zero voltage", Mode::CapacitorEnergy, {.0001, 0}, {0, 0});
    reference("EA-26 RC time and cutoff", Mode::RcTime, {1000, .0001}, {.1, 1.5915494309189535});
    reference("EA-27 RC charge discharge", Mode::RcCharge, {1000, .0001, 5, .1},
              {3.1606027941427883, 1.8393972058572117, .1});
    reference("EA-28 RC initial condition", Mode::RcCharge, {1000, .0001, 5, 0}, {0, 5, .1});
    reference("EA-29 capacitive reactance", Mode::CapacitiveReactance, {1000, 1e-6}, {159.15494309189535});
    rejected("EA-30 zero frequency", Mode::CapacitiveReactance, {0, 1e-6});
    reference("EA-31 inductive reactance", Mode::InductiveReactance, {1000, .01}, {62.83185307179586});
    reference("EA-32 RLC magnitude", Mode::Rlc, {100, 1000, .01, 1e-6},
              {62.83185307179586, 159.15494309189535, 138.84573335547688, 72.02237878205237});
    reference("EA-33 resonance", Mode::Resonance, {.01, 100e-9}, {5032.921210448703});
    reference("EA-34 wavelength", Mode::Wavelength, {100e6, 299792458}, {2.99792458, 1e-8});
    reference("EA-35 RMS input", Mode::Rms, {12, 0}, {12, 16.970562748477143, 33.941125496954286});
    reference("EA-36 peak input", Mode::Rms, {10, 1}, {7.0710678118654755, 10, 20});
    reference("EA-37 peak-to-peak input", Mode::Rms, {20, 2}, {7.0710678118654755, 10, 20});
    reference("EA-38 AC power", Mode::AcPower, {230, 2, 80}, {460, 368, 276});
    reference("EA-39 unity power factor", Mode::AcPower, {230, 2, 100}, {460, 460, 0});
    rejected("EA-40 invalid power factor", Mode::AcPower, {230, 2, 101});
    reference("EA-41 device dissipation", Mode::DiodePower, {.7, .1}, {.07});
    reference("EA-42 Zener resistor", Mode::Zener, {12, 5.1, .005, .01}, {460, .1035, .0255});
    rejected("EA-43 Zener supply", Mode::Zener, {5, 5.1, .005, .01});
    reference("EA-44 BJT base drive", Mode::Bjt, {3.3, .7, .1, 10}, {.01, 260});
    reference("EA-45 MOSFET gate power", Mode::MosfetGate, {20e-9, 100e3, 10}, {.002, 2e-7, .02});
    reference("EA-46 bridge peak", Mode::Bridge, {12, .7}, {15.570562748477142});
    rejected("EA-47 bridge insufficient input", Mode::Bridge, {.5, .7});
    reference("EA-48 regulator", Mode::Regulator, {12, 5, .1, 0}, {.7, .5});
    reference("EA-49 battery pack", Mode::BatteryPack, {3.7, 3, 2, 2}, {7.4, 6, 44.4});
    rejected("EA-50 fractional cell", Mode::BatteryPack, {3.7, 3, 1.5, 2});
    reference("EA-51 charge time", Mode::BatteryCharge, {2, .5, 80}, {5});
    reference("EA-52 capacity percentage", Mode::BatteryPercent, {1.5, 3}, {50});
    reference("EA-53 zero capacity", Mode::BatteryPercent, {0, 3}, {0});
    rejected("EA-54 excessive remaining capacity", Mode::BatteryPercent, {4, 3});
    reference("EA-55 PCB trace", Mode::TraceResistance, {17.2e-9, .1, .001, 35e-6, 1},
              {.04914285714285715, .04914285714285715, .04914285714285715});
    reference("EA-56 trace width", Mode::TraceWidth, {1, 10e6, 35e-6}, {.002857142857142857});
    check("EA-57 zero input enabled", parseInput(L"0", 1, true) == 0);
    rejected("EA-58 range overflow", Mode::RcTime, {1e308, 1e308});
    reference("EM-01 loaded divider", Mode::LoadedDivider, {12,1000,2000,2000},{1000,6,.003});
    rejected("EM-02 invalid load",Mode::LoadedDivider,{12,1000,2000,0});
    reference("EM-03 measured gain",Mode::BjtGain,{.1,.002},{50,.102});
    rejected("EM-04 zero base current",Mode::BjtGain,{.1,0});
    reference("EM-05 Shockley model",Mode::ShockleyDiode,{.6,1e-12,2,300},{.025851999786435535,1.0959083160312857e-7,6.575449896187714e-8});
    reference("EM-06 zero bias",Mode::ShockleyDiode,{0,1e-12,2,300},{.025851999786435535,0,0});
    rejected("EM-07 invalid ideality",Mode::ShockleyDiode,{.7,1e-12,.5,300});
    rejected("EM-08 extreme forward bias",Mode::ShockleyDiode,{1e308,1e-12,1,1});
    reference("EM-09 MOSFET losses",Mode::MosfetLoss,{.01,5,48,5,1e-7,100000},{.25,1.2,1.45});
    rejected("EM-10 transition period invalid",Mode::MosfetLoss,{.01,5,48,5,1,100000});
    reference("EM-11 full-wave ripple",Mode::RectifierRipple,{50,1,.5,.0022,.5},{100,2.2727272727272725,.01});
    reference("EM-12 half-wave ripple",Mode::RectifierRipple,{50,0,.5,.0022,.5},{50,4.545454545454545,.02});
    reference("EM-13 battery interpolation",Mode::BatteryCalibration,{3.7,3.5,20,3.9,80},{50});
    rejected("EM-14 out-of-calibration voltage",Mode::BatteryCalibration,{4.2,3.5,20,3.9,80});
    rejected("EM-15 reversed calibration",Mode::BatteryCalibration,{3.7,3.5,80,3.9,20});
    reference("EM-16 external PCB trace estimate",Mode::PcbThermalTrace,{2,10,35e-6,.001,0},{.0007814374629086283,2.391562199446125});
    reference("EM-17 internal PCB trace estimate",Mode::PcbThermalTrace,{2,10,35e-6,.001,1},{.0020328625490354203,1.1957810997230625});
    reference("EM-19 battery sag",Mode::BatterySag,{4.2,4,2},{.2,.1,.4});
    rejected("EM-20 rising voltage",Mode::BatterySag,{3,4,1});
    reference("EM-21 zero sag",Mode::BatterySag,{4,4,1},{0,0,0});
    reference("EM-22 current shunt",Mode::ShuntSense,{5,.05,20},{.01,.25,1});
    rejected("EM-23 zero current",Mode::ShuntSense,{0,.05,20});
    reference("EM-24 leakage",Mode::RailLeakage,{1.8,900},{.002,.0036});
    rejected("EM-25 zero resistance",Mode::RailLeakage,{1,0});
    rejected("EM-18 thermal range limit",Mode::PcbThermalTrace,{41,10,35e-6,.001,0});
    reference("EM-26 cable drop",Mode::CableLoss,{5,4.8,2},{.1,.4,9.6});
    reference("EM-27 ideal cable",Mode::CableLoss,{5,5,2},{0,0,10});
    rejected("EM-28 reversed readings",Mode::CableLoss,{5,6,2});
    rejected("EM-29 zero load",Mode::CableLoss,{5,4,0});
    bool defaults = true;
    for (size_t i = 8; i < static_cast<size_t>(Mode::Count); ++i) {
        auto mode = static_cast<Mode>(i);
        const auto &spec = calculator(mode);
        std::vector<Value> values;
        Result result;
        if (mode == Mode::Smd)
            result = calculateSmd(spec.fields[0].initial);
        else {
            for (const auto &field : spec.fields)
                values.push_back(field.choices.empty()
                                     ? parseInput(field.initial,
                                                  units(field.quantity).at(field.initialUnit).factor,
                                                  field.allowZero)
                                     : Value{std::stod(field.initial)});
            result = calculate(mode, values);
        }
        if (!result.error.empty()) {
            std::wcout << spec.title << L": " << result.error << L'\n';
            defaults = false;
        }
    }
    check("EA-59 every advanced default", defaults);
    const auto historyFile=std::filesystem::current_path()/"history-test"/"history.pth";
    std::filesystem::create_directories(historyFile.parent_path());
    std::vector<std::wstring> sample{L"5 V, 5 mA",L"4.7 kΩ ±5%"};
    phoneway_history::saveHistory(historyFile,sample);
    check("EH-01 history Unicode round trip",phoneway_history::loadHistory(historyFile)==sample);
    phoneway_history::saveHistory(historyFile,{L"Replacement"});
    check("EH-02 atomic replacement",phoneway_history::loadHistory(historyFile)==std::vector<std::wstring>{L"Replacement"});
    std::ofstream(historyFile,std::ios::binary|std::ios::trunc)<<"bad";
    bool rejectedHistory=false;
    try { (void)phoneway_history::loadHistory(historyFile); } catch(const std::exception&) { rejectedHistory=true; }
    check("EH-03 corrupted history rejected",rejectedHistory);
    std::filesystem::remove(historyFile);
    check("EH-04 missing history",phoneway_history::loadHistory(historyFile).empty());
    auto pdf=makePdfReport(L"PHONEWAY TECHNICAL INSTITUTE\r\nResistance 4.7 kΩ ± 5%\r\nCurrent 220 µA");
    check("ER-01 report PDF structure",pdf.starts_with("%PDF-1.4")&&pdf.ends_with("%%EOF\n")&&pdf.find("/DeviceGray")!=std::string::npos);
    auto imageStart=pdf.find("stream\n",pdf.find("/DeviceGray"))+7;
    auto imageEnd=pdf.find("\nendstream",imageStart);
    check("ER-02 PDF image contains visible report",imageEnd-imageStart==1240*1754&&
          std::count_if(pdf.begin()+imageStart,pdf.begin()+imageEnd,[](char c){return static_cast<unsigned char>(c)<100;})>100);
    std::wstring longReport=L"PHONEWAY TECHNICAL INSTITUTE\r\n";
    for(int i=0;i<80;++i)longReport+=L"Long report line "+std::to_wstring(i)+L" with enough text to wrap across the printed page.\r\n";
    auto longPdf=makePdfReport(longReport);
    check("ER-03 multi-page report PDF",longPdf.find("/Count 1 ")==std::string::npos&&longPdf.find("/Count ")!=std::string::npos);
    std::ofstream(std::filesystem::current_path()/"reference-report.pdf",std::ios::binary).write(pdf.data(),pdf.size());
    std::cout << passed << " passed, " << failed << " failed\n";
    return failed ? 1 : 0;
}

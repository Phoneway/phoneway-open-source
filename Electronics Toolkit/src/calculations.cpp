#include "calculations.h"
#include "advanced.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace toolkit {
namespace {

using Q = Quantity;
const std::vector<std::wstring> colors = {L"Black", L"Brown",  L"Red",  L"Orange", L"Yellow", L"Green",
                                          L"Blue",  L"Violet", L"Grey", L"White",  L"Gold",   L"Silver"};

std::vector<std::wstring> selectColors(std::initializer_list<size_t> indices) {
    std::vector<std::wstring> result;
    for (size_t index : indices)
        result.push_back(colors.at(index));
    return result;
}

const std::array<Calculator, 8> calculators = {
    {{L"Ohm's Law",
      L"Enter any two positive values. Leave the value you want to calculate blank.",
      {{L"Voltage", L"5", Q::Voltage},
       {L"Current", L"", Q::Current},
       {L"Resistance", L"1000", Q::Resistance}}},
     {L"Resistor Color Code",
      L"Read four bands from left to right. The separated band on the right is the tolerance band.",
      {{L"First digit", L"3", Q::Scalar, 0, selectColors({1, 2, 3, 4, 5, 6, 7, 8, 9})},
       {L"Second digit", L"7", Q::Scalar, 0, selectColors({0, 1, 2, 3, 4, 5, 6, 7, 8, 9})},
       {L"Multiplier", L"2", Q::Scalar, 0, colors},
       {L"Tolerance", L"6", Q::Scalar, 0, selectColors({1, 2, 5, 6, 7, 8, 10, 11})}}},
     {L"Voltage Divider",
      L"For an unloaded divider, R1 connects to the input and R2 to ground. Vout = Vin × R2 / (R1 + R2).",
      {{L"Input voltage", L"12", Q::Voltage},
       {L"R1", L"1000", Q::Resistance},
       {L"R2", L"2000", Q::Resistance}}},
     {L"LED Resistor",
      L"For one LED in series with a resistor. R = (supply voltage − forward voltage) / current in amps.",
      {{L"Supply voltage", L"5", Q::Voltage},
       {L"LED forward voltage", L"2", Q::Voltage},
       {L"LED current", L"10", Q::Current, 1}}},
     {L"Resistor Networks",
      L"Enter two to four positive resistances. Series adds resistances. Parallel adds their reciprocals.",
      {{L"R1", L"100", Q::Resistance},
       {L"R2", L"220", Q::Resistance},
       {L"R3 (optional)", L"", Q::Resistance},
       {L"R4 (optional)", L"", Q::Resistance}}},
     {L"Electrical Power",
      L"Enter exactly two positive values to obtain all four DC quantities using P = V × I and V = I × R.",
      {{L"Power", L"", Q::Power},
       {L"Voltage", L"12", Q::Voltage},
       {L"Current", L"2", Q::Current},
       {L"Resistance", L"", Q::Resistance}}},
     {L"Capacitor Networks",
      L"Enter two to four positive capacitances. Parallel adds capacitances. Series adds their reciprocals.",
      {{L"C1", L"100", Q::Capacitance, 2},
       {L"C2", L"220", Q::Capacitance, 2},
       {L"C3 (optional)", L"", Q::Capacitance, 2},
       {L"C4 (optional)", L"", Q::Capacitance, 2}}},
     {L"Battery Estimator",
      L"Estimate nominal stored energy and ideal runtime at constant load current. Actual battery "
      L"performance varies with conditions.",
      {{L"Nominal voltage", L"3.7", Q::Voltage},
       {L"Rated capacity", L"3000", Q::Capacity, 1},
       {L"Load current", L"500", Q::Current, 1}}}}};

Result error(std::wstring message) {
    return {{}, std::move(message)};
}

// Positive, finite normal results avoid presenting overflow or underflow as a measurement.
bool valid(double value) {
    return std::isfinite(value) && value >= std::numeric_limits<double>::min();
}

Result checked(std::vector<Reading> readings) {
    for (const auto &reading : readings) {
        if (!valid(reading.value))
            return error(L"Values out of range.");
    }
    return {std::move(readings), {}};
}

Result electrical(double v, double i, double r, bool powerFirst = false) {
    std::vector<Reading> readings = {{L"Voltage", v, Q::Voltage},
                                     {L"Current", i, Q::Current},
                                     {L"Resistance", r, Q::Resistance},
                                     {L"Power", v * i, Q::Power}};
    if (powerFirst)
        std::rotate(readings.begin(), readings.end() - 1, readings.end());
    return checked(std::move(readings));
}

Result networks(const std::vector<Value> &input, bool capacitor) {
    if (input.size() != 4 || !input[0] || !input[1])
        return error(L"Enter at least the first two positive values.");
    double smallest = *input[0];
    double sum = 0;
    for (const auto &value : input) {
        if (!value)
            continue;
        smallest = std::min(smallest, *value);
        sum += *value;
    }
    // Scaling keeps reciprocal sums finite for very large and small component values.
    double scaled = 0;
    for (const auto &value : input)
        if (value)
            scaled += smallest / *value;
    const double reciprocal = smallest / scaled;
    const Q quantity = capacitor ? Q::Capacitance : Q::Resistance;
    return checked({{L"Series", capacitor ? reciprocal : sum, quantity},
                    {L"Parallel", capacitor ? sum : reciprocal, quantity}});
}

Result power(const std::vector<Value> &input) {
    if (std::count_if(input.begin(), input.end(), [](Value v) { return v.has_value(); }) != 2)
        return error(L"Fill exactly two fields.");
    auto [p, v, i, r] = std::array<Value, 4>{input[0], input[1], input[2], input[3]};
    if (p) {
        if (v)
            i = *p / *v;
        else if (i)
            v = *p / *i;
        else {
            v = std::sqrt(*p) * std::sqrt(*r);
            i = std::sqrt(*p) / std::sqrt(*r);
        }
    } else if (v && r)
        i = *v / *r;
    else if (i && r)
        v = *i * *r;
    if (!r)
        r = *v / *i;
    return electrical(*v, *i, *r, true);
}

} // namespace

const Calculator &calculator(Mode mode) {
    const auto index = static_cast<size_t>(mode);
    return index < calculators.size() ? calculators.at(index) : advancedCalculator(mode);
}

const std::vector<Unit> &units(Quantity quantity) {
    static const std::array<std::vector<Unit>, 23> table = {
        {{{L"V", 1}, {L"mV", 1e-3}, {L"kV", 1e3}},
         {{L"A", 1}, {L"mA", 1e-3}, {L"µA", 1e-6}},
         {{L"Ω", 1}, {L"kΩ", 1e3}, {L"MΩ", 1e6}, {L"mΩ", 1e-3}},
         {{L"W", 1}, {L"mW", 1e-3}, {L"kW", 1e3}, {L"µW", 1e-6}},
         {{L"F", 1}, {L"mF", 1e-3}, {L"µF", 1e-6}, {L"nF", 1e-9}, {L"pF", 1e-12}},
         {{L"Ah", 1}, {L"mAh", 1e-3}},
         {{L"h", 1}, {L"min", 1.0 / 60.0}, {L"s", 1.0 / 3600.0}},
         {{L"Wh", 1}, {L"mWh", 1e-3}, {L"kWh", 1e3}},
         {{L"%", 1}},
         {{L"", 1}},
         {{L"Hz", 1}, {L"kHz", 1e3}, {L"MHz", 1e6}, {L"GHz", 1e9}},
         {{L"H", 1}, {L"mH", 1e-3}, {L"µH", 1e-6}, {L"nH", 1e-9}},
         {{L"C", 1}, {L"mC", 1e-3}, {L"µC", 1e-6}, {L"nC", 1e-9}},
         {{L"J", 1}, {L"mJ", 1e-3}, {L"µJ", 1e-6}, {L"kJ", 1e3}},
         {{L"s", 1}, {L"ms", 1e-3}, {L"µs", 1e-6}, {L"ns", 1e-9}},
         {{L"S", 1}, {L"mS", 1e-3}, {L"µS", 1e-6}},
         {{L"m", 1}, {L"cm", 1e-2}, {L"mm", 1e-3}, {L"µm", 1e-6}, {L"km", 1e3}},
         {{L"Ω·m", 1}, {L"nΩ·m", 1e-9}},
         {{L"m/s", 1}},
         {{L"VA", 1}, {L"kVA", 1e3}},
         {{L"var", 1}, {L"kvar", 1e3}},
         {{L"ppm/K", 1}},
         {{L"A/m²", 1}, {L"A/mm²", 1e6}}}};
    return table.at(static_cast<size_t>(quantity));
}

const std::array<unsigned long, 12> &bandColors() {
    static const std::array<unsigned long, 12> rgb = {0x101014, 0x854225, 0xe33b36, 0xf88427,
                                                      0xffe423, 0x169a55, 0x3266cc, 0x9226ba,
                                                      0x85878b, 0xffffff, 0xc69c37, 0xb3b9c5};
    return rgb;
}

Value parseInput(std::wstring_view input, double factor, bool allowZero) {
    const auto first = input.find_first_not_of(L" \t\r\n");
    if (first == std::wstring_view::npos)
        return std::nullopt;
    input = input.substr(first, input.find_last_not_of(L" \t\r\n") - first + 1);
    if (input.front() == L'+')
        input.remove_prefix(1);
    std::string ascii;
    for (wchar_t c : input) {
        if (c < 0 || c > 127)
            throw std::invalid_argument("Enter a valid decimal number.");
        ascii.push_back(static_cast<char>(c));
    }
    double value = 0;
    auto parsed =
        std::from_chars(ascii.data(), ascii.data() + ascii.size(), value, std::chars_format::general);
    if (parsed.ec == std::errc::result_out_of_range)
        throw std::out_of_range("Values out of range.");
    if (parsed.ec != std::errc{} || parsed.ptr != ascii.data() + ascii.size() || !std::isfinite(value))
        throw std::invalid_argument("Enter a valid decimal number.");
    if (allowZero && value == 0)
        return 0;
    if (value <= 0)
        throw std::invalid_argument("Enter positive values.");
    value *= factor;
    if (!valid(value))
        throw std::out_of_range("Values out of range.");
    return value;
}

Result calculate(Mode mode, const std::vector<Value> &input) {
    if (static_cast<size_t>(mode) >= 8)
        return calculateAdvanced(mode, input);
    if (input.size() != calculator(mode).fields.size())
        return error(L"Invalid number of inputs.");
    if (mode == Mode::Bands) {
        const size_t counts[] = {9, 10, 12, 8};
        for (size_t n = 0; n < input.size(); ++n) {
            if (!input[n] || !std::isfinite(*input[n]) || *input[n] < 0 || *input[n] >= counts[n] ||
                std::floor(*input[n]) != *input[n])
                return error(L"Select valid resistor bands.");
        }
        const int a = static_cast<int>(*input[0]) + 1;
        const int b = static_cast<int>(*input[1]);
        const int m = static_cast<int>(*input[2]);
        const double tolerances[] = {1, 2, .5, .25, .1, .05, 5, 10};
        return checked({{L"Resistance",
                         (10 * a + b) * std::pow(10.0, m == 10   ? -1
                                                       : m == 11 ? -2
                                                                 : m),
                         Q::Resistance},
                        {L"Tolerance (±)", tolerances[static_cast<size_t>(*input[3])], Q::Scalar}});
    }
    for (const auto &value : input) {
        if (value && !valid(*value))
            return error(*value <= 0 ? L"Enter positive values." : L"Values out of range.");
    }
    if (mode == Mode::Ohm) {
        if (std::count_if(input.begin(), input.end(), [](Value v) { return v.has_value(); }) != 2)
            return error(L"Fill exactly two fields.");
        auto v = input[0], i = input[1], r = input[2];
        if (!v)
            v = *i * *r;
        else if (!i)
            i = *v / *r;
        else
            r = *v / *i;
        return electrical(*v, *i, *r);
    }
    if (mode == Mode::Power)
        return power(input);
    if (mode == Mode::Resistors || mode == Mode::Capacitors)
        return networks(input, mode == Mode::Capacitors);
    if (std::any_of(input.begin(), input.end(), [](Value v) { return !v; }))
        return error(L"Enter positive values.");
    const double a = *input[0], b = *input[1], c = *input[2];
    if (mode == Mode::Divider) {
        const double divisor = std::max(b, c);
        // Keep the numerator's exponent separate so an extremely small ratio can
        // still produce a representable voltage when multiplied by a large input.
        int ea = 0, ec = 0, ed = 0;
        const double ma = std::frexp(a, &ea), mc = std::frexp(c, &ec), md = std::frexp(divisor, &ed);
        const double mantissa = (ma * mc / md) / (b / divisor + c / divisor);
        return checked({{L"Output voltage", std::ldexp(mantissa, ea + ec - ed), Q::Voltage}});
    }
    if (mode == Mode::Led) {
        if (a <= b)
            return error(L"Supply voltage must exceed the forward voltage.");
        return checked(
            {{L"Resistance", (a - b) / c, Q::Resistance}, {L"Resistor power", (a - b) * c, Q::Power}});
    }
    if (mode == Mode::Battery)
        return checked({{L"Nominal energy", a * b, Q::Energy},
                        {L"Ideal runtime", b / c, Q::Time},
                        {L"Load power", a * c, Q::Power}});
    return error(L"Unknown calculator.");
}

std::wstring formatReading(const Reading &reading) {
    const auto &options = units(reading.quantity);
    const Unit *selected = &options.front();
    for (const auto &option : options) {
        if (option.factor <= reading.value &&
            (selected->factor > reading.value || option.factor > selected->factor))
            selected = &option;
    }
    std::wostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(6) << reading.value / selected->factor;
    if (!selected->label.empty())
        stream << L" " << selected->label;
    return stream.str();
}

} // namespace toolkit

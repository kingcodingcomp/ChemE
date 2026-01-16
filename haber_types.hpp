// ═══════════════════════════════════════════════════════════════════════════════
// HABER-GENIUS 7.0: ADVANCED PROCESS CONTROL SYSTEM FOR AMMONIA SYNTHESIS
// ═══════════════════════════════════════════════════════════════════════════════
// 
// ████████████████████████████████████████████████████████████████████████████████
// ██                                                                            ██
// ██   ⚠️  WARNING: EDUCATIONAL AND RESEARCH USE ONLY ⚠️                         ██
// ██                                                                            ██
// ██   This software is provided for educational and research purposes.         ██
// ██   It has NOT been validated for use in real industrial processes.          ██
// ██   DO NOT use this code to control actual ammonia synthesis equipment.      ██
// ██                                                                            ██
// ██   Real process control systems require:                                    ██
// ██   • Formal safety certification (IEC 61508/61511)                         ██
// ██   • Validated process models against plant data                           ██
// ██   • Hardware-in-the-loop testing                                          ██
// ██   • Independent third-party verification                                  ██
// ██   • Regulatory approval                                                   ██
// ██                                                                            ██
// ████████████████████████████████████████████████████████████████████████████████
//
// File: haber_types.hpp
// Purpose: Core type definitions, constants, and interfaces
// ═══════════════════════════════════════════════════════════════════════════════

#ifndef HABER_TYPES_HPP
#define HABER_TYPES_HPP

#include <array>
#include <vector>
#include <string>
#include <chrono>
#include <cstdint>
#include <optional>
#include <variant>
#include <functional>
#include <limits>
#include <cmath>

namespace haber {

// ═══════════════════════════════════════════════════════════════════════════════
// PHYSICAL CONSTANTS
// ═══════════════════════════════════════════════════════════════════════════════

namespace constants {
    // Universal gas constant [J/(mol·K)]
    constexpr double R_GAS = 8.314462618;
    
    // Molecular weights [kg/mol]
    constexpr double MW_N2 = 0.028014;
    constexpr double MW_H2 = 0.002016;
    constexpr double MW_NH3 = 0.017031;
    constexpr double MW_AR = 0.039948;
    constexpr double MW_CH4 = 0.016043;
    
    // Critical properties
    struct CriticalProps {
        double Tc;  // Critical temperature [K]
        double Pc;  // Critical pressure [bar]
        double omega; // Acentric factor [-]
    };
    
    constexpr CriticalProps N2_CRIT  = {126.2, 33.9, 0.039};
    constexpr CriticalProps H2_CRIT  = {33.2, 13.0, -0.220};
    constexpr CriticalProps NH3_CRIT = {405.5, 113.5, 0.252};
    constexpr CriticalProps AR_CRIT  = {150.8, 48.7, 0.000};
    constexpr CriticalProps CH4_CRIT = {190.6, 46.0, 0.011};
    
    // Thermochemical data for ammonia synthesis
    // N2 + 3H2 ⇌ 2NH3
    constexpr double DH_RXN_298 = -45940.0;  // Standard enthalpy [J/mol NH3]
    constexpr double DS_RXN_298 = -99.35;    // Standard entropy [J/(mol·K)]
    
    // Binary interaction parameters for SRK EOS (kij matrix)
    // Order: N2, H2, NH3, Ar, CH4
    constexpr double KIJ[5][5] = {
        { 0.000,  0.000,  0.350,  0.000,  0.030},  // N2
        { 0.000,  0.000, -0.100,  0.000,  0.000},  // H2
        { 0.350, -0.100,  0.000,  0.000,  0.000},  // NH3
        { 0.000,  0.000,  0.000,  0.000,  0.020},  // Ar
        { 0.030,  0.000,  0.000,  0.020,  0.000}   // CH4
    };
}

// ═══════════════════════════════════════════════════════════════════════════════
// ALARM AND STATUS ENUMERATIONS
// ═══════════════════════════════════════════════════════════════════════════════

enum class AlarmPriority : uint8_t {
    DIAGNOSTIC = 0,    // Information only
    LOW = 1,           // Advisory
    MEDIUM = 2,        // Abnormal situation
    HIGH = 3,          // Requires prompt action
    CRITICAL = 4       // Emergency - immediate action required
};

enum class AlarmState : uint8_t {
    NORMAL = 0,
    UNACKNOWLEDGED = 1,
    ACKNOWLEDGED = 2,
    SUPPRESSED = 3,
    OUT_OF_SERVICE = 4
};

enum class ControllerMode : uint8_t {
    MANUAL = 0,        // Operator direct control
    AUTO = 1,          // Regulatory control active
    CASCADE = 2,       // Setpoint from upper layer
    REMOTE = 3,        // Setpoint from APC/MPC
    LOCAL = 4          // Field override
};

enum class SystemState : uint8_t {
    SHUTDOWN = 0,
    STARTUP_PHASE1 = 1,   // Purge and pressurization
    STARTUP_PHASE2 = 2,   // Heating
    STARTUP_PHASE3 = 3,   // Catalyst reduction
    NORMAL_OPERATION = 4,
    TURNDOWN = 5,
    EMERGENCY_SHUTDOWN = 6,
    MAINTENANCE = 7
};

enum class SafetyState : uint8_t {
    SAFE = 0,
    PROCESS_ALARM = 1,
    SAFETY_ALARM = 2,
    TRIP_PENDING = 3,
    TRIPPED = 4
};

// ═══════════════════════════════════════════════════════════════════════════════
// PROCESS MEASUREMENTS AND SETPOINTS
// ═══════════════════════════════════════════════════════════════════════════════

// Quality status for measurements (ISA-95 inspired)
struct MeasurementQuality {
    bool valid : 1;
    bool frozen : 1;
    bool substituted : 1;
    bool limited : 1;
    bool sensor_fault : 1;
    bool out_of_range : 1;
    bool rate_alarm : 1;
    bool maintenance : 1;
    
    MeasurementQuality() : valid(true), frozen(false), substituted(false),
        limited(false), sensor_fault(false), out_of_range(false),
        rate_alarm(false), maintenance(false) {}
    
    bool good() const { return valid && !frozen && !sensor_fault; }
};

// Generic process variable with engineering units and quality
template<typename T = double>
struct ProcessVariable {
    T value;
    T raw_value;
    std::string tag;
    std::string units;
    std::string description;
    MeasurementQuality quality;
    std::chrono::system_clock::time_point timestamp;
    
    // Alarm limits
    T alarm_hihi;
    T alarm_hi;
    T alarm_lo;
    T alarm_lolo;
    
    // Physical limits
    T range_min;
    T range_max;
    
    // Rate of change limits
    T roc_limit;  // Maximum rate of change per second
    
    ProcessVariable() : value(0), raw_value(0), 
        alarm_hihi(std::numeric_limits<T>::max()),
        alarm_hi(std::numeric_limits<T>::max()),
        alarm_lo(std::numeric_limits<T>::lowest()),
        alarm_lolo(std::numeric_limits<T>::lowest()),
        range_min(std::numeric_limits<T>::lowest()),
        range_max(std::numeric_limits<T>::max()),
        roc_limit(std::numeric_limits<T>::max()) {}
};

// ═══════════════════════════════════════════════════════════════════════════════
// COMPOSITION AND STREAM DEFINITIONS
// ═══════════════════════════════════════════════════════════════════════════════

// Component indices
enum class Component : uint8_t {
    N2 = 0,
    H2 = 1,
    NH3 = 2,
    AR = 3,
    CH4 = 4,
    NUM_COMPONENTS = 5
};

// Molar composition vector
struct Composition {
    std::array<double, 5> y;  // Mole fractions [-]
    
    Composition() : y{0.25, 0.75, 0.0, 0.0, 0.0} {}
    
    double& operator[](Component c) { return y[static_cast<size_t>(c)]; }
    const double& operator[](Component c) const { return y[static_cast<size_t>(c)]; }
    
    void normalize() {
        double sum = 0.0;
        for (double yi : y) sum += yi;
        if (sum > 1e-10) {
            for (double& yi : y) yi /= sum;
        }
    }
    
    bool valid() const {
        double sum = 0.0;
        for (double yi : y) {
            if (yi < 0.0 || yi > 1.0 || !std::isfinite(yi)) return false;
            sum += yi;
        }
        return std::abs(sum - 1.0) < 0.01;
    }
    
    double molecular_weight() const {
        return y[0] * constants::MW_N2 + y[1] * constants::MW_H2 +
               y[2] * constants::MW_NH3 + y[3] * constants::MW_AR +
               y[4] * constants::MW_CH4;
    }
};

// Process stream with full thermodynamic state
struct Stream {
    double T;           // Temperature [K]
    double P;           // Pressure [bar]
    double F;           // Molar flow [mol/s]
    Composition comp;   // Composition
    
    // Derived properties (calculated by thermodynamics module)
    double H;           // Molar enthalpy [J/mol]
    double S;           // Molar entropy [J/(mol·K)]
    double rho;         // Molar density [mol/m³]
    double Z;           // Compressibility factor [-]
    double Cp;          // Heat capacity [J/(mol·K)]
    double viscosity;   // Dynamic viscosity [Pa·s]
    double k_thermal;   // Thermal conductivity [W/(m·K)]
    
    Stream() : T(298.15), P(1.0), F(0.0), H(0.0), S(0.0), 
               rho(40.0), Z(1.0), Cp(29.0), viscosity(1e-5), k_thermal(0.025) {}
    
    // Mass flow rate [kg/s]
    double mass_flow() const { return F * comp.molecular_weight(); }
    
    // Volumetric flow rate at actual conditions [m³/s]
    double volumetric_flow() const { return F / (rho + 1e-10); }
};

// ═══════════════════════════════════════════════════════════════════════════════
// CONTROL ACTIONS
// ═══════════════════════════════════════════════════════════════════════════════

// Individual valve/controller setpoint
struct ControlOutput {
    std::string tag;
    double value;
    double min_limit;
    double max_limit;
    double rate_limit;     // Max change per second
    bool enabled;
    ControllerMode mode;
    
    ControlOutput() : value(0), min_limit(0), max_limit(100), 
                      rate_limit(10), enabled(true), mode(ControllerMode::AUTO) {}
    
    void clamp() {
        value = std::clamp(value, min_limit, max_limit);
    }
};

// Complete MPC control action set
struct ControlAction {
    // Reactor temperature setpoints [K]
    std::array<double, 4> bed_inlet_temps;  // Up to 4 beds
    
    // Pressure setpoint [bar]
    double pressure_sp;
    
    // Flow setpoints
    double syngas_flow_sp;    // Fresh feed [mol/s]
    double recycle_ratio_sp;  // Recycle/fresh ratio [-]
    double purge_fraction_sp; // Purge/recycle ratio [-]
    
    // Ammonia separator
    double separator_temp_sp; // [K]
    
    // Quench flows between beds [mol/s]
    std::array<double, 3> quench_flows;
    
    // Timestamps
    std::chrono::system_clock::time_point generated_at;
    std::chrono::system_clock::time_point apply_at;
    uint64_t sequence_number;
    
    // Validation
    bool validated;
    bool safety_approved;
    
    ControlAction() : bed_inlet_temps{693, 683, 673, 663},
                      pressure_sp(200.0), syngas_flow_sp(5000.0),
                      recycle_ratio_sp(4.5), purge_fraction_sp(0.03),
                      separator_temp_sp(263.0), quench_flows{0, 0, 0},
                      sequence_number(0), validated(false), safety_approved(false) {}
};

// ═══════════════════════════════════════════════════════════════════════════════
// CATALYST STATE
// ═══════════════════════════════════════════════════════════════════════════════

struct CatalystBed {
    double activity;              // Relative activity [0-1]
    double age_hours;             // Operating hours
    double temperature_max_seen;  // Historical max temperature [K]
    double sulfur_exposure;       // Cumulative H2S exposure [ppm·hr]
    double oxygen_exposure;       // Cumulative O2 exposure [ppm·hr]
    double water_exposure;        // Cumulative H2O exposure [ppm·hr]
    
    // Physical properties
    double mass_kg;               // Catalyst mass [kg]
    double void_fraction;         // Bed void fraction [-]
    double particle_diameter;     // Average particle size [m]
    double bed_length;            // Bed length [m]
    double bed_diameter;          // Bed diameter [m]
    
    // Remaining useful life estimate
    struct RULEstimate {
        double mean_days;
        double p10_days;   // 10th percentile
        double p90_days;   // 90th percentile
        double confidence; // Estimate confidence [0-1]
    } rul;
    
    CatalystBed() : activity(1.0), age_hours(0), temperature_max_seen(298),
                    sulfur_exposure(0), oxygen_exposure(0), water_exposure(0),
                    mass_kg(40000), void_fraction(0.4), particle_diameter(0.006),
                    bed_length(3.0), bed_diameter(3.0) {}
};

// ═══════════════════════════════════════════════════════════════════════════════
// EQUIPMENT STATE
// ═══════════════════════════════════════════════════════════════════════════════

struct CompressorState {
    double speed_rpm;
    double suction_pressure;
    double discharge_pressure;
    double flow_actual;
    double efficiency;
    double power_kW;
    double surge_margin;          // Distance from surge [%]
    double operating_hours;
    bool in_service;
    bool surge_alarm;
    
    CompressorState() : speed_rpm(0), suction_pressure(1), discharge_pressure(1),
                        flow_actual(0), efficiency(0.75), power_kW(0),
                        surge_margin(100), operating_hours(0), in_service(false),
                        surge_alarm(false) {}
};

struct HeatExchangerState {
    double duty_kW;               // Heat transfer rate
    double ua_coefficient;        // Overall heat transfer coefficient
    double fouling_factor;        // Fouling resistance [m²·K/W]
    double effectiveness;         // Thermal effectiveness [-]
    double pressure_drop_hot;     // Hot side ΔP [bar]
    double pressure_drop_cold;    // Cold side ΔP [bar]
    double operating_hours;
    
    HeatExchangerState() : duty_kW(0), ua_coefficient(100000), fouling_factor(0),
                           effectiveness(0.85), pressure_drop_hot(0.5),
                           pressure_drop_cold(0.5), operating_hours(0) {}
};

struct SeparatorState {
    double temperature;
    double pressure;
    double level_percent;
    double liquid_flow_out;
    double vapor_flow_out;
    double separation_efficiency;
    
    SeparatorState() : temperature(263), pressure(200), level_percent(50),
                       liquid_flow_out(0), vapor_flow_out(0), separation_efficiency(0.98) {}
};

// ═══════════════════════════════════════════════════════════════════════════════
// MARKET AND ECONOMIC DATA
// ═══════════════════════════════════════════════════════════════════════════════

struct MarketData {
    double ammonia_price;         // [$/tonne]
    double natural_gas_price;     // [$/MMBtu]
    double electricity_price;     // [$/kWh]
    double hydrogen_price;        // [$/kg] - for green H2 scenarios
    double carbon_price;          // [$/tonne CO2]
    double water_price;           // [$/m³]
    
    // Forward prices for look-ahead optimization
    std::vector<double> electricity_forecast_24h;  // Hourly prices
    std::vector<double> ammonia_forecast_7d;       // Daily prices
    
    // Demand constraints
    double min_production_rate;   // [tonne/hr]
    double max_production_rate;   // [tonne/hr]
    double contracted_delivery;   // [tonne/day]
    
    MarketData() : ammonia_price(600), natural_gas_price(4.0),
                   electricity_price(0.08), hydrogen_price(2.5),
                   carbon_price(50), water_price(1.0),
                   min_production_rate(0), max_production_rate(1000),
                   contracted_delivery(0) {
        electricity_forecast_24h.resize(24, 0.08);
        ammonia_forecast_7d.resize(7, 600);
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// COMPLETE PLANT STATE
// ═══════════════════════════════════════════════════════════════════════════════

struct PlantState {
    // System status
    SystemState system_state;
    SafetyState safety_state;
    std::chrono::system_clock::time_point timestamp;
    uint64_t scan_number;
    
    // Process streams at key points
    Stream fresh_feed;            // From synthesis gas preparation
    Stream recycle_feed;          // From recycle compressor
    Stream reactor_inlet;         // Combined feed to reactor
    Stream reactor_outlet;        // From final catalyst bed
    Stream separator_vapor;       // Vapor from ammonia separator
    Stream separator_liquid;      // Liquid ammonia product
    Stream purge_stream;          // To purge gas recovery
    
    // Individual bed states
    std::array<CatalystBed, 4> catalyst_beds;
    int num_beds;
    
    // Equipment states
    CompressorState syngas_compressor;
    CompressorState recycle_compressor;
    std::array<HeatExchangerState, 6> heat_exchangers;
    SeparatorState ammonia_separator;
    
    // Key process variables (with quality and alarms)
    ProcessVariable<double> reactor_inlet_temp;
    ProcessVariable<double> reactor_outlet_temp;
    ProcessVariable<double> reactor_pressure;
    ProcessVariable<double> loop_flow;
    ProcessVariable<double> conversion;
    ProcessVariable<double> production_rate;  // [tonne/hr]
    
    // Economic metrics
    double current_profit_rate;   // [$/hr]
    double cumulative_profit;     // [$] since startup
    double specific_energy;       // [GJ/tonne NH3]
    double carbon_intensity;      // [kg CO2/kg NH3]
    
    PlantState() : system_state(SystemState::SHUTDOWN),
                   safety_state(SafetyState::SAFE),
                   scan_number(0), num_beds(3),
                   current_profit_rate(0), cumulative_profit(0),
                   specific_energy(28), carbon_intensity(1.8) {}
};

// ═══════════════════════════════════════════════════════════════════════════════
// INTERFACE DEFINITIONS
// ═══════════════════════════════════════════════════════════════════════════════

// Abstract interface for communication with DCS/PLC
class IProcessIO {
public:
    virtual ~IProcessIO() = default;
    
    // Read process values
    virtual bool read_analog(const std::string& tag, double& value, MeasurementQuality& quality) = 0;
    virtual bool read_digital(const std::string& tag, bool& value) = 0;
    
    // Write control outputs
    virtual bool write_analog(const std::string& tag, double value) = 0;
    virtual bool write_digital(const std::string& tag, bool value) = 0;
    
    // Bulk operations
    virtual bool read_all(PlantState& state) = 0;
    virtual bool write_all(const ControlAction& action) = 0;
    
    // Connection management
    virtual bool connect() = 0;
    virtual bool disconnect() = 0;
    virtual bool is_connected() const = 0;
    virtual std::string get_status() const = 0;
};

// Abstract interface for historian
class IHistorian {
public:
    virtual ~IHistorian() = default;
    
    virtual bool log_state(const PlantState& state) = 0;
    virtual bool log_action(const ControlAction& action) = 0;
    virtual bool log_alarm(const std::string& tag, AlarmPriority priority, 
                          const std::string& message) = 0;
    virtual bool log_event(const std::string& source, const std::string& message) = 0;
    
    virtual std::vector<PlantState> query_history(
        std::chrono::system_clock::time_point start,
        std::chrono::system_clock::time_point end) = 0;
};

// Abstract interface for safety system
class ISafetySystem {
public:
    virtual ~ISafetySystem() = default;
    
    virtual SafetyState get_state() const = 0;
    virtual bool validate_action(const ControlAction& action, const PlantState& state) = 0;
    virtual bool request_permission(const ControlAction& action) = 0;
    virtual void report_hazard(const std::string& source, const std::string& description,
                              AlarmPriority priority) = 0;
    virtual bool initiate_shutdown(const std::string& reason) = 0;
};

// Callback types
using StateUpdateCallback = std::function<void(const PlantState&)>;
using AlarmCallback = std::function<void(const std::string&, AlarmPriority, const std::string&)>;
using ActionCallback = std::function<void(const ControlAction&)>;

} // namespace haber

#endif // HABER_TYPES_HPP

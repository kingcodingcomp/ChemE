// ═══════════════════════════════════════════════════════════════════════════════
// HABER-GENIUS 7.0: SAFETY SYSTEM MODULE
// ═══════════════════════════════════════════════════════════════════════════════
// 
// ████████████████████████████████████████████████████████████████████████████████
// ██  CRITICAL NOTICE: This module provides a FRAMEWORK for safety validation   ██
// ██  It does NOT constitute a certified Safety Instrumented System (SIS)       ██
// ██  Real SIL-rated systems require hardware redundancy, certified logic       ██
// ██  solvers, and independent verification per IEC 61508/61511                 ██
// ████████████████████████████████████████████████████████████████████████████████
//
// This module implements:
// - Hazard identification and risk assessment framework
// - Operating envelope validation
// - Monte Carlo safety margin estimation
// - Nelson curve hydrogen attack prediction
// - Runaway reaction detection
//
// File: safety.hpp
// ═══════════════════════════════════════════════════════════════════════════════

#ifndef HABER_SAFETY_HPP
#define HABER_SAFETY_HPP

#include "haber_types.hpp"
#include "thermodynamics.hpp"
#include "kinetics.hpp"
#include <vector>
#include <random>
#include <atomic>
#include <mutex>

namespace haber {
namespace safety {

// ═══════════════════════════════════════════════════════════════════════════════
// HAZARD DEFINITIONS
// ═══════════════════════════════════════════════════════════════════════════════

enum class HazardType {
    THERMAL_RUNAWAY,           // Uncontrolled temperature rise
    HYDROGEN_ATTACK,           // High-temperature hydrogen damage to steel
    OVERPRESSURE,              // Pressure exceeds design limits
    UNDERPRESSURE,             // Pressure below safe minimum
    HIGH_TEMPERATURE,          // Temperature exceeds material limits
    LOW_TEMPERATURE,           // Brittle fracture risk
    COMPOSITION_UPSET,         // Dangerous composition (high NH3, low H2:N2)
    CATALYST_OVERTEMPERATURE,  // Catalyst sintering risk
    COMPRESSOR_SURGE,          // Compressor operating instability
    LOSS_OF_COOLING,           // Separator refrigeration failure
    TOXIC_RELEASE              // Ammonia release potential
};

struct HazardDefinition {
    HazardType type;
    std::string description;
    AlarmPriority severity;
    double trip_setpoint;
    double alarm_setpoint;
    std::string mitigation;
};

// ═══════════════════════════════════════════════════════════════════════════════
// OPERATING ENVELOPE
// ═══════════════════════════════════════════════════════════════════════════════

struct OperatingEnvelope {
    // Temperature limits [K]
    double T_min_brittle = 233.15;      // -40°C - brittle fracture
    double T_min_operation = 623.15;    // 350°C - minimum for reaction
    double T_max_catalyst = 773.15;     // 500°C - sintering onset
    double T_max_material = 793.15;     // 520°C - material limit
    double T_max_absolute = 823.15;     // 550°C - emergency shutdown
    
    // Pressure limits [bar]
    double P_min = 80.0;                // Minimum for efficient operation
    double P_max_operating = 250.0;     // Normal maximum
    double P_max_design = 280.0;        // Design pressure
    double P_relief = 300.0;            // Relief valve setting
    
    // Composition limits
    double H2_N2_ratio_min = 2.0;       // Minimum stoichiometric ratio
    double H2_N2_ratio_max = 4.0;       // Maximum before inefficiency
    double inerts_max = 0.15;           // Maximum inert fraction
    double NH3_max = 0.25;              // Maximum ammonia at reactor inlet
    
    // Rate of change limits
    double dT_dt_max = 50.0;            // K/hour - maximum heating rate
    double dP_dt_max = 10.0;            // bar/hour - maximum pressurization
    
    bool check_temperature(double T) const {
        return T >= T_min_brittle && T <= T_max_absolute;
    }
    
    bool check_pressure(double P) const {
        return P >= P_min * 0.5 && P <= P_max_design;
    }
    
    bool check_composition(const Composition& comp) const {
        double ratio = comp.y[1] / (comp.y[0] + 1e-10);
        double inerts = comp.y[3] + comp.y[4];
        return ratio >= H2_N2_ratio_min && ratio <= H2_N2_ratio_max &&
               inerts <= inerts_max && comp.y[2] <= NH3_max;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// NELSON CURVE FOR HYDROGEN ATTACK
// ═══════════════════════════════════════════════════════════════════════════════

class NelsonCurveChecker {
public:
    // Check if operating conditions are safe from hydrogen attack
    // Based on API 941 Nelson curves for carbon steel and Cr-Mo steels
    
    enum class SteelType {
        CARBON_STEEL,
        HALF_MO,          // 0.5Mo
        ONE_CR_HALF_MO,   // 1Cr-0.5Mo
        TWO_CR_ONE_MO,    // 2.25Cr-1Mo
        THREE_CR_ONE_MO   // 3Cr-1Mo
    };
    
    struct NelsonResult {
        bool safe;
        double temperature_margin;  // Degrees below limit [K]
        double pressure_margin;     // Bar below limit
        std::string recommendation;
    };
    
    static NelsonResult check(double T, double P_H2, SteelType steel = SteelType::TWO_CR_ONE_MO) {
        NelsonResult result;
        
        // Nelson curve temperature limit as function of hydrogen partial pressure
        // T_limit = T0 - k * log10(P_H2)
        // Coefficients for 2.25Cr-1Mo (most common for ammonia synthesis)
        double T0, k;
        switch (steel) {
            case SteelType::CARBON_STEEL:
                T0 = 573.15; k = 50.0; break;  // Very conservative
            case SteelType::HALF_MO:
                T0 = 623.15; k = 45.0; break;
            case SteelType::ONE_CR_HALF_MO:
                T0 = 673.15; k = 40.0; break;
            case SteelType::TWO_CR_ONE_MO:
                T0 = 773.15; k = 35.0; break;  // Standard for converters
            case SteelType::THREE_CR_ONE_MO:
                T0 = 823.15; k = 30.0; break;
            default:
                T0 = 673.15; k = 40.0;
        }
        
        // Calculate temperature limit
        double T_limit = T0 - k * std::log10(std::max(P_H2, 1.0));
        
        result.temperature_margin = T_limit - T;
        result.safe = T < T_limit;
        
        if (result.safe) {
            if (result.temperature_margin > 50.0) {
                result.recommendation = "Operating well within Nelson curve limits";
            } else {
                result.recommendation = "Operating near Nelson curve limits - monitor closely";
            }
        } else {
            result.recommendation = "DANGER: Operating above Nelson curve - risk of hydrogen attack";
        }
        
        // Calculate pressure margin at current temperature
        double P_limit = std::pow(10.0, (T0 - T) / k);
        result.pressure_margin = P_limit - P_H2;
        
        return result;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// RUNAWAY DETECTION
// ═══════════════════════════════════════════════════════════════════════════════

class RunawayDetector {
private:
    kinetics::TemkinPyzhevKinetics kinetics_;
    
public:
    struct RunawayAnalysis {
        bool runaway_risk;
        double parametric_sensitivity;  // dT_exit / dT_inlet
        double heat_generation_rate;    // kW
        double heat_removal_capacity;   // kW
        double thermal_margin;          // Heat removal - generation [kW]
        double projected_temperature;   // Where T would go without control
        std::string status;
    };
    
    RunawayAnalysis analyze(
        const PlantState& state,
        const ControlAction& action,
        double catalyst_activity)
    {
        RunawayAnalysis result;
        
        // Calculate current reaction rate and heat generation
        auto rate = kinetics_.calculate_rate(
            state.reactor_inlet.T,
            state.reactor_inlet.P,
            state.reactor_inlet.comp,
            catalyst_activity,
            0.006);  // Typical particle diameter
        
        // Estimate heat generation
        double cat_volume = 100.0;  // m³ - typical
        double heat_gen = std::abs(kinetics::ReactionHeat::heat_generation_rate(
            rate.rate, state.reactor_inlet.T)) * cat_volume;
        result.heat_generation_rate = heat_gen / 1000.0;  // kW
        
        // Estimate heat removal capacity (from feed enthalpy change)
        double mass_flow = state.reactor_inlet.F * state.reactor_inlet.comp.molecular_weight();
        double Cp = 35.0;  // J/(mol·K) approximate
        double cooling_capacity = mass_flow * Cp * 100.0;  // Assume 100K max rise
        result.heat_removal_capacity = cooling_capacity / 1000.0;  // kW
        
        result.thermal_margin = result.heat_removal_capacity - result.heat_generation_rate;
        
        // Parametric sensitivity (simplified)
        // High sensitivity means small input changes cause large output changes
        double approach_to_eq = rate.approach_to_eq;
        result.parametric_sensitivity = 1.0 + 5.0 * (1.0 - approach_to_eq);
        
        // Project temperature trajectory
        double dT_adiabatic = result.heat_generation_rate * 1000.0 / 
                             (mass_flow * Cp + 1e-10);
        result.projected_temperature = state.reactor_inlet.T + dT_adiabatic;
        
        // Runaway detection
        result.runaway_risk = (result.thermal_margin < 0) || 
                             (result.parametric_sensitivity > 3.0) ||
                             (result.projected_temperature > 800.0);
        
        if (result.runaway_risk) {
            result.status = "WARNING: Potential thermal runaway conditions detected";
        } else if (result.thermal_margin < result.heat_generation_rate * 0.2) {
            result.status = "CAUTION: Operating with limited thermal margin";
        } else {
            result.status = "Normal operation - adequate thermal margin";
        }
        
        return result;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// MONTE CARLO SAFETY VALIDATOR
// ═══════════════════════════════════════════════════════════════════════════════

class MonteCarloSafetyValidator {
private:
    struct UncertaintyParams {
        double T_stddev = 5.0;          // Temperature measurement uncertainty [K]
        double P_stddev = 2.0;          // Pressure measurement uncertainty [bar]
        double composition_stddev = 0.01;  // Composition analysis uncertainty
        double catalyst_activity_stddev = 0.05;  // Activity estimation uncertainty
    };
    
    UncertaintyParams uncertainty_;
    OperatingEnvelope envelope_;
    
public:
    struct ValidationResult {
        bool safe;
        double probability_of_violation;
        double confidence;
        std::vector<std::string> violation_types;
        int samples_evaluated;
        int samples_violated;
        
        // Specific risk probabilities
        double P_thermal_runaway;
        double P_hydrogen_attack;
        double P_overpressure;
        double P_composition_upset;
    };
    
    ValidationResult validate(
        const PlantState& state,
        const ControlAction& action,
        int n_samples = 10000,
        double risk_tolerance = 1e-4)
    {
        ValidationResult result;
        result.samples_evaluated = n_samples;
        result.samples_violated = 0;
        
        std::atomic<int> thermal_violations{0};
        std::atomic<int> hydrogen_violations{0};
        std::atomic<int> pressure_violations{0};
        std::atomic<int> composition_violations{0};
        
        #pragma omp parallel
        {
            std::mt19937 rng(std::random_device{}() + omp_get_thread_num());
            std::normal_distribution<> T_noise(0, uncertainty_.T_stddev);
            std::normal_distribution<> P_noise(0, uncertainty_.P_stddev);
            std::normal_distribution<> comp_noise(0, uncertainty_.composition_stddev);
            
            #pragma omp for reduction(+:result.samples_violated)
            for (int i = 0; i < n_samples; ++i) {
                bool sample_violated = false;
                
                // Perturbed conditions
                double T_sample = action.bed_inlet_temps[0] + T_noise(rng);
                double P_sample = action.pressure_sp + P_noise(rng);
                
                Composition comp_sample = state.reactor_inlet.comp;
                for (int c = 0; c < 5; ++c) {
                    comp_sample.y[c] += comp_noise(rng);
                    comp_sample.y[c] = std::max(0.0, comp_sample.y[c]);
                }
                comp_sample.normalize();
                
                // Check thermal limits
                if (T_sample > envelope_.T_max_material) {
                    thermal_violations++;
                    sample_violated = true;
                }
                
                // Check hydrogen attack (Nelson curve)
                double P_H2 = P_sample * comp_sample.y[1];
                auto nelson = NelsonCurveChecker::check(T_sample, P_H2);
                if (!nelson.safe) {
                    hydrogen_violations++;
                    sample_violated = true;
                }
                
                // Check pressure
                if (P_sample > envelope_.P_max_design) {
                    pressure_violations++;
                    sample_violated = true;
                }
                
                // Check composition
                if (!envelope_.check_composition(comp_sample)) {
                    composition_violations++;
                    sample_violated = true;
                }
                
                if (sample_violated) {
                    result.samples_violated++;
                }
            }
        }
        
        // Calculate probabilities
        result.probability_of_violation = double(result.samples_violated) / n_samples;
        result.P_thermal_runaway = double(thermal_violations) / n_samples;
        result.P_hydrogen_attack = double(hydrogen_violations) / n_samples;
        result.P_overpressure = double(pressure_violations) / n_samples;
        result.P_composition_upset = double(composition_violations) / n_samples;
        
        // Determine safety
        result.safe = result.probability_of_violation <= risk_tolerance;
        
        // Confidence based on sample size (Wilson score interval)
        double z = 3.0;  // 99.7% confidence
        double p = result.probability_of_violation;
        double n = n_samples;
        result.confidence = 1.0 - z * std::sqrt(p * (1-p) / n);
        
        // Identify violation types
        if (result.P_thermal_runaway > risk_tolerance) {
            result.violation_types.push_back("Thermal runaway risk");
        }
        if (result.P_hydrogen_attack > risk_tolerance) {
            result.violation_types.push_back("Hydrogen attack risk");
        }
        if (result.P_overpressure > risk_tolerance) {
            result.violation_types.push_back("Overpressure risk");
        }
        if (result.P_composition_upset > risk_tolerance) {
            result.violation_types.push_back("Composition upset risk");
        }
        
        return result;
    }
    
    void set_uncertainty(const UncertaintyParams& params) {
        uncertainty_ = params;
    }
    
    void set_envelope(const OperatingEnvelope& env) {
        envelope_ = env;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// SAFETY INTERLOCK LOGIC
// ═══════════════════════════════════════════════════════════════════════════════

class SafetyInterlockSystem {
public:
    struct InterlockStatus {
        bool all_clear;
        std::vector<std::string> active_interlocks;
        std::vector<std::string> bypassed_interlocks;
        SafetyState overall_state;
    };
    
    struct Interlock {
        std::string tag;
        std::string description;
        std::function<bool(const PlantState&)> condition;
        std::function<void()> action;
        bool enabled;
        bool bypassed;
        AlarmPriority priority;
    };
    
private:
    std::vector<Interlock> interlocks_;
    std::mutex mtx_;
    
public:
    SafetyInterlockSystem() {
        initialize_default_interlocks();
    }
    
    void initialize_default_interlocks() {
        // High-high temperature shutdown
        interlocks_.push_back({
            "TAHH-101",
            "Reactor inlet temperature high-high",
            [](const PlantState& s) { return s.reactor_inlet_temp.value > 793.15; },
            []() { /* Initiate emergency shutdown */ },
            true, false, AlarmPriority::CRITICAL
        });
        
        // High-high pressure shutdown
        interlocks_.push_back({
            "PAHH-101",
            "Synthesis loop pressure high-high",
            [](const PlantState& s) { return s.reactor_pressure.value > 280.0; },
            []() { /* Open relief, reduce feed */ },
            true, false, AlarmPriority::CRITICAL
        });
        
        // Low-low pressure (loss of containment)
        interlocks_.push_back({
            "PALL-101",
            "Synthesis loop pressure low-low",
            [](const PlantState& s) { return s.reactor_pressure.value < 50.0; },
            []() { /* Emergency isolation */ },
            true, false, AlarmPriority::CRITICAL
        });
        
        // Compressor surge protection
        interlocks_.push_back({
            "SAH-201",
            "Recycle compressor surge detected",
            [](const PlantState& s) { return s.recycle_compressor.surge_alarm; },
            []() { /* Open antisurge valve */ },
            true, false, AlarmPriority::HIGH
        });
    }
    
    InterlockStatus evaluate(const PlantState& state) {
        std::lock_guard<std::mutex> lock(mtx_);
        
        InterlockStatus status;
        status.all_clear = true;
        status.overall_state = SafetyState::SAFE;
        
        for (const auto& interlock : interlocks_) {
            if (!interlock.enabled) continue;
            
            if (interlock.bypassed) {
                status.bypassed_interlocks.push_back(interlock.tag);
                continue;
            }
            
            if (interlock.condition(state)) {
                status.active_interlocks.push_back(interlock.tag + ": " + interlock.description);
                status.all_clear = false;
                
                if (interlock.priority == AlarmPriority::CRITICAL) {
                    status.overall_state = SafetyState::TRIPPED;
                } else if (status.overall_state != SafetyState::TRIPPED) {
                    status.overall_state = SafetyState::SAFETY_ALARM;
                }
            }
        }
        
        return status;
    }
    
    bool bypass_interlock(const std::string& tag, const std::string& authorization) {
        std::lock_guard<std::mutex> lock(mtx_);
        
        for (auto& interlock : interlocks_) {
            if (interlock.tag == tag) {
                // In real system, verify authorization
                interlock.bypassed = true;
                return true;
            }
        }
        return false;
    }
    
    bool restore_interlock(const std::string& tag) {
        std::lock_guard<std::mutex> lock(mtx_);
        
        for (auto& interlock : interlocks_) {
            if (interlock.tag == tag) {
                interlock.bypassed = false;
                return true;
            }
        }
        return false;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// INTEGRATED SAFETY SYSTEM
// ═══════════════════════════════════════════════════════════════════════════════

class IntegratedSafetySystem : public ISafetySystem {
private:
    MonteCarloSafetyValidator mc_validator_;
    RunawayDetector runaway_detector_;
    SafetyInterlockSystem interlocks_;
    OperatingEnvelope envelope_;
    
    std::mutex state_mtx_;
    SafetyState current_state_;
    std::vector<std::string> active_hazards_;
    
public:
    IntegratedSafetySystem() : current_state_(SafetyState::SAFE) {}
    
    SafetyState get_state() const override {
        return current_state_;
    }
    
    bool validate_action(const ControlAction& action, const PlantState& state) override {
        // Check basic envelope constraints
        for (int i = 0; i < 4; ++i) {
            if (action.bed_inlet_temps[i] > envelope_.T_max_material ||
                action.bed_inlet_temps[i] < envelope_.T_min_operation) {
                return false;
            }
        }
        
        if (action.pressure_sp > envelope_.P_max_operating ||
            action.pressure_sp < envelope_.P_min) {
            return false;
        }
        
        // Monte Carlo validation
        auto mc_result = mc_validator_.validate(state, action, 5000, 1e-4);
        if (!mc_result.safe) {
            return false;
        }
        
        // Runaway check
        auto runaway_result = runaway_detector_.analyze(state, action, 
                                                        state.catalyst_beds[0].activity);
        if (runaway_result.runaway_risk) {
            return false;
        }
        
        return true;
    }
    
    bool request_permission(const ControlAction& action) override {
        // In real system, this would interface with the SIS
        // and require proper authorization
        return true;
    }
    
    void report_hazard(const std::string& source, const std::string& description,
                      AlarmPriority priority) override {
        std::lock_guard<std::mutex> lock(state_mtx_);
        
        active_hazards_.push_back(source + ": " + description);
        
        if (priority == AlarmPriority::CRITICAL) {
            current_state_ = SafetyState::TRIPPED;
        } else if (priority == AlarmPriority::HIGH && 
                   current_state_ < SafetyState::SAFETY_ALARM) {
            current_state_ = SafetyState::SAFETY_ALARM;
        } else if (priority >= AlarmPriority::MEDIUM &&
                   current_state_ < SafetyState::PROCESS_ALARM) {
            current_state_ = SafetyState::PROCESS_ALARM;
        }
    }
    
    bool initiate_shutdown(const std::string& reason) override {
        std::lock_guard<std::mutex> lock(state_mtx_);
        current_state_ = SafetyState::TRIPPED;
        active_hazards_.push_back("EMERGENCY SHUTDOWN: " + reason);
        return true;
    }
    
    void clear_hazards() {
        std::lock_guard<std::mutex> lock(state_mtx_);
        active_hazards_.clear();
        current_state_ = SafetyState::SAFE;
    }
    
    const std::vector<std::string>& get_active_hazards() const {
        return active_hazards_;
    }
    
    MonteCarloSafetyValidator& mc_validator() { return mc_validator_; }
    SafetyInterlockSystem& interlocks() { return interlocks_; }
};

} // namespace safety
} // namespace haber

#endif // HABER_SAFETY_HPP

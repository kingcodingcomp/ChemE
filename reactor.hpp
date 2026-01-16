// ═══════════════════════════════════════════════════════════════════════════════
// HABER-GENIUS 7.0: REACTOR MODEL MODULE
// ═══════════════════════════════════════════════════════════════════════════════
// 
// Heterogeneous plug flow reactor model for multi-bed ammonia converter:
// - Axial dispersion
// - Heat transfer to cooling medium (for quench converters)
// - Pressure drop (Ergun equation)
// - Multiple bed configurations
//
// File: reactor.hpp
// ═══════════════════════════════════════════════════════════════════════════════

#ifndef HABER_REACTOR_HPP
#define HABER_REACTOR_HPP

#include "haber_types.hpp"
#include "thermodynamics.hpp"
#include "kinetics.hpp"
#include <vector>
#include <array>
#include <functional>

namespace haber {
namespace reactor {

// ═══════════════════════════════════════════════════════════════════════════════
// REACTOR CONFIGURATION
// ═══════════════════════════════════════════════════════════════════════════════

enum class ReactorType {
    ADIABATIC_QUENCH,      // Multiple beds with cold shot quench
    ADIABATIC_INDIRECT,    // Multiple beds with heat exchange between beds
    RADIAL_FLOW,           // Radial flow (horizontal)
    TUBE_COOLED            // Internally cooled tubes
};

struct ReactorGeometry {
    double diameter;           // Internal diameter [m]
    double length;             // Total length [m]
    std::vector<double> bed_lengths;  // Individual bed lengths [m]
    double wall_thickness;     // Vessel wall thickness [m]
    
    ReactorGeometry() : diameter(3.0), length(12.0), wall_thickness(0.15) {
        bed_lengths = {4.0, 4.0, 4.0};
    }
    
    double cross_sectional_area() const {
        return M_PI * diameter * diameter / 4.0;
    }
    
    double total_catalyst_volume() const {
        double vol = 0;
        for (double L : bed_lengths) {
            vol += cross_sectional_area() * L;
        }
        return vol;
    }
};

struct ReactorConfig {
    ReactorType type;
    ReactorGeometry geometry;
    int num_beds;
    
    // Numerical parameters
    int axial_nodes;           // Discretization points per bed
    double rel_tolerance;      // Relative tolerance for ODE solver
    double abs_tolerance;      // Absolute tolerance
    
    // Operating limits
    double max_temperature;    // Maximum allowable temperature [K]
    double max_pressure_drop;  // Maximum allowable ΔP [bar]
    double min_effectiveness;  // Minimum effectiveness warning threshold
    
    ReactorConfig() :
        type(ReactorType::ADIABATIC_QUENCH),
        num_beds(3),
        axial_nodes(50),
        rel_tolerance(1e-6),
        abs_tolerance(1e-8),
        max_temperature(793.15),    // 520°C
        max_pressure_drop(10.0),
        min_effectiveness(0.3) {}
};

// ═══════════════════════════════════════════════════════════════════════════════
// PRESSURE DROP MODEL (ERGUN EQUATION)
// ═══════════════════════════════════════════════════════════════════════════════

class PressureDropModel {
public:
    // Ergun equation for packed beds
    static double calculate_dP_dz(
        double u,               // Superficial velocity [m/s]
        double rho,             // Gas density [kg/m³]
        double mu,              // Gas viscosity [Pa·s]
        double d_p,             // Particle diameter [m]
        double epsilon)         // Bed void fraction [-]
    {
        double eps3 = epsilon * epsilon * epsilon;
        double one_minus_eps = 1.0 - epsilon;
        
        double term_visc = 150.0 * mu * one_minus_eps * one_minus_eps / 
                          (d_p * d_p * eps3);
        double term_kin = 1.75 * rho * one_minus_eps / (d_p * eps3);
        
        return -(term_visc * u + term_kin * u * std::abs(u));  // Pa/m
    }
    
    static double calculate_bed_pressure_drop(
        const Stream& inlet,
        double bed_length,
        double bed_diameter,
        double d_p,
        double epsilon)
    {
        double A_cross = M_PI * bed_diameter * bed_diameter / 4.0;
        double V_dot = inlet.F / inlet.rho;
        double u = V_dot / A_cross;
        double rho_kg = inlet.rho * inlet.comp.molecular_weight();
        double dP_dz = calculate_dP_dz(u, rho_kg, inlet.viscosity, d_p, epsilon);
        return -dP_dz * bed_length / 1e5;  // Pa to bar
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// SINGLE BED MODEL
// ═══════════════════════════════════════════════════════════════════════════════

class CatalystBedModel {
private:
    kinetics::TemkinPyzhevKinetics kinetics_;
    thermo::ThermodynamicsEngine thermo_engine_;
    
public:
    struct BedResult {
        Stream outlet;
        double conversion;
        double T_max;
        double pressure_drop;
        double heat_released;
        double avg_effectiveness;
        std::vector<double> T_profile;
        std::vector<double> y_NH3_profile;
        bool temperature_exceeded;
    };
    
    BedResult simulate(
        const Stream& inlet,
        const CatalystBed& catalyst,
        double bed_length,
        double bed_diameter,
        int n_nodes,
        double T_max_allowed)
    {
        BedResult result;
        result.outlet = inlet;
        result.T_max = inlet.T;
        result.conversion = 0;
        result.pressure_drop = 0;
        result.heat_released = 0;
        result.avg_effectiveness = 0;
        result.temperature_exceeded = false;
        
        double dz = bed_length / n_nodes;
        double A_cross = M_PI * bed_diameter * bed_diameter / 4.0;
        double cat_volume_per_node = A_cross * dz * (1.0 - catalyst.void_fraction);
        
        Stream state = inlet;
        thermo_engine_.calculate_properties(state);
        
        double total_effectiveness = 0;
        double y_NH3_inlet = inlet.comp.y[2];
        
        result.T_profile.reserve(n_nodes + 1);
        result.y_NH3_profile.reserve(n_nodes + 1);
        result.T_profile.push_back(state.T);
        result.y_NH3_profile.push_back(state.comp.y[2]);
        
        for (int i = 0; i < n_nodes; ++i) {
            auto rate_result = kinetics_.calculate_rate(
                state.T, state.P, state.comp,
                catalyst.activity, catalyst.particle_diameter);
            
            total_effectiveness += rate_result.effectiveness;
            
            double r_NH3 = rate_result.rate * cat_volume_per_node;
            double r_N2 = -r_NH3 / 2.0;
            double r_H2 = -3.0 * r_NH3 / 2.0;
            
            state.comp.y[0] += r_N2 * 1000.0 / state.F;
            state.comp.y[1] += r_H2 * 1000.0 / state.F;
            state.comp.y[2] += r_NH3 * 1000.0 / state.F;
            
            for (int j = 0; j < 5; ++j) {
                state.comp.y[j] = std::max(0.0, state.comp.y[j]);
            }
            state.comp.normalize();
            
            state.F += (r_N2 + r_H2 + r_NH3) * 1000.0;
            state.F = std::max(state.F, 0.1 * inlet.F);
            
            double Q_rxn = kinetics::ReactionHeat::heat_generation_rate(
                rate_result.rate, state.T) * cat_volume_per_node;
            result.heat_released += Q_rxn / 1000.0;
            
            double Cp_mass = state.Cp / state.comp.molecular_weight();
            double mass_flow = state.F * state.comp.molecular_weight();
            double dT = Q_rxn / (mass_flow * Cp_mass + 1e-10);
            state.T += dT;
            
            if (state.T > T_max_allowed) {
                result.temperature_exceeded = true;
                state.T = T_max_allowed;
            }
            
            result.T_max = std::max(result.T_max, state.T);
            
            double dP = PressureDropModel::calculate_bed_pressure_drop(
                state, dz, bed_diameter, catalyst.particle_diameter, catalyst.void_fraction);
            state.P -= dP;
            result.pressure_drop += dP;
            
            thermo_engine_.calculate_properties(state);
            
            result.T_profile.push_back(state.T);
            result.y_NH3_profile.push_back(state.comp.y[2]);
        }
        
        result.outlet = state;
        result.conversion = (state.comp.y[2] - y_NH3_inlet) / (1.0 - y_NH3_inlet + 1e-10);
        result.avg_effectiveness = total_effectiveness / n_nodes;
        
        return result;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// MULTI-BED REACTOR MODEL
// ═══════════════════════════════════════════════════════════════════════════════

class AmmoniaConverter {
private:
    ReactorConfig config_;
    CatalystBedModel bed_model_;
    thermo::ThermodynamicsEngine thermo_engine_;
    
public:
    explicit AmmoniaConverter(const ReactorConfig& config = ReactorConfig())
        : config_(config) {}
    
    struct ConverterResult {
        Stream outlet;
        double overall_conversion;
        double total_production;
        double total_heat_released;
        double total_pressure_drop;
        double T_max;
        std::vector<CatalystBedModel::BedResult> bed_results;
        bool any_temperature_exceeded;
        bool safe_operation;
    };
    
    ConverterResult simulate(
        const Stream& feed,
        const std::array<double, 4>& inlet_temps,
        const std::array<double, 3>& quench_fracs,
        const std::array<CatalystBed, 4>& catalysts)
    {
        ConverterResult result;
        result.outlet = feed;
        result.overall_conversion = 0;
        result.total_production = 0;
        result.total_heat_released = 0;
        result.total_pressure_drop = 0;
        result.T_max = 0;
        result.any_temperature_exceeded = false;
        result.safe_operation = true;
        
        Stream current_stream = feed;
        Stream quench_stream = feed;
        thermo_engine_.calculate_properties(current_stream);
        
        double y_NH3_initial = feed.comp.y[2];
        
        for (int bed = 0; bed < config_.num_beds; ++bed) {
            if (bed > 0 && quench_fracs[bed-1] > 0) {
                double quench_flow = feed.F * quench_fracs[bed-1];
                double total_flow = current_stream.F + quench_flow;
                
                for (int c = 0; c < 5; ++c) {
                    current_stream.comp.y[c] = 
                        (current_stream.comp.y[c] * current_stream.F +
                         quench_stream.comp.y[c] * quench_flow) / total_flow;
                }
                current_stream.comp.normalize();
                current_stream.F = total_flow;
                current_stream.T = inlet_temps[bed];
                thermo_engine_.calculate_properties(current_stream);
            } else {
                current_stream.T = inlet_temps[bed];
                thermo_engine_.calculate_properties(current_stream);
            }
            
            double bed_length = config_.geometry.bed_lengths[bed];
            double bed_diameter = config_.geometry.diameter;
            
            auto bed_result = bed_model_.simulate(
                current_stream, catalysts[bed], bed_length, bed_diameter,
                config_.axial_nodes, config_.max_temperature);
            
            result.bed_results.push_back(bed_result);
            result.total_heat_released += bed_result.heat_released;
            result.total_pressure_drop += bed_result.pressure_drop;
            result.T_max = std::max(result.T_max, bed_result.T_max);
            
            if (bed_result.temperature_exceeded) {
                result.any_temperature_exceeded = true;
                result.safe_operation = false;
            }
            
            current_stream = bed_result.outlet;
        }
        
        result.outlet = current_stream;
        result.overall_conversion = (current_stream.comp.y[2] - y_NH3_initial) / 
                                   (1.0 - y_NH3_initial + 1e-10);
        result.total_production = current_stream.F * current_stream.comp.y[2] * 
                                 constants::MW_NH3;
        
        if (result.total_pressure_drop > config_.max_pressure_drop) {
            result.safe_operation = false;
        }
        
        return result;
    }
    
    const ReactorConfig& config() const { return config_; }
    ReactorConfig& config() { return config_; }
};

// ═══════════════════════════════════════════════════════════════════════════════
// AMMONIA SEPARATION MODEL
// ═══════════════════════════════════════════════════════════════════════════════

class AmmoniaSeparator {
public:
    struct SeparationResult {
        Stream vapor;
        Stream liquid;
        double separation_efficiency;
        double ammonia_recovery;
        double refrigeration_duty;
    };
    
    SeparationResult simulate(const Stream& feed, double separator_temp, double separator_pressure) {
        SeparationResult result;
        
        double T = separator_temp;
        double log_Psat = 10.32 - 1737.0 / (T - 39.0);
        double P_sat_NH3 = std::pow(10.0, log_Psat) / 750.0;
        
        double K_NH3 = P_sat_NH3 / separator_pressure;
        K_NH3 = std::clamp(K_NH3, 0.01, 1.0);
        
        double y_NH3_feed = feed.comp.y[2];
        double vapor_fraction = 1.0 - y_NH3_feed * (1.0 - K_NH3);
        vapor_fraction = std::clamp(vapor_fraction, 0.5, 0.99);
        
        result.vapor = feed;
        result.vapor.F = feed.F * vapor_fraction;
        result.vapor.T = separator_temp;
        result.vapor.P = separator_pressure;
        
        double y_NH3_vapor = K_NH3 * y_NH3_feed / vapor_fraction;
        result.vapor.comp.y[2] = std::max(0.01, y_NH3_vapor);
        
        double remaining = 1.0 - result.vapor.comp.y[2];
        double other_sum = feed.comp.y[0] + feed.comp.y[1] + feed.comp.y[3] + feed.comp.y[4];
        if (other_sum > 0) {
            result.vapor.comp.y[0] = feed.comp.y[0] / other_sum * remaining;
            result.vapor.comp.y[1] = feed.comp.y[1] / other_sum * remaining;
            result.vapor.comp.y[3] = feed.comp.y[3] / other_sum * remaining;
            result.vapor.comp.y[4] = feed.comp.y[4] / other_sum * remaining;
        }
        result.vapor.comp.normalize();
        
        result.liquid.T = separator_temp;
        result.liquid.P = separator_pressure;
        result.liquid.F = feed.F - result.vapor.F;
        result.liquid.comp.y = {0.001, 0.001, 0.990, 0.004, 0.004};
        result.liquid.comp.normalize();
        
        double NH3_in = feed.F * y_NH3_feed;
        double NH3_liquid = result.liquid.F * result.liquid.comp.y[2];
        result.ammonia_recovery = NH3_liquid / (NH3_in + 1e-10);
        result.separation_efficiency = result.ammonia_recovery;
        
        double dH_vap_NH3 = 23350.0;
        result.refrigeration_duty = NH3_liquid * dH_vap_NH3 / 1000.0;
        
        return result;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// SYNTHESIS LOOP MODEL
// ═══════════════════════════════════════════════════════════════════════════════

class SynthesisLoop {
private:
    AmmoniaConverter converter_;
    AmmoniaSeparator separator_;
    thermo::ThermodynamicsEngine thermo_engine_;
    
public:
    struct LoopResult {
        double ammonia_production;
        double conversion_per_pass;
        double recycle_ratio;
        double purge_rate;
        double energy_consumption;
        AmmoniaConverter::ConverterResult converter_result;
        AmmoniaSeparator::SeparationResult separator_result;
        double specific_energy;
        bool converged;
        int iterations;
        bool safe_operation;
    };
    
    LoopResult simulate(
        const Stream& fresh_feed,
        const ControlAction& control,
        const std::array<CatalystBed, 4>& catalysts,
        int max_iterations = 50,
        double tolerance = 0.001)
    {
        LoopResult result;
        result.converged = false;
        result.safe_operation = true;
        
        Stream recycle = fresh_feed;
        recycle.F = fresh_feed.F * control.recycle_ratio_sp;
        recycle.comp.y[2] = 0.04;
        recycle.comp.normalize();
        
        double prev_production = 0;
        
        for (int iter = 0; iter < max_iterations; ++iter) {
            result.iterations = iter + 1;
            
            Stream reactor_feed;
            reactor_feed.F = fresh_feed.F + recycle.F;
            reactor_feed.P = control.pressure_sp;
            reactor_feed.T = fresh_feed.T;
            
            for (int c = 0; c < 5; ++c) {
                reactor_feed.comp.y[c] = 
                    (fresh_feed.comp.y[c] * fresh_feed.F + 
                     recycle.comp.y[c] * recycle.F) / reactor_feed.F;
            }
            reactor_feed.comp.normalize();
            thermo_engine_.calculate_properties(reactor_feed);
            
            std::array<double, 3> quench_fracs = {0, 0, 0};
            result.converter_result = converter_.simulate(
                reactor_feed, control.bed_inlet_temps, quench_fracs, catalysts);
            
            if (!result.converter_result.safe_operation) {
                result.safe_operation = false;
            }
            
            result.separator_result = separator_.simulate(
                result.converter_result.outlet,
                control.separator_temp_sp,
                control.pressure_sp - result.converter_result.total_pressure_drop);
            
            Stream new_recycle = result.separator_result.vapor;
            double purge_flow = new_recycle.F * control.purge_fraction_sp;
            new_recycle.F -= purge_flow;
            
            result.ammonia_production = result.separator_result.liquid.F * 
                                       result.separator_result.liquid.comp.y[2] *
                                       constants::MW_NH3;
            
            if (std::abs(result.ammonia_production - prev_production) < 
                tolerance * result.ammonia_production && iter > 2) {
                result.converged = true;
                break;
            }
            
            prev_production = result.ammonia_production;
            
            double relax = 0.5;
            recycle.F = relax * new_recycle.F + (1 - relax) * recycle.F;
            for (int c = 0; c < 5; ++c) {
                recycle.comp.y[c] = relax * new_recycle.comp.y[c] + 
                                   (1 - relax) * recycle.comp.y[c];
            }
            recycle.comp.normalize();
        }
        
        result.conversion_per_pass = result.converter_result.overall_conversion;
        result.recycle_ratio = recycle.F / fresh_feed.F;
        result.purge_rate = recycle.F * control.purge_fraction_sp * 
                           recycle.comp.molecular_weight();
        
        double compression_work = fresh_feed.F * constants::R_GAS * fresh_feed.T *
                                 std::log(control.pressure_sp / 30.0) / 0.75;
        double recycle_work = recycle.F * constants::R_GAS * recycle.T *
                             std::log(1.0 + result.converter_result.total_pressure_drop / 
                                     control.pressure_sp) / 0.75;
        result.energy_consumption = (compression_work + recycle_work + 
                                    result.separator_result.refrigeration_duty) / 1000.0;
        
        if (result.ammonia_production > 0) {
            result.specific_energy = result.energy_consumption * 3600.0 / 
                                    (result.ammonia_production * 1000.0);
        }
        
        return result;
    }
    
    AmmoniaConverter& converter() { return converter_; }
    const AmmoniaConverter& converter() const { return converter_; }
};

} // namespace reactor
} // namespace haber

#endif // HABER_REACTOR_HPP

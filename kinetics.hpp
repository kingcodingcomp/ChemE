// ═══════════════════════════════════════════════════════════════════════════════
// HABER-GENIUS 7.0: REACTION KINETICS MODULE
// ═══════════════════════════════════════════════════════════════════════════════
// 
// Implements Temkin-Pyzhev kinetics for ammonia synthesis with:
// - Rigorous fugacity-based driving force
// - Effectiveness factor for intraparticle diffusion
// - Catalyst deactivation modeling
//
// File: kinetics.hpp
// ═══════════════════════════════════════════════════════════════════════════════

#ifndef HABER_KINETICS_HPP
#define HABER_KINETICS_HPP

#include "haber_types.hpp"
#include "thermodynamics.hpp"
#include <cmath>
#include <array>
#include <algorithm>

namespace haber {
namespace kinetics {

// ═══════════════════════════════════════════════════════════════════════════════
// KINETIC PARAMETERS
// ═══════════════════════════════════════════════════════════════════════════════

struct KineticParameters {
    // Temkin-Pyzhev parameters
    double A_forward;       // Pre-exponential factor [kmol/(m³·s·bar^α)]
    double E_activation;    // Activation energy [J/mol]
    double alpha;           // Stoichiometric parameter (typically 0.5-0.75)
    
    // Catalyst properties
    double particle_density;    // Particle density [kg/m³]
    double porosity;            // Intraparticle void fraction [-]
    double tortuosity;          // Pore tortuosity [-]
    double mean_pore_diameter;  // Mean pore diameter [m]
    double surface_area;        // BET surface area [m²/kg]
    
    // Reference conditions for activity
    double T_ref;           // Reference temperature [K]
    
    KineticParameters() :
        A_forward(8.849e14),        // Adjusted for modern Fe catalyst
        E_activation(170000.0),     // 170 kJ/mol
        alpha(0.5),                 // Typical value for iron catalyst
        particle_density(2500.0),
        porosity(0.50),
        tortuosity(3.0),
        mean_pore_diameter(100e-9), // 100 nm
        surface_area(15.0),         // 15 m²/g = 15000 m²/kg
        T_ref(673.15) {}
};

// ═══════════════════════════════════════════════════════════════════════════════
// EFFECTIVENESS FACTOR CALCULATION
// ═══════════════════════════════════════════════════════════════════════════════

class EffectivenessFactorCalculator {
public:
    // Calculate Thiele modulus and effectiveness factor
    struct EffectivenessResult {
        double thiele_modulus;
        double effectiveness_factor;
        double concentration_ratio;  // C_surface / C_bulk
    };
    
    static EffectivenessResult calculate(
        double intrinsic_rate,      // [kmol/(m³_cat·s)]
        double concentration,       // Reference concentration [kmol/m³]
        double D_eff,               // Effective diffusivity [m²/s]
        double particle_radius,     // Catalyst particle radius [m]
        int reaction_order = 1)     // Approximate reaction order
    {
        EffectivenessResult result;
        
        // Generalized Thiele modulus
        // φ = R_p * sqrt((n+1)/2 * k_v * C^(n-1) / D_eff)
        double k_v = intrinsic_rate / (concentration + 1e-10);  // Volume-based rate constant
        
        result.thiele_modulus = particle_radius * std::sqrt(
            (reaction_order + 1.0) / 2.0 * k_v * 
            std::pow(concentration, reaction_order - 1) / (D_eff + 1e-20)
        );
        
        // Effectiveness factor for spherical pellet
        if (result.thiele_modulus < 0.3) {
            // Low φ: η ≈ 1 - φ²/15
            result.effectiveness_factor = 1.0 - result.thiele_modulus * 
                                          result.thiele_modulus / 15.0;
        } else if (result.thiele_modulus > 3.0) {
            // High φ: η ≈ 3/φ
            result.effectiveness_factor = 3.0 / result.thiele_modulus;
        } else {
            // Intermediate: exact solution for first-order
            // η = 3/φ * (1/tanh(φ) - 1/φ)
            double tanh_phi = std::tanh(result.thiele_modulus);
            result.effectiveness_factor = 3.0 / result.thiele_modulus * 
                (1.0 / tanh_phi - 1.0 / result.thiele_modulus);
        }
        
        // Ensure physical bounds
        result.effectiveness_factor = std::clamp(result.effectiveness_factor, 0.01, 1.0);
        
        // Estimate surface concentration
        result.concentration_ratio = result.effectiveness_factor;  // Simplified
        
        return result;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// CATALYST DEACTIVATION MODEL
// ═══════════════════════════════════════════════════════════════════════════════

class CatalystDeactivationModel {
public:
    // Update catalyst activity based on operating conditions
    // Deactivation mechanisms:
    // 1. Thermal sintering (high temperature)
    // 2. Sulfur poisoning
    // 3. Oxygen/water poisoning
    // 4. Carbon deposition
    
    struct DeactivationRates {
        double sintering_rate;
        double sulfur_rate;
        double oxygen_rate;
        double total_rate;
    };
    
    static DeactivationRates calculate_rates(
        double T,                   // Temperature [K]
        double current_activity,    // Current activity [0-1]
        double sulfur_ppm,          // H2S concentration [ppm]
        double oxygen_ppm,          // O2 concentration [ppm]
        double water_ppm)           // H2O concentration [ppm]
    {
        DeactivationRates rates;
        
        // Thermal sintering (Arrhenius-type)
        // Accelerates significantly above 773 K
        const double E_sinter = 280000.0;  // 280 kJ/mol
        const double T_ref = 700.0;
        double sinter_factor = std::exp(-E_sinter / constants::R_GAS * 
                                        (1.0/T - 1.0/T_ref));
        rates.sintering_rate = 1e-6 * sinter_factor * current_activity;
        
        // Limit sintering above 773 K
        if (T > 773.0) {
            rates.sintering_rate *= (1.0 + 10.0 * (T - 773.0) / 100.0);
        }
        
        // Sulfur poisoning (irreversible, follows Langmuir)
        // Very rapid for iron catalysts
        rates.sulfur_rate = 1e-4 * sulfur_ppm * current_activity * current_activity;
        
        // Oxygen/water poisoning (partially reversible)
        double oxygen_factor = 1e-5 * (oxygen_ppm + 0.1 * water_ppm);
        rates.oxygen_rate = oxygen_factor * current_activity;
        
        // Total rate
        rates.total_rate = rates.sintering_rate + rates.sulfur_rate + rates.oxygen_rate;
        
        return rates;
    }
    
    // Update activity over time step
    static void update_activity(CatalystBed& bed, double dt_hours,
                               double T_max, double sulfur_ppm,
                               double oxygen_ppm, double water_ppm) {
        auto rates = calculate_rates(T_max, bed.activity, 
                                    sulfur_ppm, oxygen_ppm, water_ppm);
        
        // Integrate activity loss
        double d_activity = -rates.total_rate * dt_hours;
        bed.activity = std::clamp(bed.activity + d_activity, 0.05, 1.0);
        
        // Update tracking
        bed.age_hours += dt_hours;
        bed.temperature_max_seen = std::max(bed.temperature_max_seen, T_max);
        bed.sulfur_exposure += sulfur_ppm * dt_hours;
        bed.oxygen_exposure += oxygen_ppm * dt_hours;
        bed.water_exposure += water_ppm * dt_hours;
    }
    
    // Estimate remaining useful life
    static CatalystBed::RULEstimate estimate_rul(
        const CatalystBed& bed,
        double avg_temperature,
        double avg_sulfur_ppm,
        double end_of_life_activity = 0.6,
        int n_simulations = 500)
    {
        CatalystBed::RULEstimate result;
        
        if (bed.activity <= end_of_life_activity) {
            result.mean_days = 0;
            result.p10_days = 0;
            result.p90_days = 0;
            result.confidence = 1.0;
            return result;
        }
        
        std::vector<double> rul_samples(n_simulations);
        
        // Monte Carlo simulation
        std::mt19937 rng(42);  // Fixed seed for reproducibility
        std::normal_distribution<> T_dist(avg_temperature, 15.0);
        std::normal_distribution<> S_dist(avg_sulfur_ppm, avg_sulfur_ppm * 0.3);
        
        #pragma omp parallel for
        for (int i = 0; i < n_simulations; ++i) {
            std::mt19937 local_rng(42 + i);
            CatalystBed sim_bed = bed;
            double hours = 0;
            
            while (sim_bed.activity > end_of_life_activity && hours < 50000) {
                double T = std::clamp(T_dist(local_rng), 600.0, 800.0);
                double S = std::max(0.0, S_dist(local_rng));
                
                update_activity(sim_bed, 1.0, T, S, 0.1, 1.0);
                hours += 1.0;
            }
            
            rul_samples[i] = hours / 24.0;  // Convert to days
        }
        
        // Calculate statistics
        std::sort(rul_samples.begin(), rul_samples.end());
        
        result.mean_days = std::accumulate(rul_samples.begin(), rul_samples.end(), 0.0) 
                          / n_simulations;
        result.p10_days = rul_samples[n_simulations / 10];
        result.p90_days = rul_samples[9 * n_simulations / 10];
        
        // Confidence based on spread
        double spread = (result.p90_days - result.p10_days) / (result.mean_days + 1);
        result.confidence = std::clamp(1.0 - spread / 2.0, 0.3, 0.95);
        
        return result;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// TEMKIN-PYZHEV RATE EQUATION
// ═══════════════════════════════════════════════════════════════════════════════

class TemkinPyzhevKinetics {
private:
    KineticParameters params_;
    thermo::SRKEquationOfState eos_;
    thermo::EquilibriumCalculator eq_calc_;
    
public:
    explicit TemkinPyzhevKinetics(const KineticParameters& params = KineticParameters())
        : params_(params) {}
    
    // Calculate intrinsic reaction rate [kmol NH3/(m³_cat·s)]
    // r = k * (f_N2 * f_H2^3α / f_NH3^2α - f_NH3^(2-2α) / (f_H2^(3-3α) * Ka))
    struct RateResult {
        double rate;                // Net rate [kmol/(m³_cat·s)]
        double rate_forward;        // Forward rate
        double rate_reverse;        // Reverse rate
        double effectiveness;       // Effectiveness factor
        double approach_to_eq;      // (1 - Q/Keq) driving force
    };
    
    RateResult calculate_rate(
        double T,                   // Temperature [K]
        double P,                   // Pressure [bar]
        const Composition& comp,    // Mole fractions
        double activity,            // Catalyst activity [0-1]
        double particle_diameter)   // Catalyst particle diameter [m]
    const {
        RateResult result = {0, 0, 0, 1.0, 0};
        
        // Get fugacity coefficients
        auto phi = eos_.calculate_fugacity_coefficients(T, P, comp);
        
        // Calculate fugacities [bar]
        double f_N2 = comp.y[0] * P * phi[0];
        double f_H2 = comp.y[1] * P * phi[1];
        double f_NH3 = std::max(comp.y[2] * P * phi[2], 1e-6);  // Avoid division by zero
        
        // Equilibrium constant
        double Ka = eq_calc_.calculate_Ka(T);
        
        // Rate constant
        double k = params_.A_forward * 
                   std::exp(-params_.E_activation / (constants::R_GAS * T)) *
                   activity;
        
        double alpha = params_.alpha;
        
        // Forward rate term
        if (f_N2 > 0 && f_H2 > 0) {
            result.rate_forward = k * f_N2 * std::pow(f_H2, 3.0 * alpha) / 
                                  std::pow(f_NH3, 2.0 * alpha);
        }
        
        // Reverse rate term
        double reverse_term = std::pow(f_NH3, 2.0 * (1.0 - alpha)) / 
                             (std::pow(f_H2, 3.0 * (1.0 - alpha)) * Ka);
        result.rate_reverse = k * reverse_term;
        
        // Net intrinsic rate
        double intrinsic_rate = result.rate_forward - result.rate_reverse;
        
        // Calculate effectiveness factor
        double D_eff = thermo::TransportProperties::effective_diffusivity(
            T, P, params_.porosity, params_.tortuosity, params_.mean_pore_diameter);
        
        // Reference concentration (N2)
        double C_N2 = P * comp.y[0] * 1e5 / (constants::R_GAS * T) / 1000.0;  // [kmol/m³]
        
        auto eff_result = EffectivenessFactorCalculator::calculate(
            std::abs(intrinsic_rate), C_N2, D_eff, particle_diameter / 2.0);
        
        result.effectiveness = eff_result.effectiveness_factor;
        
        // Observed rate
        result.rate = intrinsic_rate * result.effectiveness;
        
        // Approach to equilibrium
        double Q = (f_NH3 * f_NH3) / (f_N2 * std::pow(f_H2, 3) + 1e-20);
        result.approach_to_eq = 1.0 - Q / (Ka + 1e-20);
        
        return result;
    }
    
    const KineticParameters& parameters() const { return params_; }
    KineticParameters& parameters() { return params_; }
};

// ═══════════════════════════════════════════════════════════════════════════════
// REACTION HEAT GENERATION
// ═══════════════════════════════════════════════════════════════════════════════

class ReactionHeat {
public:
    // Calculate heat of reaction at given temperature [J/mol NH3]
    // ΔH_rxn(T) = ΔH_rxn(298) + ∫Cp dT
    static double heat_of_reaction(double T) {
        // Temperature dependence from Kirchhoff equation
        // ΔCp ≈ -40 J/(mol·K) for this reaction
        double dCp = -40.0;
        double dT = T - 298.15;
        
        return constants::DH_RXN_298 + dCp * dT;
    }
    
    // Heat generation rate [W/m³_cat]
    static double heat_generation_rate(double reaction_rate, double T) {
        // Rate is in kmol/(m³·s), need to convert to J/(m³·s) = W/m³
        double dH = heat_of_reaction(T);  // J/mol
        return -reaction_rate * 1000.0 * dH;  // kmol to mol, negative because exothermic
    }
};

} // namespace kinetics
} // namespace haber

#endif // HABER_KINETICS_HPP

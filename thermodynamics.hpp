// ═══════════════════════════════════════════════════════════════════════════════
// HABER-GENIUS 7.0: THERMODYNAMICS MODULE
// ═══════════════════════════════════════════════════════════════════════════════
// 
// Implements Soave-Redlich-Kwong (SRK) equation of state for accurate
// prediction of thermodynamic properties at high pressure conditions
// typical of ammonia synthesis (100-300 bar).
//
// File: thermodynamics.hpp
// ═══════════════════════════════════════════════════════════════════════════════

#ifndef HABER_THERMODYNAMICS_HPP
#define HABER_THERMODYNAMICS_HPP

#include "haber_types.hpp"
#include <cmath>
#include <array>
#include <stdexcept>
#include <algorithm>

namespace haber {
namespace thermo {

// ═══════════════════════════════════════════════════════════════════════════════
// NUMERICAL UTILITIES
// ═══════════════════════════════════════════════════════════════════════════════

namespace detail {
    inline bool is_valid(double x) { 
        return std::isfinite(x) && !std::isnan(x); 
    }
    
    inline double safe_sqrt(double x) {
        return x > 0 ? std::sqrt(x) : 0.0;
    }
    
    inline double safe_log(double x) {
        return x > 1e-300 ? std::log(x) : -690.0;
    }
    
    inline double safe_exp(double x) {
        x = std::clamp(x, -500.0, 500.0);
        return std::exp(x);
    }
    
    // Solve cubic equation: z³ + a₂z² + a₁z + a₀ = 0
    // Returns number of real roots and fills roots array
    int solve_cubic(double a2, double a1, double a0, std::array<double, 3>& roots) {
        // Cardano's formula with numerical stability improvements
        double Q = (3*a1 - a2*a2) / 9.0;
        double R = (9*a2*a1 - 27*a0 - 2*a2*a2*a2) / 54.0;
        double D = Q*Q*Q + R*R;  // Discriminant
        
        if (D > 0) {
            // One real root
            double sqrtD = std::sqrt(D);
            double S = std::cbrt(R + sqrtD);
            double T = std::cbrt(R - sqrtD);
            roots[0] = S + T - a2/3.0;
            return 1;
        } else if (D < 0) {
            // Three real roots
            double theta = std::acos(R / std::sqrt(-Q*Q*Q));
            double sqrtQ = 2.0 * std::sqrt(-Q);
            roots[0] = sqrtQ * std::cos(theta/3.0) - a2/3.0;
            roots[1] = sqrtQ * std::cos((theta + 2*M_PI)/3.0) - a2/3.0;
            roots[2] = sqrtQ * std::cos((theta + 4*M_PI)/3.0) - a2/3.0;
            std::sort(roots.begin(), roots.begin() + 3);
            return 3;
        } else {
            // Two real roots (one repeated)
            double S = std::cbrt(R);
            roots[0] = 2*S - a2/3.0;
            roots[1] = -S - a2/3.0;
            return 2;
        }
    }
}

// ═══════════════════════════════════════════════════════════════════════════════
// SOAVE-REDLICH-KWONG EQUATION OF STATE
// ═══════════════════════════════════════════════════════════════════════════════

class SRKEquationOfState {
private:
    // Component parameters
    struct ComponentParams {
        double Tc;      // Critical temperature [K]
        double Pc;      // Critical pressure [Pa]
        double omega;   // Acentric factor
        double a_c;     // EOS parameter at Tc
        double b;       // EOS co-volume parameter
        double kappa;   // Temperature dependence parameter
    };
    
    std::array<ComponentParams, 5> params_;
    
    void initialize_params() {
        // N2
        params_[0] = {126.2, 33.9e5, 0.039, 0, 0, 0};
        // H2
        params_[1] = {33.2, 13.0e5, -0.220, 0, 0, 0};
        // NH3
        params_[2] = {405.5, 113.5e5, 0.252, 0, 0, 0};
        // Ar
        params_[3] = {150.8, 48.7e5, 0.000, 0, 0, 0};
        // CH4
        params_[4] = {190.6, 46.0e5, 0.011, 0, 0, 0};
        
        const double R = constants::R_GAS;
        
        for (auto& p : params_) {
            // a_c = 0.42748 * R² * Tc² / Pc
            p.a_c = 0.42748 * R * R * p.Tc * p.Tc / p.Pc;
            // b = 0.08664 * R * Tc / Pc
            p.b = 0.08664 * R * p.Tc / p.Pc;
            // kappa = 0.48 + 1.574*omega - 0.176*omega²
            p.kappa = 0.48 + 1.574 * p.omega - 0.176 * p.omega * p.omega;
        }
    }
    
    // Alpha function: α(T) = [1 + κ(1 - √(T/Tc))]²
    double alpha(int i, double T) const {
        double Tr = T / params_[i].Tc;
        double term = 1.0 + params_[i].kappa * (1.0 - detail::safe_sqrt(Tr));
        return term * term;
    }
    
    // Temperature derivative of alpha
    double dalpha_dT(int i, double T) const {
        double Tr = T / params_[i].Tc;
        double sqrtTr = detail::safe_sqrt(Tr);
        double term = 1.0 + params_[i].kappa * (1.0 - sqrtTr);
        return -params_[i].kappa * term / (params_[i].Tc * sqrtTr);
    }

public:
    SRKEquationOfState() {
        initialize_params();
    }
    
    // Calculate mixture parameters using van der Waals mixing rules
    struct MixtureParams {
        double a_mix;   // Mixture attraction parameter
        double b_mix;   // Mixture co-volume
        double da_dT;   // Temperature derivative of a_mix
    };
    
    MixtureParams calculate_mixture_params(double T, const Composition& comp) const {
        MixtureParams result = {0, 0, 0};
        
        // Calculate pure component a*alpha values
        std::array<double, 5> a_alpha, da_alpha_dT;
        for (int i = 0; i < 5; ++i) {
            a_alpha[i] = params_[i].a_c * alpha(i, T);
            da_alpha_dT[i] = params_[i].a_c * dalpha_dT(i, T);
        }
        
        // Mixing rules: a_mix = Σᵢ Σⱼ yᵢ yⱼ √(aᵢaⱼ)(1-kᵢⱼ)
        for (int i = 0; i < 5; ++i) {
            result.b_mix += comp.y[i] * params_[i].b;
            
            for (int j = 0; j < 5; ++j) {
                double a_ij = detail::safe_sqrt(a_alpha[i] * a_alpha[j]) * 
                              (1.0 - constants::KIJ[i][j]);
                result.a_mix += comp.y[i] * comp.y[j] * a_ij;
                
                // Derivative for enthalpy departure
                if (a_alpha[i] > 0 && a_alpha[j] > 0) {
                    double da_ij_dT = 0.5 * (1.0 - constants::KIJ[i][j]) *
                        (da_alpha_dT[i] * detail::safe_sqrt(a_alpha[j] / a_alpha[i]) +
                         da_alpha_dT[j] * detail::safe_sqrt(a_alpha[i] / a_alpha[j]));
                    result.da_dT += comp.y[i] * comp.y[j] * da_ij_dT;
                }
            }
        }
        
        return result;
    }
    
    // Calculate compressibility factor Z
    // Returns the appropriate root (vapor: largest, liquid: smallest)
    double calculate_Z(double T, double P, const Composition& comp, bool vapor_phase = true) const {
        auto mix = calculate_mixture_params(T, comp);
        const double R = constants::R_GAS;
        double P_Pa = P * 1e5;  // Convert bar to Pa
        
        // Reduced parameters
        double A = mix.a_mix * P_Pa / (R * R * T * T);
        double B = mix.b_mix * P_Pa / (R * T);
        
        // Cubic equation: Z³ - Z² + (A - B - B²)Z - AB = 0
        std::array<double, 3> roots;
        int n_roots = detail::solve_cubic(-1.0, A - B - B*B, -A*B, roots);
        
        if (n_roots == 1) {
            return roots[0];
        } else {
            // Multiple roots - select based on phase
            // Filter out non-physical roots (Z < B)
            std::vector<double> valid_roots;
            for (int i = 0; i < n_roots; ++i) {
                if (roots[i] > B) valid_roots.push_back(roots[i]);
            }
            
            if (valid_roots.empty()) {
                return B + 0.01;  // Fallback
            }
            
            if (vapor_phase) {
                return *std::max_element(valid_roots.begin(), valid_roots.end());
            } else {
                return *std::min_element(valid_roots.begin(), valid_roots.end());
            }
        }
    }
    
    // Calculate molar density [mol/m³]
    double calculate_density(double T, double P, const Composition& comp) const {
        double Z = calculate_Z(T, P, comp, true);
        const double R = constants::R_GAS;
        double P_Pa = P * 1e5;
        return P_Pa / (Z * R * T);
    }
    
    // Calculate enthalpy departure [J/mol]
    double calculate_enthalpy_departure(double T, double P, const Composition& comp) const {
        auto mix = calculate_mixture_params(T, comp);
        double Z = calculate_Z(T, P, comp, true);
        const double R = constants::R_GAS;
        double P_Pa = P * 1e5;
        
        double B = mix.b_mix * P_Pa / (R * T);
        
        // H_dep = RT(Z - 1) + (T*da/dT - a)/b * ln(1 + B/Z)
        double H_dep = R * T * (Z - 1.0) + 
                       (T * mix.da_dT - mix.a_mix) / mix.b_mix * 
                       detail::safe_log(1.0 + B/Z);
        
        return H_dep;
    }
    
    // Calculate entropy departure [J/(mol·K)]
    double calculate_entropy_departure(double T, double P, const Composition& comp) const {
        auto mix = calculate_mixture_params(T, comp);
        double Z = calculate_Z(T, P, comp, true);
        const double R = constants::R_GAS;
        double P_Pa = P * 1e5;
        
        double B = mix.b_mix * P_Pa / (R * T);
        
        // S_dep = R*ln(Z - B) + da/dT/b * ln(1 + B/Z)
        double S_dep = R * detail::safe_log(Z - B) + 
                       mix.da_dT / mix.b_mix * detail::safe_log(1.0 + B/Z);
        
        return S_dep;
    }
    
    // Calculate fugacity coefficient for each component
    std::array<double, 5> calculate_fugacity_coefficients(double T, double P, 
                                                          const Composition& comp) const {
        auto mix = calculate_mixture_params(T, comp);
        double Z = calculate_Z(T, P, comp, true);
        const double R = constants::R_GAS;
        double P_Pa = P * 1e5;
        
        double B = mix.b_mix * P_Pa / (R * T);
        
        std::array<double, 5> phi;
        
        for (int k = 0; k < 5; ++k) {
            // Calculate ∂(na)/∂nₖ
            double sum_a = 0;
            for (int j = 0; j < 5; ++j) {
                double a_kj = detail::safe_sqrt(params_[k].a_c * alpha(k, T) *
                                                params_[j].a_c * alpha(j, T)) *
                              (1.0 - constants::KIJ[k][j]);
                sum_a += comp.y[j] * a_kj;
            }
            
            double bk_b = params_[k].b / mix.b_mix;
            double ak_a = 2.0 * sum_a / mix.a_mix;
            
            // ln(φₖ) = bₖ/b(Z-1) - ln(Z-B) - A/B(aₖ/a - bₖ/b)ln(1+B/Z)
            double A = mix.a_mix * P_Pa / (R * R * T * T);
            
            double ln_phi = bk_b * (Z - 1.0) - detail::safe_log(Z - B) -
                           A/B * (ak_a - bk_b) * detail::safe_log(1.0 + B/Z);
            
            phi[k] = detail::safe_exp(ln_phi);
        }
        
        return phi;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// IDEAL GAS HEAT CAPACITIES
// ═══════════════════════════════════════════════════════════════════════════════

class IdealGasProperties {
public:
    // Cp0 = a + bT + cT² + dT³ [J/(mol·K)]
    // NASA polynomial form (simplified for this temperature range)
    static double Cp_ideal(int component, double T) {
        // Coefficients for 300-1000 K range
        static const double coeffs[5][4] = {
            // N2
            {28.90, -0.001572, 8.08e-6, -2.87e-9},
            // H2
            {29.11, -0.001916, 4.00e-6, -8.70e-10},
            // NH3
            {27.55, 0.02563, 9.90e-6, -6.69e-9},
            // Ar
            {20.79, 0.0, 0.0, 0.0},  // Monatomic
            // CH4
            {19.89, 0.05024, 1.27e-5, -1.10e-8}
        };
        
        return coeffs[component][0] + coeffs[component][1] * T +
               coeffs[component][2] * T * T + coeffs[component][3] * T * T * T;
    }
    
    // Mixture ideal gas heat capacity
    static double Cp_ideal_mixture(double T, const Composition& comp) {
        double Cp = 0;
        for (int i = 0; i < 5; ++i) {
            Cp += comp.y[i] * Cp_ideal(i, T);
        }
        return Cp;
    }
    
    // Ideal gas enthalpy relative to 298.15 K [J/mol]
    static double H_ideal(int component, double T) {
        static const double coeffs[5][4] = {
            {28.90, -0.001572, 8.08e-6, -2.87e-9},
            {29.11, -0.001916, 4.00e-6, -8.70e-10},
            {27.55, 0.02563, 9.90e-6, -6.69e-9},
            {20.79, 0.0, 0.0, 0.0},
            {19.89, 0.05024, 1.27e-5, -1.10e-8}
        };
        
        double T0 = 298.15;
        double dT = T - T0;
        double T2 = T*T - T0*T0;
        double T3 = T*T*T - T0*T0*T0;
        double T4 = T*T*T*T - T0*T0*T0*T0;
        
        return coeffs[component][0] * dT + 
               coeffs[component][1] * T2 / 2.0 +
               coeffs[component][2] * T3 / 3.0 + 
               coeffs[component][3] * T4 / 4.0;
    }
    
    // Standard enthalpy of formation at 298 K [J/mol]
    static double H_formation_298(int component) {
        static const double Hf[5] = {0, 0, -45940, 0, -74850};
        return Hf[component];
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// EQUILIBRIUM CONSTANT
// ═══════════════════════════════════════════════════════════════════════════════

class EquilibriumCalculator {
private:
    SRKEquationOfState eos_;
    
public:
    // Activity-based equilibrium constant Ka
    // N₂ + 3H₂ ⇌ 2NH₃
    // Ka = (a_NH3)² / (a_N2 * a_H2³)
    double calculate_Ka(double T) const {
        // Using Gillespie-Beattie correlation
        // log10(Kp) = -2.691 log10(T) - 5.519e-5*T + 1.849e-7*T² + 2001.6/T + 2.6899
        double logKp = -2.691 * std::log10(T) - 5.519e-5 * T + 
                       1.849e-7 * T * T + 2001.6 / T + 2.6899;
        return std::pow(10.0, logKp);
    }
    
    // Fugacity-based equilibrium constant Kf
    // Accounts for non-ideal behavior
    double calculate_Kf(double T, double P, const Composition& comp) const {
        auto phi = eos_.calculate_fugacity_coefficients(T, P, comp);
        double Ka = calculate_Ka(T);
        
        // Kf = Ka * (φ_NH3² / (φ_N2 * φ_H2³))
        double phi_ratio = (phi[2] * phi[2]) / (phi[0] * phi[1] * phi[1] * phi[1]);
        
        return Ka * phi_ratio;
    }
    
    // Calculate equilibrium composition at given T, P
    // Uses Newton-Raphson iteration
    Composition calculate_equilibrium(double T, double P, 
                                      const Composition& feed,
                                      double tolerance = 1e-8,
                                      int max_iter = 100) const {
        Composition result = feed;
        double Kp = calculate_Ka(T);
        
        // Extent of reaction ξ
        // N2: n0 - ξ, H2: n0 - 3ξ, NH3: n0 + 2ξ
        double xi = 0.0;
        double n_total = 1.0;  // Normalized
        
        for (int iter = 0; iter < max_iter; ++iter) {
            double n_N2 = feed.y[0] - xi;
            double n_H2 = feed.y[1] - 3*xi;
            double n_NH3 = feed.y[2] + 2*xi;
            double n_inert = feed.y[3] + feed.y[4];
            n_total = n_N2 + n_H2 + n_NH3 + n_inert;
            
            if (n_N2 < 1e-10 || n_H2 < 1e-10) break;
            
            // Partial pressures
            double p_N2 = P * n_N2 / n_total;
            double p_H2 = P * n_H2 / n_total;
            double p_NH3 = P * n_NH3 / n_total;
            
            // Reaction quotient
            double Q = (p_NH3 * p_NH3) / (p_N2 * std::pow(p_H2, 3) + 1e-20);
            
            // f(ξ) = Q - Kp = 0
            double f = Q - Kp;
            
            if (std::abs(f) < tolerance * Kp) break;
            
            // Newton step (simplified derivative)
            double dxi = f * 0.001;  // Damped step
            xi -= dxi;
            xi = std::clamp(xi, 0.0, std::min(feed.y[0], feed.y[1]/3.0) * 0.99);
        }
        
        result.y[0] = (feed.y[0] - xi) / n_total;
        result.y[1] = (feed.y[1] - 3*xi) / n_total;
        result.y[2] = (feed.y[2] + 2*xi) / n_total;
        result.y[3] = feed.y[3] / n_total;
        result.y[4] = feed.y[4] / n_total;
        result.normalize();
        
        return result;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// TRANSPORT PROPERTIES
// ═══════════════════════════════════════════════════════════════════════════════

class TransportProperties {
public:
    // Chapman-Enskog viscosity for pure components [Pa·s]
    static double viscosity_pure(int component, double T) {
        // Lennard-Jones parameters
        static const double sigma[5] = {3.798, 2.827, 2.900, 3.542, 3.758};  // Å
        static const double eps_k[5] = {71.4, 59.7, 558.3, 93.3, 148.6};     // K
        
        // Collision integral (Neufeld correlation)
        double T_star = T / eps_k[component];
        double omega = 1.16145 * std::pow(T_star, -0.14874) +
                      0.52487 * detail::safe_exp(-0.77320 * T_star) +
                      2.16178 * detail::safe_exp(-2.43787 * T_star);
        
        // Molecular weight
        static const double MW[5] = {28.014, 2.016, 17.031, 39.948, 16.043};
        
        // μ = 2.6693e-6 * sqrt(MW*T) / (σ² * Ω)
        double mu = 2.6693e-6 * std::sqrt(MW[component] * T) / 
                   (sigma[component] * sigma[component] * omega);
        
        return mu;
    }
    
    // Mixture viscosity (Wilke method) [Pa·s]
    static double viscosity_mixture(double T, const Composition& comp) {
        static const double MW[5] = {28.014, 2.016, 17.031, 39.948, 16.043};
        
        std::array<double, 5> mu;
        for (int i = 0; i < 5; ++i) {
            mu[i] = viscosity_pure(i, T);
        }
        
        double mu_mix = 0;
        for (int i = 0; i < 5; ++i) {
            if (comp.y[i] < 1e-10) continue;
            
            double sum_phi = 0;
            for (int j = 0; j < 5; ++j) {
                if (comp.y[j] < 1e-10) continue;
                
                double phi_ij = std::pow(1.0 + std::sqrt(mu[i]/mu[j]) * 
                                std::pow(MW[j]/MW[i], 0.25), 2) /
                               std::sqrt(8.0 * (1.0 + MW[i]/MW[j]));
                sum_phi += comp.y[j] * phi_ij;
            }
            
            mu_mix += comp.y[i] * mu[i] / (sum_phi + 1e-20);
        }
        
        return mu_mix;
    }
    
    // Thermal conductivity [W/(m·K)]
    static double thermal_conductivity(double T, const Composition& comp) {
        // Modified Eucken relation for each component
        static const double MW[5] = {28.014, 2.016, 17.031, 39.948, 16.043};
        
        double k_mix = 0;
        for (int i = 0; i < 5; ++i) {
            if (comp.y[i] < 1e-10) continue;
            
            double mu = viscosity_pure(i, T);
            double Cp = IdealGasProperties::Cp_ideal(i, T);
            double Cv = Cp - constants::R_GAS;
            
            // k = μ * (Cp + 1.25*R/MW)
            double k_i = mu * (Cp + 1.25 * constants::R_GAS) / (MW[i] * 1e-3);
            k_mix += comp.y[i] * k_i;
        }
        
        return k_mix;
    }
    
    // Effective diffusivity in catalyst pores [m²/s]
    static double effective_diffusivity(double T, double P, double porosity, 
                                        double tortuosity, double pore_diameter) {
        // Combined molecular and Knudsen diffusion
        const double R = constants::R_GAS;
        
        // Molecular diffusivity (H2-N2 binary)
        double D_mol = 1.8e-5 * std::pow(T/300.0, 1.75) * (1.0/P);
        
        // Knudsen diffusivity
        double D_Kn = pore_diameter / 3.0 * std::sqrt(8.0 * R * T / (M_PI * 0.002));
        
        // Combined (Bosanquet)
        double D_eff = 1.0 / (1.0/D_mol + 1.0/D_Kn);
        
        // Account for pore structure
        return D_eff * porosity / tortuosity;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// COMPLETE THERMODYNAMIC CALCULATIONS FOR STREAM
// ═══════════════════════════════════════════════════════════════════════════════

class ThermodynamicsEngine {
private:
    SRKEquationOfState eos_;
    
public:
    // Update all thermodynamic properties of a stream
    void calculate_properties(Stream& stream) const {
        double T = stream.T;
        double P = stream.P;
        const auto& comp = stream.comp;
        
        // Compressibility and density
        stream.Z = eos_.calculate_Z(T, P, comp, true);
        stream.rho = eos_.calculate_density(T, P, comp);
        
        // Ideal gas contributions
        double H_ideal = 0, Cp_ideal = 0;
        for (int i = 0; i < 5; ++i) {
            H_ideal += comp.y[i] * (IdealGasProperties::H_ideal(i, T) +
                                    IdealGasProperties::H_formation_298(i));
            Cp_ideal += comp.y[i] * IdealGasProperties::Cp_ideal(i, T);
        }
        
        // Departure functions
        double H_dep = eos_.calculate_enthalpy_departure(T, P, comp);
        double S_dep = eos_.calculate_entropy_departure(T, P, comp);
        
        stream.H = H_ideal + H_dep;
        stream.Cp = Cp_ideal;  // Simplified (no Cp departure)
        
        // Ideal gas entropy at T, P=1 bar
        double S_ideal = 0;
        for (int i = 0; i < 5; ++i) {
            if (comp.y[i] > 1e-10) {
                S_ideal -= comp.y[i] * constants::R_GAS * detail::safe_log(comp.y[i]);
            }
        }
        S_ideal -= constants::R_GAS * detail::safe_log(P);  // Pressure effect
        stream.S = S_ideal + S_dep;
        
        // Transport properties
        stream.viscosity = TransportProperties::viscosity_mixture(T, comp);
        stream.k_thermal = TransportProperties::thermal_conductivity(T, comp);
    }
    
    const SRKEquationOfState& eos() const { return eos_; }
};

} // namespace thermo
} // namespace haber

#endif // HABER_THERMODYNAMICS_HPP

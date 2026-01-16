// ═══════════════════════════════════════════════════════════════════════════════
// HABER-GENIUS 7.0: MODEL PREDICTIVE CONTROL MODULE
// ═══════════════════════════════════════════════════════════════════════════════
// 
// Economic Model Predictive Control (EMPC) for ammonia synthesis optimization:
// - Multi-horizon economic objective
// - Constraint handling with soft penalties
// - Multiple optimization algorithms (PSO, Interior Point)
// - State estimation with Extended Kalman Filter
//
// File: mpc.hpp
// ═══════════════════════════════════════════════════════════════════════════════

#ifndef HABER_MPC_HPP
#define HABER_MPC_HPP

#include "haber_types.hpp"
#include "reactor.hpp"
#include "safety.hpp"
#include <vector>
#include <array>
#include <random>
#include <algorithm>
#include <functional>

namespace haber {
namespace mpc {

// ═══════════════════════════════════════════════════════════════════════════════
// MPC CONFIGURATION
// ═══════════════════════════════════════════════════════════════════════════════

struct MPCConfig {
    // Horizon settings
    int prediction_horizon;     // Number of steps to predict
    int control_horizon;        // Number of control moves
    double sample_time;         // Hours per step
    
    // Optimization settings
    int max_iterations;
    double convergence_tolerance;
    int population_size;        // For PSO
    
    // Weights for multi-objective
    double w_profit;            // Weight on economic profit
    double w_energy;            // Weight on energy consumption
    double w_catalyst;          // Weight on catalyst preservation
    double w_stability;         // Weight on control smoothness
    double w_environment;       // Weight on CO2/emissions
    
    // Constraint penalties
    double penalty_temperature;
    double penalty_pressure;
    double penalty_composition;
    
    // Move suppression (avoid aggressive changes)
    double move_suppress_T;     // Temperature change penalty
    double move_suppress_P;     // Pressure change penalty
    double move_suppress_purge; // Purge rate change penalty
    
    MPCConfig() :
        prediction_horizon(8),
        control_horizon(4),
        sample_time(0.5),
        max_iterations(100),
        convergence_tolerance(1e-4),
        population_size(64),
        w_profit(1.0),
        w_energy(0.1),
        w_catalyst(0.05),
        w_stability(0.02),
        w_environment(0.1),
        penalty_temperature(1e6),
        penalty_pressure(1e6),
        penalty_composition(1e5),
        move_suppress_T(0.001),
        move_suppress_P(0.0001),
        move_suppress_purge(0.1) {}
};

// ═══════════════════════════════════════════════════════════════════════════════
// STATE ESTIMATOR (EXTENDED KALMAN FILTER)
// ═══════════════════════════════════════════════════════════════════════════════

class StateEstimator {
private:
    // State vector: [T1, T2, T3, P, y_NH3, activity]
    static constexpr int N_STATES = 6;
    static constexpr int N_MEASUREMENTS = 4;  // T_out, P, y_NH3, production
    
    std::array<double, N_STATES> x_;           // State estimate
    std::array<std::array<double, N_STATES>, N_STATES> P_;  // Covariance
    std::array<std::array<double, N_STATES>, N_STATES> Q_;  // Process noise
    std::array<std::array<double, N_MEASUREMENTS>, N_MEASUREMENTS> R_;  // Measurement noise
    
public:
    StateEstimator() {
        // Initialize state
        x_ = {693.0, 683.0, 673.0, 200.0, 0.15, 1.0};
        
        // Initialize covariance (identity scaled)
        for (int i = 0; i < N_STATES; ++i) {
            for (int j = 0; j < N_STATES; ++j) {
                P_[i][j] = (i == j) ? 100.0 : 0.0;
                Q_[i][j] = (i == j) ? 1.0 : 0.0;
            }
        }
        
        // Process noise (diagonal)
        Q_[0][0] = 4.0;    // Temperature variance
        Q_[1][1] = 4.0;
        Q_[2][2] = 4.0;
        Q_[3][3] = 1.0;    // Pressure variance
        Q_[4][4] = 0.0001; // Composition variance
        Q_[5][5] = 0.0001; // Activity variance (slow change)
        
        // Measurement noise
        for (int i = 0; i < N_MEASUREMENTS; ++i) {
            for (int j = 0; j < N_MEASUREMENTS; ++j) {
                R_[i][j] = (i == j) ? 1.0 : 0.0;
            }
        }
        R_[0][0] = 9.0;    // Temperature sensor noise
        R_[1][1] = 1.0;    // Pressure sensor noise
        R_[2][2] = 0.0004; // Composition analyzer noise
        R_[3][3] = 100.0;  // Production rate noise
    }
    
    struct EstimatedState {
        std::array<double, 3> bed_temperatures;
        double pressure;
        double outlet_nh3;
        double catalyst_activity;
        std::array<double, N_STATES> uncertainties;  // Diagonal of P
    };
    
    EstimatedState get_estimate() const {
        EstimatedState est;
        est.bed_temperatures = {x_[0], x_[1], x_[2]};
        est.pressure = x_[3];
        est.outlet_nh3 = x_[4];
        est.catalyst_activity = x_[5];
        
        for (int i = 0; i < N_STATES; ++i) {
            est.uncertainties[i] = std::sqrt(P_[i][i]);
        }
        
        return est;
    }
    
    void predict(const ControlAction& u, double dt) {
        // Simple state transition model
        // In real implementation, this would use the full process model
        
        // Temperature dynamics (first-order lag)
        double tau_T = 0.5;  // Time constant [hours]
        x_[0] += (u.bed_inlet_temps[0] - x_[0]) * dt / tau_T;
        x_[1] += (u.bed_inlet_temps[1] - x_[1]) * dt / tau_T;
        x_[2] += (u.bed_inlet_temps[2] - x_[2]) * dt / tau_T;
        
        // Pressure dynamics
        double tau_P = 0.2;
        x_[3] += (u.pressure_sp - x_[3]) * dt / tau_P;
        
        // Activity decays slowly
        x_[5] *= (1.0 - 1e-5 * dt);
        
        // Update covariance: P = F*P*F' + Q
        // Simplified: just add process noise
        for (int i = 0; i < N_STATES; ++i) {
            P_[i][i] += Q_[i][i] * dt;
        }
    }
    
    void update(const std::array<double, N_MEASUREMENTS>& z) {
        // Measurement model: z = H*x + v
        // H is identity for measured states (simplified)
        
        // Innovation
        std::array<double, N_MEASUREMENTS> y;
        y[0] = z[0] - x_[2];  // Measured outlet T vs estimated
        y[1] = z[1] - x_[3];  // Pressure
        y[2] = z[2] - x_[4];  // NH3 composition
        y[3] = z[3] - (x_[4] * 1000.0);  // Production (scaled)
        
        // Kalman gain (simplified diagonal)
        std::array<double, N_MEASUREMENTS> K;
        K[0] = P_[2][2] / (P_[2][2] + R_[0][0]);
        K[1] = P_[3][3] / (P_[3][3] + R_[1][1]);
        K[2] = P_[4][4] / (P_[4][4] + R_[2][2]);
        K[3] = P_[5][5] / (P_[5][5] + R_[3][3]);
        
        // State update
        x_[2] += K[0] * y[0];
        x_[3] += K[1] * y[1];
        x_[4] += K[2] * y[2];
        // Activity from production discrepancy
        x_[5] += K[3] * y[3] * 0.001;
        
        // Covariance update
        P_[2][2] *= (1.0 - K[0]);
        P_[3][3] *= (1.0 - K[1]);
        P_[4][4] *= (1.0 - K[2]);
        P_[5][5] *= (1.0 - K[3]);
        
        // Clamp estimates to physical bounds
        x_[4] = std::clamp(x_[4], 0.01, 0.30);
        x_[5] = std::clamp(x_[5], 0.1, 1.0);
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// ECONOMIC OBJECTIVE FUNCTION
// ═══════════════════════════════════════════════════════════════════════════════

class EconomicObjective {
private:
    MPCConfig config_;
    reactor::SynthesisLoop loop_model_;
    safety::IntegratedSafetySystem* safety_system_;
    
public:
    EconomicObjective(const MPCConfig& config, safety::IntegratedSafetySystem* safety = nullptr)
        : config_(config), safety_system_(safety) {}
    
    struct ObjectiveResult {
        double total_cost;          // Total objective (to minimize)
        double profit;              // Economic profit [$/hr]
        double energy_cost;         // Energy cost [$/hr]
        double catalyst_cost;       // Catalyst degradation cost [$/hr]
        double stability_cost;      // Control effort penalty
        double constraint_penalty;  // Constraint violation penalty
        bool feasible;
    };
    
    ObjectiveResult evaluate(
        const PlantState& current_state,
        const ControlAction& action,
        const ControlAction& previous_action,
        const MarketData& market,
        const std::array<CatalystBed, 4>& catalysts)
    {
        ObjectiveResult result;
        result.feasible = true;
        result.constraint_penalty = 0;
        
        // Validate action bounds
        for (int i = 0; i < 4; ++i) {
            if (action.bed_inlet_temps[i] < 623.15 || action.bed_inlet_temps[i] > 793.15) {
                result.feasible = false;
                result.constraint_penalty += config_.penalty_temperature;
            }
        }
        
        if (action.pressure_sp < 100.0 || action.pressure_sp > 250.0) {
            result.feasible = false;
            result.constraint_penalty += config_.penalty_pressure;
        }
        
        // Safety validation
        if (safety_system_ && !safety_system_->validate_action(action, current_state)) {
            result.feasible = false;
            result.constraint_penalty += config_.penalty_temperature * 10;
        }
        
        // Simulate process
        Stream fresh_feed = current_state.fresh_feed;
        auto loop_result = loop_model_.simulate(fresh_feed, action, catalysts);
        
        if (!loop_result.safe_operation) {
            result.feasible = false;
            result.constraint_penalty += config_.penalty_temperature * 5;
        }
        
        // Calculate economics
        double production_rate = loop_result.ammonia_production * 3600.0 / 1000.0;  // tonne/hr
        double revenue = production_rate * market.ammonia_price;
        
        // Energy costs
        double electricity_cost = loop_result.energy_consumption * market.electricity_price;
        
        // Natural gas for H2 (assume SMR: ~3.5 kg CH4 per kg NH3)
        double gas_consumption = production_rate * 1000.0 * 3.5 / 16.0;  // kmol CH4/hr
        double gas_cost = gas_consumption * 22.4 * market.natural_gas_price / 1000.0;  // $/hr
        
        result.energy_cost = electricity_cost + gas_cost;
        
        // Catalyst cost (degradation amortized)
        double catalyst_replacement_cost = 500000.0;  // $ per bed
        double expected_life = catalysts[0].rul.mean_days * 24.0;  // hours
        result.catalyst_cost = catalyst_replacement_cost * 3 / (expected_life + 1);
        
        // Carbon cost
        double co2_emission = production_rate * 1800.0 / 1000.0;  // kg CO2/kg NH3 (average)
        double carbon_cost = co2_emission * market.carbon_price / 1000.0;
        
        result.profit = revenue - result.energy_cost - result.catalyst_cost - carbon_cost;
        
        // Control effort penalty (move suppression)
        result.stability_cost = 0;
        for (int i = 0; i < 4; ++i) {
            double dT = action.bed_inlet_temps[i] - previous_action.bed_inlet_temps[i];
            result.stability_cost += config_.move_suppress_T * dT * dT;
        }
        double dP = action.pressure_sp - previous_action.pressure_sp;
        result.stability_cost += config_.move_suppress_P * dP * dP;
        
        double dPurge = action.purge_fraction_sp - previous_action.purge_fraction_sp;
        result.stability_cost += config_.move_suppress_purge * dPurge * dPurge;
        
        // Total objective (minimize negative profit + penalties)
        result.total_cost = -config_.w_profit * result.profit +
                           config_.w_energy * result.energy_cost +
                           config_.w_catalyst * result.catalyst_cost +
                           config_.w_stability * result.stability_cost +
                           result.constraint_penalty;
        
        return result;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// PARTICLE SWARM OPTIMIZER
// ═══════════════════════════════════════════════════════════════════════════════

class PSOOptimizer {
private:
    struct Particle {
        ControlAction position;
        ControlAction velocity;
        ControlAction best_position;
        double best_value;
    };
    
    MPCConfig config_;
    std::vector<Particle> swarm_;
    ControlAction global_best_;
    double global_best_value_;
    
    std::mt19937 rng_;
    
    void randomize_action(ControlAction& action) {
        std::uniform_real_distribution<> T_dist(650, 780);
        std::uniform_real_distribution<> P_dist(120, 240);
        std::uniform_real_distribution<> purge_dist(0.01, 0.08);
        std::uniform_real_distribution<> recycle_dist(3.5, 5.5);
        
        for (int i = 0; i < 4; ++i) {
            action.bed_inlet_temps[i] = T_dist(rng_) - i * 10;
        }
        action.pressure_sp = P_dist(rng_);
        action.purge_fraction_sp = purge_dist(rng_);
        action.recycle_ratio_sp = recycle_dist(rng_);
    }
    
    void clamp_action(ControlAction& action) {
        for (int i = 0; i < 4; ++i) {
            action.bed_inlet_temps[i] = std::clamp(action.bed_inlet_temps[i], 623.15, 793.15);
        }
        action.pressure_sp = std::clamp(action.pressure_sp, 100.0, 250.0);
        action.purge_fraction_sp = std::clamp(action.purge_fraction_sp, 0.01, 0.10);
        action.recycle_ratio_sp = std::clamp(action.recycle_ratio_sp, 3.0, 6.0);
        action.separator_temp_sp = std::clamp(action.separator_temp_sp, 243.0, 273.0);
    }
    
public:
    explicit PSOOptimizer(const MPCConfig& config)
        : config_(config), global_best_value_(1e30), rng_(std::random_device{}()) {
        swarm_.resize(config.population_size);
    }
    
    struct OptimizationResult {
        ControlAction best_action;
        double best_value;
        int iterations;
        bool converged;
        std::vector<double> convergence_history;
    };
    
    OptimizationResult optimize(
        const PlantState& state,
        const ControlAction& initial_guess,
        const ControlAction& previous_action,
        const MarketData& market,
        const std::array<CatalystBed, 4>& catalysts,
        EconomicObjective& objective)
    {
        OptimizationResult result;
        result.converged = false;
        
        // Initialize swarm
        for (auto& particle : swarm_) {
            randomize_action(particle.position);
            particle.position.separator_temp_sp = 263.0;
            
            // Initialize velocity to small random values
            randomize_action(particle.velocity);
            for (int i = 0; i < 4; ++i) {
                particle.velocity.bed_inlet_temps[i] = (particle.velocity.bed_inlet_temps[i] - 700) * 0.1;
            }
            particle.velocity.pressure_sp = (particle.velocity.pressure_sp - 180) * 0.1;
            
            // Evaluate initial position
            auto eval = objective.evaluate(state, particle.position, previous_action, market, catalysts);
            particle.best_value = eval.total_cost;
            particle.best_position = particle.position;
            
            if (eval.total_cost < global_best_value_) {
                global_best_value_ = eval.total_cost;
                global_best_ = particle.position;
            }
        }
        
        // Set one particle to initial guess
        if (!swarm_.empty()) {
            swarm_[0].position = initial_guess;
            auto eval = objective.evaluate(state, initial_guess, previous_action, market, catalysts);
            swarm_[0].best_value = eval.total_cost;
            swarm_[0].best_position = initial_guess;
            
            if (eval.total_cost < global_best_value_) {
                global_best_value_ = eval.total_cost;
                global_best_ = initial_guess;
            }
        }
        
        // PSO parameters
        double w = 0.9;      // Inertia weight
        double c1 = 2.0;     // Cognitive parameter
        double c2 = 2.0;     // Social parameter
        std::uniform_real_distribution<> rand01(0, 1);
        
        double prev_best = global_best_value_;
        int stagnation_count = 0;
        
        for (int iter = 0; iter < config_.max_iterations; ++iter) {
            result.iterations = iter + 1;
            
            // Adaptive inertia weight
            w = 0.9 - 0.5 * iter / config_.max_iterations;
            
            #pragma omp parallel for
            for (int p = 0; p < config_.population_size; ++p) {
                auto& particle = swarm_[p];
                
                std::mt19937 local_rng(rng_() + p);
                std::uniform_real_distribution<> local_rand(0, 1);
                
                // Update velocity
                for (int i = 0; i < 4; ++i) {
                    double r1 = local_rand(local_rng);
                    double r2 = local_rand(local_rng);
                    
                    particle.velocity.bed_inlet_temps[i] = 
                        w * particle.velocity.bed_inlet_temps[i] +
                        c1 * r1 * (particle.best_position.bed_inlet_temps[i] - 
                                   particle.position.bed_inlet_temps[i]) +
                        c2 * r2 * (global_best_.bed_inlet_temps[i] - 
                                   particle.position.bed_inlet_temps[i]);
                }
                
                double r1 = local_rand(local_rng);
                double r2 = local_rand(local_rng);
                particle.velocity.pressure_sp = 
                    w * particle.velocity.pressure_sp +
                    c1 * r1 * (particle.best_position.pressure_sp - particle.position.pressure_sp) +
                    c2 * r2 * (global_best_.pressure_sp - particle.position.pressure_sp);
                
                particle.velocity.purge_fraction_sp = 
                    w * particle.velocity.purge_fraction_sp +
                    c1 * local_rand(local_rng) * (particle.best_position.purge_fraction_sp - 
                                                   particle.position.purge_fraction_sp) +
                    c2 * local_rand(local_rng) * (global_best_.purge_fraction_sp - 
                                                   particle.position.purge_fraction_sp);
                
                // Update position
                for (int i = 0; i < 4; ++i) {
                    particle.position.bed_inlet_temps[i] += particle.velocity.bed_inlet_temps[i];
                }
                particle.position.pressure_sp += particle.velocity.pressure_sp;
                particle.position.purge_fraction_sp += particle.velocity.purge_fraction_sp;
                
                // Clamp to bounds
                clamp_action(particle.position);
                
                // Evaluate
                auto eval = objective.evaluate(state, particle.position, previous_action, 
                                              market, catalysts);
                
                // Update personal best
                if (eval.total_cost < particle.best_value) {
                    particle.best_value = eval.total_cost;
                    particle.best_position = particle.position;
                }
            }
            
            // Update global best (critical section)
            for (const auto& particle : swarm_) {
                if (particle.best_value < global_best_value_) {
                    global_best_value_ = particle.best_value;
                    global_best_ = particle.best_position;
                }
            }
            
            result.convergence_history.push_back(global_best_value_);
            
            // Check convergence
            if (std::abs(global_best_value_ - prev_best) < config_.convergence_tolerance) {
                stagnation_count++;
                if (stagnation_count > 10) {
                    result.converged = true;
                    break;
                }
            } else {
                stagnation_count = 0;
            }
            prev_best = global_best_value_;
        }
        
        result.best_action = global_best_;
        result.best_value = global_best_value_;
        
        return result;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// MPC CONTROLLER
// ═══════════════════════════════════════════════════════════════════════════════

class MPCController {
private:
    MPCConfig config_;
    StateEstimator state_estimator_;
    EconomicObjective objective_;
    PSOOptimizer optimizer_;
    safety::IntegratedSafetySystem* safety_system_;
    
    ControlAction previous_action_;
    ControlAction current_action_;
    
    std::vector<ControlAction> action_history_;
    std::vector<double> profit_history_;
    
public:
    explicit MPCController(const MPCConfig& config, 
                          safety::IntegratedSafetySystem* safety = nullptr)
        : config_(config), 
          objective_(config, safety),
          optimizer_(config),
          safety_system_(safety) {}
    
    struct MPCResult {
        ControlAction recommended_action;
        bool valid;
        double expected_profit;
        double optimization_time_ms;
        std::string status;
    };
    
    MPCResult compute(
        const PlantState& state,
        const MarketData& market,
        const std::array<CatalystBed, 4>& catalysts)
    {
        MPCResult result;
        auto start_time = std::chrono::steady_clock::now();
        
        // Update state estimate
        std::array<double, 4> measurements = {
            state.reactor_outlet_temp.value,
            state.reactor_pressure.value,
            state.reactor_outlet.comp.y[2],
            state.production_rate.value
        };
        state_estimator_.update(measurements);
        
        // Get current estimate
        auto estimate = state_estimator_.get_estimate();
        
        // Create initial guess based on previous action
        ControlAction initial_guess = previous_action_;
        
        // Optimize
        auto opt_result = optimizer_.optimize(
            state, initial_guess, previous_action_, market, catalysts, objective_);
        
        result.recommended_action = opt_result.best_action;
        result.expected_profit = -opt_result.best_value;  // Objective was negative profit
        
        // Safety validation
        if (safety_system_) {
            if (!safety_system_->validate_action(result.recommended_action, state)) {
                result.valid = false;
                result.status = "Safety system rejected proposed action";
                // Fall back to previous action
                result.recommended_action = previous_action_;
            } else {
                result.valid = true;
                result.status = opt_result.converged ? "Optimal solution found" : 
                                                       "Iteration limit reached";
            }
        } else {
            result.valid = opt_result.converged || opt_result.iterations > 10;
            result.status = opt_result.converged ? "Optimal solution found" : 
                                                   "Optimization in progress";
        }
        
        // Update prediction for next cycle
        state_estimator_.predict(result.recommended_action, config_.sample_time);
        
        // Store history
        previous_action_ = current_action_;
        current_action_ = result.recommended_action;
        action_history_.push_back(current_action_);
        profit_history_.push_back(result.expected_profit);
        
        auto end_time = std::chrono::steady_clock::now();
        result.optimization_time_ms = std::chrono::duration<double, std::milli>(
            end_time - start_time).count();
        
        return result;
    }
    
    const ControlAction& get_current_action() const { return current_action_; }
    const MPCConfig& config() const { return config_; }
    MPCConfig& config() { return config_; }
    
    void reset() {
        action_history_.clear();
        profit_history_.clear();
        previous_action_ = ControlAction();
        current_action_ = ControlAction();
    }
};

} // namespace mpc
} // namespace haber

#endif // HABER_MPC_HPP

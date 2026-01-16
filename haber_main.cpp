// ═══════════════════════════════════════════════════════════════════════════════
// HABER-GENIUS 7.0: MAIN APPLICATION
// ═══════════════════════════════════════════════════════════════════════════════
// 
// ████████████████████████████████████████████████████████████████████████████████
// ██                                                                            ██
// ██   ⚠️  WARNING: EDUCATIONAL AND RESEARCH USE ONLY ⚠️                         ██
// ██                                                                            ██
// ██   This software demonstrates advanced process control concepts.            ██
// ██   It is NOT certified for use in real industrial processes.                ██
// ██   DO NOT use this code to control actual ammonia synthesis equipment.      ██
// ██                                                                            ██
// ████████████████████████████████████████████████████████████████████████████████
//
// Build: g++ -std=c++17 -O3 -fopenmp -pthread haber_main.cpp -o haber_genius_7
//
// File: haber_main.cpp
// ═══════════════════════════════════════════════════════════════════════════════

#include <iostream>
#include <iomanip>
#include <signal.h>
#include <chrono>
#include <thread>

// Include all modules
#include "include/haber_types.hpp"
#include "include/thermodynamics.hpp"
#include "include/kinetics.hpp"
#include "include/reactor.hpp"
#include "include/safety.hpp"
#include "include/mpc.hpp"
#include "include/infrastructure.hpp"

using namespace haber;

// Global shutdown flag
volatile sig_atomic_t g_running = 1;

void signal_handler(int sig) {
    g_running = 0;
    std::cout << "\nShutdown signal received..." << std::endl;
}

// ═══════════════════════════════════════════════════════════════════════════════
// APPLICATION CLASS
// ═══════════════════════════════════════════════════════════════════════════════

class HaberGeniusApplication {
private:
    // Configuration
    infra::ConfigManager config_;
    
    // Process models
    reactor::SynthesisLoop loop_model_;
    thermo::ThermodynamicsEngine thermo_engine_;
    
    // Control systems
    mpc::MPCConfig mpc_config_;
    std::unique_ptr<mpc::MPCController> mpc_controller_;
    safety::IntegratedSafetySystem safety_system_;
    
    // Infrastructure
    infra::SimulatedProcessIO process_io_;
    infra::CSVHistorian historian_;
    
    // State
    PlantState current_state_;
    std::array<CatalystBed, 4> catalysts_;
    MarketData market_;
    ControlAction current_action_;
    
    // Statistics
    double total_production_ = 0;
    double total_profit_ = 0;
    int control_cycles_ = 0;
    
public:
    bool initialize() {
        std::cout << R"(
═══════════════════════════════════════════════════════════════════════════════
    ██   ██  █████  ██████  ███████ ██████        ██████  ███████ ███    ██ ██ ██    ██ ███████ 
    ██   ██ ██   ██ ██   ██ ██      ██   ██      ██       ██      ████   ██ ██ ██    ██ ██      
    ███████ ███████ ██████  █████   ██████  █████ ██   ███ █████   ██ ██  ██ ██ ██    ██ ███████ 
    ██   ██ ██   ██ ██   ██ ██      ██   ██      ██    ██ ██      ██  ██ ██ ██ ██    ██      ██ 
    ██   ██ ██   ██ ██████  ███████ ██   ██       ██████  ███████ ██   ████ ██  ██████  ███████ 
                                                                                               
    Version 7.0 - Advanced Economic Model Predictive Control
    
    ⚠️  EDUCATIONAL AND RESEARCH USE ONLY - NOT FOR PRODUCTION ⚠️
═══════════════════════════════════════════════════════════════════════════════
)" << std::endl;

        // Initialize logging
        infra::Logger::init("haber_genius_7.log", infra::LogLevel::INFO);
        LOG_I("App", "═══════════════════════════════════════════════════════════════════════════════");
        LOG_I("App", "HABER-GENIUS 7.0 Initializing...");
        LOG_I("App", "═══════════════════════════════════════════════════════════════════════════════");
        
        // Load configuration
        config_.load_defaults();
        config_.load_file("haber_config.txt");
        
        // Initialize historian
        if (!historian_.init("haber_output")) {
            LOG_E("App", "Failed to initialize historian");
            return false;
        }
        
        // Initialize process I/O
        if (!process_io_.connect()) {
            LOG_E("App", "Failed to connect process I/O");
            return false;
        }
        
        // Initialize MPC controller
        mpc_config_.prediction_horizon = static_cast<int>(config_.get("MPC_HORIZON", 8));
        mpc_config_.population_size = static_cast<int>(config_.get("PSO_PARTICLES", 64));
        mpc_controller_ = std::make_unique<mpc::MPCController>(mpc_config_, &safety_system_);
        
        // Initialize plant state
        initialize_plant_state();
        
        // Initialize catalysts
        for (int i = 0; i < 4; ++i) {
            catalysts_[i].activity = 1.0;
            catalysts_[i].age_hours = 0;
            catalysts_[i].mass_kg = 40000.0;
            catalysts_[i].particle_diameter = 0.006;
            catalysts_[i].void_fraction = 0.4;
        }
        
        // Initialize market data
        market_.ammonia_price = 600.0;
        market_.natural_gas_price = 4.0;
        market_.electricity_price = 0.08;
        market_.carbon_price = 50.0;
        
        LOG_I("App", "Initialization complete");
        historian_.log_event("System", "HABER-GENIUS 7.0 started");
        
        return true;
    }
    
    void initialize_plant_state() {
        // Fresh synthesis gas feed
        current_state_.fresh_feed.T = 313.15;  // 40°C
        current_state_.fresh_feed.P = 30.0;    // 30 bar (before compression)
        current_state_.fresh_feed.F = 5000.0;  // mol/s
        current_state_.fresh_feed.comp.y = {0.25, 0.75, 0.0, 0.0, 0.0};  // N2, H2
        current_state_.fresh_feed.comp.normalize();
        
        // Reactor inlet (after mixing with recycle)
        current_state_.reactor_inlet = current_state_.fresh_feed;
        current_state_.reactor_inlet.T = 673.15;  // 400°C
        current_state_.reactor_inlet.P = 200.0;   // 200 bar
        current_state_.reactor_inlet.comp.y = {0.22, 0.66, 0.04, 0.05, 0.03};
        current_state_.reactor_inlet.comp.normalize();
        thermo_engine_.calculate_properties(current_state_.reactor_inlet);
        
        // Initialize measurements
        current_state_.reactor_inlet_temp.value = 673.15;
        current_state_.reactor_inlet_temp.tag = "TI-101";
        current_state_.reactor_inlet_temp.units = "K";
        
        current_state_.reactor_pressure.value = 200.0;
        current_state_.reactor_pressure.tag = "PI-101";
        current_state_.reactor_pressure.units = "bar";
        
        current_state_.system_state = SystemState::NORMAL_OPERATION;
        current_state_.safety_state = SafetyState::SAFE;
        current_state_.num_beds = 3;
    }
    
    void run_simulation(int hours = 72) {
        LOG_I("App", "Starting " + std::to_string(hours) + " hour simulation");
        
        // Print header
        std::cout << "\n";
        std::cout << "═══════════════════════════════════════════════════════════════════════════════\n";
        std::cout << " Hour │ T_in  │ T_out │ Press │ NH3%  │ Prod  │ Profit  │ Activ │ Status\n";
        std::cout << "      │   K   │   K   │  bar  │   %   │ t/hr  │  $/hr   │   %   │       \n";
        std::cout << "═══════════════════════════════════════════════════════════════════════════════\n";
        
        double simulation_time = 0;  // hours
        int hour = 0;
        
        while (g_running && hour < hours) {
            try {
                // Inject market disturbances
                inject_disturbances(hour);
                
                // Run MPC optimization
                auto mpc_result = mpc_controller_->compute(
                    current_state_, market_, catalysts_);
                
                if (mpc_result.valid) {
                    current_action_ = mpc_result.recommended_action;
                }
                
                // Simulate plant response
                auto loop_result = loop_model_.simulate(
                    current_state_.fresh_feed,
                    current_action_,
                    catalysts_);
                
                // Update state
                update_plant_state(loop_result);
                
                // Update catalysts
                for (int b = 0; b < current_state_.num_beds; ++b) {
                    kinetics::CatalystDeactivationModel::update_activity(
                        catalysts_[b], 1.0,
                        loop_result.converter_result.T_max,
                        0.001, 0.0005, 1.0);
                }
                
                // Calculate economics
                double production = loop_result.ammonia_production * 3.6;  // tonne/hr
                double revenue = production * market_.ammonia_price;
                double energy_cost = loop_result.energy_consumption * market_.electricity_price;
                double gas_cost = production * 1000 * 3.5 / 16.0 * 22.4 * market_.natural_gas_price / 1000.0;
                double profit = revenue - energy_cost - gas_cost;
                
                current_state_.production_rate.value = production;
                current_state_.current_profit_rate = profit;
                
                // Accumulate statistics
                total_production_ += production;
                total_profit_ += profit;
                control_cycles_++;
                
                // Determine status
                std::string status = determine_status(loop_result);
                
                // Print status line
                std::cout << std::fixed << std::setprecision(1);
                std::cout << std::setw(5) << hour << " │ "
                          << std::setw(5) << current_action_.bed_inlet_temps[0] << " │ "
                          << std::setw(5) << current_state_.reactor_outlet.T << " │ "
                          << std::setw(5) << current_action_.pressure_sp << " │ "
                          << std::setw(5) << current_state_.reactor_outlet.comp.y[2] * 100 << " │ "
                          << std::setw(5) << production << " │ "
                          << std::setw(7) << profit << " │ "
                          << std::setw(5) << catalysts_[0].activity * 100 << " │ "
                          << status << "\n";
                
                // Log to historian
                historian_.log_state(current_state_);
                historian_.log_action(current_action_);
                
                // Periodic checkpoint
                if (hour % 12 == 0 && hour > 0) {
                    infra::CheckpointManager::save("checkpoint.bin", current_state_, catalysts_);
                }
                
                hour++;
                
            } catch (const std::exception& e) {
                LOG_E("App", std::string("Simulation error: ") + e.what());
                historian_.log_alarm("SYS", AlarmPriority::HIGH, e.what());
                
                // Recovery: clamp to safe values
                for (int i = 0; i < 4; ++i) {
                    current_action_.bed_inlet_temps[i] = 
                        std::clamp(current_action_.bed_inlet_temps[i], 650.0, 750.0);
                }
                hour++;
            }
        }
        
        print_summary(hours);
    }
    
    void inject_disturbances(int hour) {
        // Market changes
        if (hour == 24) {
            market_.natural_gas_price = 8.0;  // Gas price spike
            LOG_W("Market", "Natural gas price increased to $8/MMBtu");
            historian_.log_event("Market", "Gas price spike: $8/MMBtu");
        }
        if (hour == 36) {
            market_.ammonia_price = 750.0;  // Ammonia demand surge
            LOG_I("Market", "Ammonia price increased to $750/tonne");
            historian_.log_event("Market", "Ammonia demand surge: $750/tonne");
        }
        if (hour == 48) {
            market_.carbon_price = 80.0;  // Carbon price increase
            LOG_I("Market", "Carbon price increased to $80/tonne");
        }
        
        // Process disturbances
        if (hour == 30) {
            current_state_.reactor_inlet.comp.y[3] += 0.02;  // Inert buildup
            current_state_.reactor_inlet.comp.normalize();
            LOG_W("Process", "Inert gas breakthrough detected");
            historian_.log_alarm("AI-101", AlarmPriority::MEDIUM, "Argon concentration high");
        }
    }
    
    void update_plant_state(const reactor::SynthesisLoop::LoopResult& result) {
        // Update streams
        current_state_.reactor_outlet = result.converter_result.outlet;
        current_state_.reactor_outlet_temp.value = result.converter_result.outlet.T;
        
        // Update with realistic dynamics (first-order lag)
        double tau = 0.3;  // Time constant
        current_state_.reactor_inlet.T += 
            (current_action_.bed_inlet_temps[0] - current_state_.reactor_inlet.T) * tau;
        current_state_.reactor_inlet.P += 
            (current_action_.pressure_sp - current_state_.reactor_inlet.P) * tau;
        
        thermo_engine_.calculate_properties(current_state_.reactor_inlet);
        
        // Update measurements
        current_state_.reactor_inlet_temp.value = current_state_.reactor_inlet.T;
        current_state_.reactor_pressure.value = current_state_.reactor_inlet.P;
        current_state_.conversion.value = result.conversion_per_pass;
    }
    
    std::string determine_status(const reactor::SynthesisLoop::LoopResult& result) {
        if (!result.safe_operation) return "⚠️ UNSAFE";
        if (result.converter_result.any_temperature_exceeded) return "⚠️ HI-TEMP";
        if (catalysts_[0].activity < 0.7) return "CAT-AGED";
        if (market_.natural_gas_price > 6.0) return "HI-GAS$";
        if (!result.converged) return "OPTIMIZING";
        return "NOMINAL";
    }
    
    void print_summary(int hours) {
        std::cout << "\n═══════════════════════════════════════════════════════════════════════════════\n";
        std::cout << "                           SIMULATION SUMMARY\n";
        std::cout << "═══════════════════════════════════════════════════════════════════════════════\n";
        std::cout << std::fixed << std::setprecision(2);
        std::cout << "  Duration:              " << hours << " hours\n";
        std::cout << "  Total Production:      " << total_production_ << " tonnes NH3\n";
        std::cout << "  Average Rate:          " << total_production_ / hours << " tonnes/hr\n";
        std::cout << "  Total Profit:          $" << total_profit_ << "\n";
        std::cout << "  Average Profit:        $" << total_profit_ / hours << "/hr\n";
        std::cout << "  Catalyst Activity:     " << catalysts_[0].activity * 100 << "%\n";
        
        // RUL estimate
        auto rul = kinetics::CatalystDeactivationModel::estimate_rul(
            catalysts_[0], 720.0, 0.001);
        std::cout << "  Catalyst RUL:          " << rul.mean_days << " days ";
        std::cout << "(P10: " << rul.p10_days << ", P90: " << rul.p90_days << ")\n";
        
        std::cout << "═══════════════════════════════════════════════════════════════════════════════\n";
        std::cout << "  Output files saved to: haber_output_*.csv\n";
        std::cout << "═══════════════════════════════════════════════════════════════════════════════\n";
        
        LOG_I("App", "Simulation complete");
        historian_.log_event("System", "Simulation completed - " + 
                            std::to_string(total_production_) + " tonnes produced");
    }
    
    void shutdown() {
        LOG_I("App", "Shutting down...");
        
        // Save final state
        infra::CheckpointManager::save("checkpoint_final.bin", current_state_, catalysts_);
        config_.save_file("haber_config_saved.txt");
        
        historian_.log_event("System", "HABER-GENIUS 7.0 shutdown");
        historian_.close();
        process_io_.disconnect();
        
        LOG_I("App", "Shutdown complete");
        infra::Logger::close();
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// MAIN ENTRY POINT
// ═══════════════════════════════════════════════════════════════════════════════

int main(int argc, char* argv[]) {
    // Setup signal handlers
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    try {
        HaberGeniusApplication app;
        
        if (!app.initialize()) {
            std::cerr << "Initialization failed!" << std::endl;
            return 1;
        }
        
        // Run simulation (default 72 hours, or from command line)
        int hours = 72;
        if (argc > 1) {
            hours = std::atoi(argv[1]);
        }
        
        app.run_simulation(hours);
        app.shutdown();
        
        return 0;
        
    } catch (const std::exception& e) {
        std::cerr << "FATAL ERROR: " << e.what() << std::endl;
        return 1;
    }
}
